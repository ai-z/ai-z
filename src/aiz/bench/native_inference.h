#pragma once

#include "inference_workloads.h"

#include <chrono>
#include <limits>

namespace aiz::bench {

// Device allocations and pinned host storage belong to the backend's Run.
struct InferenceBuffers {
  void *input{}, *weights{}, *output{}, *extra{}, *pinned{};
};

// CPU layers are already complete when the GPU command sequence starts.
// The first GPU step uses the separate input, later layers use prior outputs.
struct ProjectionStep {
  void *a, *b, *out;
  const void* upload = nullptr;

  ProjectionStep(const InferenceBuffers& buf, const MatMulPlan& p, unsigned step, bool dpas = false) {
    const auto off = p.offsets(step);
    const auto base = p.rows * p.depth;
    auto* outputs = static_cast<float*>(buf.output);
    a = step / p.tiles == p.cpuLayers ? buf.input : outputs + (off.input - base);
    b = static_cast<std::uint8_t*>(buf.weights) + off.deviceWeight * p.elementBytes();
    out = outputs + (dpas ? step * p.rows * p.tileCols() : off.output - base);
    if (p.upload(step))
      upload = static_cast<const std::uint8_t*>(buf.pinned) + (step - (p.steps() - p.uploads)) * p.stepBytes();
  }
};

struct ProjectionLayout {
  MatMulPlan plan;
  unsigned subgroup;  // Zero for rocBLAS, SIMD width for Intel.

  unsigned left(unsigned row, unsigned k) const {
    if (!subgroup) return row * plan.depth + k;
    const unsigned pack = plan.fp16 ? 16 / subgroup : 1;
    return ((row / 8 * (plan.depth / pack) + k / pack) * 8 + row % 8) * pack + k % pack;
  }
  unsigned right(unsigned col, unsigned k) const {
    if (!subgroup) return col * plan.depth + k;
    const unsigned tile = plan.tileCols(), pack = plan.fp16 ? 16 : 1;
    return col / tile * tile * plan.depth + (k / pack * tile + col % tile) * pack + k % pack;
  }
  // DPAS writes one float8 per column and eight-row block, per tile.
  unsigned output(unsigned row, unsigned col) const {
    const unsigned tile = plan.tileCols();
    return col / tile * tile * plan.rows + (row / 8 * tile + col % tile) * 8 + row % 8;
  }

  template<class T>
  void pack(const MatMulWorkload& work, std::vector<T>& a, std::vector<T>& b) const {
    const auto convert = [](float x) -> T {
      if constexpr (sizeof(T) == 2) {
        // All synthetic projection inputs are {-2, -1, 0, 1}.
        constexpr std::uint16_t half[]{0xc000, 0xbc00, 0, 0x3c00};
        return half[static_cast<int>(x) + 2];
      } else return x;
    };
    a.resize(work.a.size());
    b.resize(work.b.size());
    for (unsigned row = 0; row < plan.rows; ++row)
      for (unsigned k = 0; k < plan.depth; ++k)
        a[left(row, k)] = convert(work.a[row * plan.depth + k]);
    for (unsigned col = 0; col < plan.cols; ++col)
      for (unsigned k = 0; k < plan.depth; ++k)
        b[right(col, k)] = convert(work.b[col * plan.depth + k]);
  }
};

// Both backends use the same host clock, reset, warmup and verification.
// launch() must return only after all queues have drained.
template<class Gpu, class Launch, class Verify>
KernelTiming timeInference(Gpu& gpu, unsigned count, unsigned cpuCount, Launch launch, Verify verify) {
  std::vector<float> output(count);
  std::array<double, batchCount> samples{};
  auto* device = static_cast<float*>(gpu.buffers.output) + cpuCount;
  const auto bytes = (count - cpuCount) * sizeof(float);
  for (int pass = 0; pass <= batchCount; ++pass) {
    std::fill(output.begin(), output.end(), std::numeric_limits<float>::quiet_NaN());
    gpu.upload(device, output.data() + cpuCount, bytes);
    gpu.resetPass();
    const auto start = std::chrono::steady_clock::now();
    launch(output.data());
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (!pass) continue;
    if (!(seconds > 0) || !std::isfinite(seconds)) return {};
    samples[pass - 1] = seconds;
    gpu.download(output.data() + cpuCount, device, bytes);
    if (!verify(output.data())) throw std::runtime_error("Inference verification failed");
  }
  return summarizeBatches(samples, 1);
}

template<class Gpu>
BenchResult nativeProjection(Gpu& gpu, BenchMetric metric) {
  MatMulWorkload work(matMulPlan(metric), true);
  const auto& p = work.plan;
  const ProjectionLayout layout{p, gpu.subgroup(p)};
  auto& buf = gpu.buffers;
  gpu.alloc(buf.input, work.a.size() * p.elementBytes());
  gpu.alloc(buf.weights, p.deviceWeightBytes());
  gpu.alloc(buf.output, p.outputSize() * sizeof(float));
  auto stage = [&](const auto& a, const auto& b) {
    if (!p.cpuLayers) gpu.upload(buf.input, a.data(), a.size() * sizeof(a[0]));
    if (p.residentBytes()) gpu.upload(buf.weights, b.data() + p.offsets(p.firstGpuStep()).hostWeight, p.residentBytes());
    if (p.uploads) {
      const auto bytes = p.uploads * p.stepBytes();
      gpu.pin(bytes);
      std::memcpy(buf.pinned, b.data() + p.offsets(p.steps() - p.uploads).hostWeight, bytes);
    }
  };
  if (p.fp16) {
    std::vector<std::uint16_t> a, b;
    layout.pack(work, a, b);
    stage(a, b);
  } else if (layout.subgroup && p.rows > 1) {
    std::vector<float> a, b;
    layout.pack(work, a, b);
    stage(a, b);
  } else stage(work.a, work.b);

  const auto method = gpu.prepareProjection(p);
  if (p.steps() == 1) {
    const auto timing = gpu.timeProjection(p);
    std::vector<float> output(p.outputSize());
    gpu.download(output.data(), buf.output, output.size() * sizeof(float));
    if (!work.verified(output.data())) return {false, "Projection verification failed"};
    return work.result(timing, method + ", device-timed batch");
  }

  const unsigned cpuCount = p.cpuLayers * p.cols;
  const auto timing = timeInference(gpu, p.outputSize(), cpuCount, [&](float* output) {
    if (cpuCount) {
      work.runCpuLayers(output);
      gpu.upload(buf.input, output + cpuCount - p.cols, p.cols * sizeof(float));
    }
    gpu.project(p);
  }, [&](const float* output) {
    if (!p.fp16 || !layout.subgroup) return work.verified(output);
    std::vector<float> unpacked(p.outputSize());
    for (unsigned row = 0; row < p.rows; ++row)
      for (unsigned col = 0; col < p.cols; ++col)
        unpacked[row * p.cols + col] = output[layout.output(row, col)];
    return work.verified(unpacked.data());
  });
  return work.result(timing, method + ", host elapsed", true);
}

template<class Gpu>
BenchResult nativeInference(Gpu& gpu, BenchMetric metric) {
  auto& buf = gpu.buffers;
  auto init = [&](void*& ptr, const auto& values) {
    const auto bytes = values.size() * sizeof(values[0]);
    gpu.alloc(ptr, bytes);
    gpu.upload(ptr, values.data(), bytes);
  };
  if (const auto bits = gemvBits(metric)) {
    QuantizedGemv work(bits);
    constexpr auto width = QuantizedGemv::width;
    init(buf.input, work.activations);
    init(buf.weights, work.packed);
    init(buf.extra, work.scales);
    gpu.alloc(buf.output, width * sizeof(float));
    gpu.prepareGemv(bits);
    const auto timing = timeInference(gpu, width, 0, [&](float*) { gpu.gemv(bits); }, [&](const float* out) {
      return std::equal(work.expected.begin(), work.expected.end(), out);
    });
    return work.result(timing);
  }
  if (const auto tokens = attentionTokens(metric)) {
    Attention work(tokens);
    init(buf.input, work.query);
    init(buf.weights, work.cache);
    gpu.alloc(buf.extra, (Attention::width + 2) * (tokens / 128) * sizeof(float));
    gpu.alloc(buf.output, Attention::width * sizeof(float));
    gpu.prepareAttention(tokens);
    const auto timing = timeInference(gpu, Attention::width, 0, [&](float*) { gpu.attention(tokens); },
                                     [&](const float* out) { return work.verified(out); });
    return work.result(timing, "chunked attention");
  }
  return nativeProjection(gpu, metric);
}

}  // namespace aiz::bench
