#include "llm_measure.h"
#include "llm_weights.h"

namespace aiz::bench::llm {

using M = BenchMetric;

Projection projection(M metric) {
  // The four weight formats have the same order for every geometry.
  const auto index = static_cast<unsigned>(metric) - static_cast<unsigned>(M::FfnUpHalf);
  const auto format = static_cast<Format>(index % 4);
  switch (index / 4) {
    case 0: return {4096, 11008, format};
    case 1: return {11008, 4096, format};
    case 2: return {4096, 4096, format};
    case 3: return {4096, 2048, format};
    default: throw std::invalid_argument("Unknown projection");
  }
}

Cache cache(M metric) {
  Cache c;
  switch (metric) {
    case M::Mha: c.heads = 32; break;
    case M::Mqa: c.heads = 1; break;
    case M::Gqa: break;
    case M::Gqa16: c.tokens = 16384; break;
    case M::Gqa32: c.tokens = 32768; break;
    case M::Gqa128: c.tokens = 131072; break;
    case M::GqaBatch: c.batch = 4; break;
    case M::GqaPaged: c.paged = true; break;
    case M::GqaOffload: c.offload = true; break;
    case M::GqaCausal: c.rows = c.tokens = 128; break;
    case M::GqaCausal512: c.rows = c.tokens = 512; break;
    default: throw std::invalid_argument("Unknown cache shape");
  }
  return c;
}

bool needsTransfer(M m) {
  return describe(m).category == BenchCategory::Streaming || m == M::GqaOffload ||
         m == M::SmallFfn || m == M::SmallStream || m == M::MediumFfn || m == M::MediumStream;
}

bool pinned(M m) { return m == M::TuneDecodePinned || m == M::TunePrefillPinned; }

std::string unavailable(M m, bool discrete, std::uint64_t limit, bool hasPinned) {
  if (needsTransfer(m) && !discrete) return "Offload requires separate GPU memory";
  if (pinned(m) && !hasPinned) return "Host allocation API unavailable";
  std::size_t bytes = 64u << 20;
  if (describe(m).category == BenchCategory::Projections) bytes = std::max(bytes, projection(m).bytes());
  if (describe(m).category == BenchCategory::Attention) {
    const auto c = cache(m);
    bytes = std::max(c.bytes() / c.pages() * c.tiles(), std::size_t(c.vectors()) * c.pages() * 130 * 4);
  }
  if (describe(m).category == BenchCategory::Blocks) bytes = (m >= M::MediumLocal ? 43u : 11u) << 20;
  if (limit < bytes) return "Device buffer limit too small for this workload";
  return {};
}

namespace {

// Match device, runtime and timer to the sweep. Use independent, verified
// copy and FMA kernels as empirical reference rates, not theoretical peaks.
struct Baselines {
  double memory, compute, launch;
};

Baselines calibrate(Device& gpu) {
  constexpr unsigned words = 16u << 20, items = 1u << 18, iters = 256;
  std::vector<unsigned> data(words);
  for (unsigned i = 0; i < words; ++i) data[i] = inferenceSample(i);
  auto* a = gpu.input(data);
  auto* b = gpu.allocate(words * sizeof(unsigned));
  const auto copy = measure(5, [&] { gpu.launch("copy_words", words / 128, {a, b}); }, [] {}, [] {});
  gpu.read(data.data(), b, words * sizeof(unsigned));
  for (unsigned i = 0; i < words; i += 1009)
    if (data[i] != inferenceSample(i)) throw std::runtime_error("VRAM reference failed");
  const auto compute = measure(5, [&] { gpu.launch("arithmetic", items / 128, {b, iters}); }, [] {}, [] {});
  std::vector<float> out(items);
  gpu.read(out.data(), b, out.size() * sizeof(float));
  for (unsigned i : {0u, 127u, items - 1}) {
    float total = 0;
    for (unsigned j = 0; j < 4; ++j) {
      float v = static_cast<float>(i % 7 + j);
      for (unsigned k = 0; k < iters; ++k) v = std::fma(v, 0.9990234375f, static_cast<float>(j + 1));
      total += v;
    }
    requireNear(out[i], total, 1e-5);
  }
  const auto latency = measure(11, [&] { gpu.launch("arithmetic", 1, {b, 1u}); }, [] {}, [] {});
  return {2.0 * words * sizeof(unsigned) / copy.seconds, 8.0 * items * iters / compute.seconds, latency.seconds};
}

BenchResult sweep(Device& gpu, M metric) {
  const auto p = projection(metric);
  const auto ref = calibrate(gpu);
  std::vector<float> a(512 * p.depth);
  for (unsigned i = 0; i < a.size(); ++i) a[i] = levels[level(i)];
  auto* x = gpu.input(a);
  auto* weights = gpu.input(packWeights(p));
  auto* output = gpu.allocate(512 * p.cols * sizeof(float));
  std::ostringstream detail;
  detail << std::fixed << std::setprecision(2) << "copy " << ref.memory / 1e9 << " GB/s, FMA "
         << ref.compute / 1e9 << " GFLOPS, launch " << ref.launch * 1e6 << " us";
  double decode = 0;
  for (unsigned rows : {1u, 8u, 32u, 128u, 512u}) {
    std::vector<std::pair<unsigned, float>> expected;
    for (unsigned row : {0u, rows / 2, rows - 1}) {
      for (unsigned col : {0u, 31u, p.cols / 2, p.cols - 1}) {
        double sum = 0;
        for (unsigned k = 0; k < p.depth; ++k)
          sum += a[row * p.depth + k] * weightValue(p.format, col * p.depth + k);
        expected.emplace_back(row * p.cols + col, static_cast<float>(sum));
      }
      if (rows == 1) break;
    }
    std::vector<float> out(rows * p.cols);
    const auto timing = measure(rows == 1 ? 101 : 5, [&] { linear(gpu, p, x, weights, output, rows); }, [&] {
      std::fill(out.begin(), out.end(), std::numeric_limits<float>::quiet_NaN());
      gpu.upload(output, out.data(), out.size() * sizeof(float));
    }, [&] {
      gpu.read(out.data(), output, out.size() * sizeof(float));
      for (const auto& [i, value] : expected) requireNear(out[i], value);
    });
    const double ops = 2.0 * rows * p.cols * p.depth;
    const double bytes = static_cast<double>(p.bytes()) + 4.0 * rows * (p.depth + p.cols);
    const auto rate = ops / timing.seconds / 1e9;
    if (rows == 1) decode = rate;
    const double arithmetic = ops / ref.compute, traffic = bytes / ref.memory;
    const char* bound = ref.launch >= std::max(arithmetic, traffic) ? "latency" :
                        arithmetic > traffic ? "compute" : "memory";
    detail << "\n  M=" << rows << "  " << rate << " GFLOPS, " << timing.latency()
           << ", " << ops / bytes << " FLOP/B, " << 100 * bytes / timing.seconds / ref.memory
           << "% of copy, estimated " << bound << " limit";
  }
  const auto work = std::to_string(p.depth) + " -> " + std::to_string(p.cols) +
      ", resident weights, FP32 activations and sums, table M=1, host elapsed";
  return result(metric, decode, work, detail.str());
}
}  // namespace

BenchResult run(Device& gpu, BenchMetric metric) {
  switch (describe(metric).category) {
    case BenchCategory::Projections: return sweep(gpu, metric);
    case BenchCategory::Streaming: return streaming(gpu, metric);
    case BenchCategory::Attention:
    case BenchCategory::Blocks: return decoder(gpu, metric);
    default: throw std::invalid_argument("Unknown LLM suite");
  }
}

}  // namespace aiz::bench::llm
