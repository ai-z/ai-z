#include "llm_measure.h"
#include "llm_weights.h"

#include <array>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace aiz::bench::llm {
namespace {

// Reuse workers across all samples. Always join the outstanding task before
// propagating a failure, so no worker can outlive borrowed buffers.
class Worker {
  std::mutex mutex;
  std::condition_variable changed;
  std::function<void()> task;
  bool stopping = false;
  std::exception_ptr error;
  std::jthread thread;

public:
  Worker() : thread([this] {
    std::unique_lock lock(mutex);
    for (;;) {
      changed.wait(lock, [&] { return stopping || task; });
      if (stopping) return;
      lock.unlock();
      try { task(); } catch (...) { error = std::current_exception(); }
      lock.lock();
      task = {};
      changed.notify_one();
    }
  }) {}
  ~Worker() {
    std::lock_guard lock(mutex);
    stopping = true;
    changed.notify_one();
  }
  void start(std::function<void()> fn) {
    std::lock_guard lock(mutex);
    task = std::move(fn);
    changed.notify_one();
  }
  void wait() {
    std::unique_lock lock(mutex);
    changed.wait(lock, [&] { return !task; });
    if (error) std::rethrow_exception(error);
  }

  template<class A, class B>
  void parallel(A background, B foreground) {
    start(background);
    try { foreground(); } catch (...) { wait(); throw; }
    wait();
  }
};

constexpr unsigned depth = 4096;
constexpr unsigned columns = 8192;
constexpr unsigned mib = 1u << 20;

struct Trial {
  unsigned chunk;
  Sample upload, compute, serial, overlap;
  double concurrent;
  double best() const { return std::min(serial.seconds, overlap.seconds); }
};

BenchResult tune(Device& gpu, BenchMetric metric) {
  const bool pageLocked = pinned(metric);
  const unsigned rows = metric == BenchMetric::TuneDecode || metric == BenchMetric::TuneDecodePinned ? 1 : 128;
  constexpr auto bytes = depth * columns * sizeof(float);
  std::vector<float> host;
  if (!pageLocked) host.resize(depth * columns);
  auto* b = pageLocked ? static_cast<float*>(gpu.pin(bytes)) : host.data();
  std::vector<float> a(rows * depth);
  for (unsigned i = 0; i < a.size(); ++i) a[i] = levels[level(i)];
  for (unsigned i = 0; i < depth * columns; ++i) b[i] = levels[level(i + 7)];
  auto* x = gpu.input(a);
  // Reserve both slots once. Each test uses only the first chunk bytes
  // of each slot, with one active slot for serial execution.
  void* slots[]{gpu.allocate(64 * mib), gpu.allocate(64 * mib)};
  Output out(gpu, rows * columns);
  std::vector<float> reference(columns);
  for (unsigned j = 0; j < columns; ++j)
    for (unsigned k = 0; k < depth; ++k)
      reference[j] += a[(rows - 1) * depth + k] * b[j * depth + k];

  Worker worker;
  std::vector<Trial> trials;
  for (unsigned chunk : {1u, 2u, 4u, 8u, 16u, 32u, 64u}) {
    const auto size = chunk * mib;
    const unsigned steps = bytes / size, width = columns / steps;
    auto copy = [&](unsigned i, unsigned slot) {
      gpu.upload(slots[slot], b + i * width * depth, size);
    };
    auto project = [&](unsigned i, unsigned slot) {
      linear(gpu, {depth, width, Format::Float}, x, slots[slot], out.ptr, rows, i * width, columns);
    };
    auto check = [&](bool repeated) {
      out.read();
      for (unsigned j = 0; j < columns; ++j)
        requireNear(out.values[(rows - 1) * columns + j], reference[repeated ? j % width : j]);
    };
    auto upload = measure(5, [&] {
      for (unsigned i = 0; i < steps; ++i) copy(i, 0);
    }, [] {}, [] {});
    std::vector<float> last(width * depth);
    gpu.read(last.data(), slots[0], size);
    if (!std::equal(last.begin(), last.end(), b + (steps - 1) * width * depth))
      throw std::runtime_error("Streaming upload verification failed");
    copy(0, 0);
    auto compute = measure(5, [&] {
      for (unsigned i = 0; i < steps; ++i) project(i, 0);
    }, [&] { out.reset(); }, [&] { check(true); });
    auto serial = measure(5, [&] {
      for (unsigned i = 0; i < steps; ++i) {
        copy(i, 0);
        project(i, 0);
      }
    }, [&] { out.reset(); }, [&] { check(false); });
    // Intersect the synchronous API calls on a common host clock. This
    // includes driver waits. Only a device profiler can establish DMA overlap.
    std::array<double, 5> intervals{};
    unsigned sample = 0;
    double concurrent = 0;
    auto overlap = measure(intervals.size(), [&] {
      concurrent = 0;
      copy(0, 0);
      for (unsigned i = 1; i < steps; ++i) {
        Clock::time_point copyStart, copyEnd, computeStart, computeEnd;
        worker.parallel([&] {
          copyStart = Clock::now();
          copy(i, i % 2);
          copyEnd = Clock::now();
        }, [&] {
          computeStart = Clock::now();
          project(i - 1, (i - 1) % 2);
          computeEnd = Clock::now();
        });
        const auto duration = std::min(copyEnd, computeEnd) - std::max(copyStart, computeStart);
        concurrent += std::max(0.0, std::chrono::duration<double>(duration).count());
      }
      project(steps - 1, (steps - 1) % 2);
    }, [&] { out.reset(); }, [&] {
      intervals[sample++] = concurrent;
      check(false);
    });
    std::sort(intervals.begin(), intervals.end());
    trials.push_back({chunk, upload, compute, serial, overlap, intervals[intervals.size() / 2]});
  }
  const auto& best = *std::min_element(trials.begin(), trials.end(),
      [](const auto& a, const auto& b) { return a.best() < b.best(); });
  const auto fastest = std::min_element(trials.begin(), trials.end(),
      [](const auto& a, const auto& b) { return a.upload.seconds < b.upload.seconds; })->upload.seconds;
  std::ostringstream detail;
  detail << std::fixed << std::setprecision(2) << "best " << best.chunk << " MiB "
         << (best.overlap.seconds < best.serial.seconds ? "double" : "serial")
         << ", peak measured H2D " << bytes / fastest / 1e9 << " GB/s";
  for (const auto& t : trials) {
    const double saved = t.serial.seconds - t.overlap.seconds;
    detail << "\n  " << t.chunk << " MiB  upload " << t.upload.seconds * 1e3
           << " ms, compute " << t.compute.seconds * 1e3 << " ms, serial " << t.serial.latency()
           << ", double " << t.overlap.latency() << ", concurrent calls " << t.concurrent * 1e3
           << " ms, saved " << saved * 1e3 << " ms, overlap estimate "
           << saved * 100 / std::min(t.upload.seconds, t.compute.seconds) << "%, effective H2D "
           << bytes / t.best() / 1e9 << " GB/s (" << 100 * fastest / t.best() << "% of peak), estimated "
           << (t.upload.seconds > t.compute.seconds ? "transfer" : "compute") << " limit";
  }
  const auto workload = std::to_string(rows) + " x 4096 x 8192 FP32, 128 MiB per pass, " +
      (pageLocked ? "pinned" : "pageable") + ", best of 1-64 MiB serial/double, host elapsed";
  return result(metric, 2.0 * rows * columns * depth / best.best() / 1e9, workload, detail.str());
}

class CpuLayer {
  std::vector<std::unique_ptr<Worker>> workers;
  std::vector<float> weights;

public:
  explicit CpuLayer(unsigned threads) : weights(depth * depth) {
    for (unsigned i = 1; i < threads; ++i) workers.push_back(std::make_unique<Worker>());
    for (unsigned i = 0; i < weights.size(); ++i) weights[i] = levels[level(i + 3)];
  }
  void apply(const float* x, float* out) {
    const auto width = depth / static_cast<unsigned>(workers.size() + 1);
    auto slice = [this, x, out, width](unsigned first) {
      for (unsigned col = first; col < first + width; ++col) {
        const float* w = weights.data() + col * depth;
        float sum[8]{};
        for (unsigned i = 0; i < depth; i += 8)
          for (unsigned j = 0; j < 8; ++j) sum[j] += w[i + j] * x[i + j];
        out[col] = 0;
        for (float v : sum) out[col] += v;
      }
    };
    unsigned started = 0;
    try {
      for (; started < workers.size(); ++started)
        workers[started]->start([slice, first = started * width] { slice(first); });
      slice(depth - width);
    } catch (...) {
      while (started) workers[--started]->wait();
      throw;
    }
    for (auto& w : workers) w->wait();
  }
};

BenchResult split(Device& gpu, BenchMetric metric) {
  const auto threads = 1u << (static_cast<unsigned>(metric) - static_cast<unsigned>(BenchMetric::Split1));
  constexpr unsigned batch = 4;
  CpuLayer layer(threads);
  std::vector<float> a(batch * depth), middle(batch * depth), weights(depth * depth);
  for (unsigned i = 0; i < a.size(); ++i) a[i] = levels[level(i + 481)];
  for (unsigned i = 0; i < weights.size(); ++i) weights[i] = levels[level(i + 17)];
  auto* b = gpu.input(weights);
  void* slots[]{gpu.allocate(depth * sizeof(float)), gpu.allocate(depth * sizeof(float))};
  Output out(gpu, batch * depth);
  std::vector<float> ref(batch * depth);
  // Verify the handoff and a few independent output columns for every sequence.
  for (unsigned row = 0; row < batch; ++row)
    for (unsigned j = 0; j < depth; ++j)
      for (unsigned k = 0; k < depth; ++k)
        ref[row * depth + j] += a[row * depth + k] * levels[level(j * depth + k + 3)];
  auto reset = [&] {
    std::fill(middle.begin(), middle.end(), std::numeric_limits<float>::quiet_NaN());
    out.reset();
  };
  auto cpu = [&](unsigned r) { layer.apply(a.data() + r * depth, middle.data() + r * depth); };
  auto upload = [&](unsigned r) { gpu.upload(slots[r % 2], middle.data() + r * depth, depth * sizeof(float)); };
  auto finish = [&](unsigned r) {
    linear(gpu, {depth, depth, Format::Float}, slots[r % 2], b, out.ptr, 1, r * depth);
  };
  auto verify = [&] {
    if (middle != ref) throw std::runtime_error("CPU layer verification failed");
    out.read();
    for (unsigned i = 0; i < batch; ++i) {
      for (unsigned j : {0u, 31u, depth / 2, depth - 1}) {
        double sum = 0;
        for (unsigned k = 0; k < depth; ++k) sum += ref[i * depth + k] * weights[j * depth + k];
        requireNear(out.values[i * depth + j], sum, 1e-5);
      }
    }
  };
  auto isolated = measure(5, [&] {
    for (unsigned i = 0; i < batch; ++i) cpu(i);
  }, reset, [&] { if (middle != ref) throw std::runtime_error("CPU layer verification failed"); });
  auto serial = measure(5, [&] {
    for (unsigned i = 0; i < batch; ++i) {
      cpu(i);
      upload(i);
      finish(i);
    }
  }, reset, verify);
  Worker processor, copies;
  auto pipeline = measure(5, [&] {
    cpu(0);
    for (unsigned i = 1; i < batch + 1; ++i) {
      processor.parallel([&] { if (i < batch) cpu(i); }, [&] {
        copies.parallel([&] { upload(i - 1); }, [&] { if (i > 1) finish(i - 2); });
      });
    }
    finish(batch - 1);
  }, reset, verify);
  std::ostringstream detail;
  const double bytes = double(batch) * depth * depth * sizeof(float);
  detail << std::fixed << std::setprecision(2) << "pipeline " << pipeline.latency() << ", serial "
         << serial.latency() << ", " << serial.seconds / pipeline.seconds << "x, CPU weight reads "
         << bytes / isolated.seconds / 1e9 << " GB/s isolated, " << bytes / pipeline.seconds / 1e9
         << " GB/s in pipeline";
  return result(metric, 4.0 * batch * depth * depth / pipeline.seconds / 1e9,
                "4 independent sequences, CPU then GPU 4096 x 4096 FP32, " + std::to_string(threads) +
                " CPU threads, pipelined host elapsed", detail.str());
}
}  // namespace

BenchResult streaming(Device& gpu, BenchMetric metric) {
  return metric >= BenchMetric::Split1 ? split(gpu, metric) : tune(gpu, metric);
}

}  // namespace aiz::bench::llm
