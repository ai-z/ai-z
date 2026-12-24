#pragma once

#include <aiz/bench/bench.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace aiz::bench {

// Each invocation writes one 32-bit checksum. Time only the kernel, then
// verify a sample of the final dispatch before accepting a throughput.
inline constexpr std::uint32_t workItems = 1u << 18;
inline constexpr std::uint32_t iterations = 256;
inline constexpr int warmups = 2;
inline constexpr int minDispatches = 10;
inline constexpr int batchCount = 5;
using Sample = std::array<std::uint32_t, 4>;

// Cover the first and last work groups and two groups in between. These
// indices exercise all four floating-point seeds as well as distinct dots.
inline constexpr std::uint32_t sampleId(std::size_t i) {
  return static_cast<std::uint32_t>(i * (workItems - 1) / (Sample{}.size() - 1));
}

struct KernelTiming {
  double seconds = 0;
  int dispatches = minDispatches;
  double spreadPct = 0;

  bool valid() const {
    return dispatches > 0 && seconds > 0 && std::isfinite(seconds) && spreadPct >= 0 && std::isfinite(spreadPct);
  }

  void describe(std::ostream& out) const {
    out << " (median of " << batchCount << " x " << dispatches << ", "
        << std::setprecision(1) << spreadPct << "% timing spread)";
  }
};

// Warm up for about 100 ms, bounded even on very fast devices. Estimate
// batch size once so all five samples cover exactly the same amount of work.
template <class Batch>
KernelTiming measureKernels(Batch batch) {
  double warm = 0;
  int dispatches = minDispatches;
  for (int count = warmups; count <= 1024 && warm < 0.100; count *= 2) {
    const double seconds = batch(count);
    if (!(seconds > 0) || !std::isfinite(seconds)) return {};
    warm += seconds;
    // Aim for at least 5 ms of GPU work per batch, with a bounded queue.
    dispatches = static_cast<int>(std::clamp(std::ceil(0.005 * count / seconds), double(minDispatches), 256.0));
  }
  std::array<double, batchCount> samples{};
  for (auto& seconds : samples) {
    seconds = batch(dispatches);
    if (!(seconds > 0) || !std::isfinite(seconds)) return {};
  }
  std::sort(samples.begin(), samples.end());
  const double median = samples[samples.size() / 2];
  return {median, dispatches, 100.0 * (samples.back() - samples.front()) / median};
}

inline bool integer(BenchMetric metric) {
  return metric == BenchMetric::Int4 || metric == BenchMetric::Int8;
}

inline const char* metricName(BenchMetric metric) {
  switch (metric) {
    case BenchMetric::VramRead: return "VRAM Read";
    case BenchMetric::VramWrite: return "VRAM Write";
    case BenchMetric::VramCopy: return "VRAM Copy";
    case BenchMetric::Fp16: return "FP16";
    case BenchMetric::Fp32: return "FP32";
    case BenchMetric::Fp64: return "FP64";
    case BenchMetric::Int8: return "INT8";
    case BenchMetric::Int4: return "INT4";
    case BenchMetric::GemmFp16: return "FP16 GEMM";
    case BenchMetric::GemmBf16: return "BF16 GEMM";
    case BenchMetric::GemmInt8: return "INT8 GEMM";
    default: return "unknown";
  }
}

// Pass this at dispatch time. The FP16 recurrence stays in the range of
// exactly representable integers. The other precisions use a non-unit factor.
inline float multiplier(BenchMetric metric) {
  return metric == BenchMetric::Fp16 ? 1.0f : 0.9990234375f;
}

// One untimed step with the smallest binary16 number above one. For
// seeds 0..3, half products plus their increments round to 1, 3, 5 and
// 7 + 1/256 (nearest-even) or 7 (toward zero). FP32 sums to 16 + 6/1024.
inline constexpr float halfProbeFactor = 1.0f + 1.0f / 1024;
inline bool halfProbeVerified(std::uint32_t bits) {
  float sum;
  std::memcpy(&sum, &bits, sizeof(sum));
  return sum == 16.0f + 1.0f / 256 || sum == 16.0f;
}

template <class T>
float expectedFma(unsigned id, float factor) {
  float sum = 0;
  for (unsigned lane = 0; lane < 4; ++lane) {
    const T seed = static_cast<T>((id & 3) + lane);
    T x = seed;
    for (unsigned i = 0; i < iterations; ++i) x = std::fma(x, T(factor), seed + T(1));
    // In FP64 capture the low bits lost on conversion to FP32. A kernel
    // using single precision by mistake would produce zero residuals.
    if constexpr (sizeof(T) == sizeof(double)) x -= static_cast<T>(static_cast<float>(x));
    sum += static_cast<float>(x);
  }
  return sum;
}

// Signed two's-complement lanes, accumulated into a 32-bit integer. Feeding
// the previous dot product back into the next input keeps each step live.
inline std::int32_t expectedDot(unsigned id, unsigned bits) {
  std::uint32_t a = (id * 2654435761u) ^ 0x1234abcdu;
  std::uint32_t b = (id * 2246822519u) ^ 0x0f1e2d3cu;
  const auto lane = [bits](std::uint32_t value) {
    const int sign = 1 << (bits - 1);
    return (static_cast<int>(value & ((1u << bits) - 1)) ^ sign) - sign;
  };
  std::int32_t acc = 1;
  for (unsigned i = 0; i < iterations; ++i) {
    for (unsigned j = 0; j < 32; j += bits) acc += lane(a >> j) * lane(b >> j);
    a = std::rotl(a ^ static_cast<std::uint32_t>(acc), 1);
    b = std::rotl(b, 3);
  }
  return acc;
}

inline bool verified(BenchMetric metric, const Sample& sample) {
  for (unsigned i = 0; i < sample.size(); ++i) {
    if (integer(metric)) {
      const auto expected = expectedDot(sampleId(i), metric == BenchMetric::Int4 ? 4 : 8);
      if (sample[i] != static_cast<std::uint32_t>(expected)) return false;
    } else {
      // The manylinux2014 wheel toolchain lacks std::bit_cast.
      float x;
      static_assert(sizeof(x) == sizeof(sample[i]));
      std::memcpy(&x, &sample[i], sizeof(x));
      const float expected = metric == BenchMetric::Fp64 ? expectedFma<double>(sampleId(i), multiplier(metric))
                                                         : expectedFma<float>(sampleId(i), multiplier(metric));
      // Some Vulkan drivers contract the FMA differently. Allow rounding noise.
      const float tolerance = metric == BenchMetric::Fp64 ? 1e-8f : 0.00002f * std::abs(expected);
      if (!std::isfinite(x) || std::abs(x - expected) > tolerance) return false;
    }
  }
  return true;
}

inline BenchResult computeResult(BenchMetric metric, KernelTiming timing, const Sample& sample, bool emulated) {
  if (!timing.valid()) return {false, "Invalid GPU timing"};
  if (!verified(metric, sample)) return {false, "GPU arithmetic verification failed"};
  // Four independent FMAs or one packed dot (4 signed bytes / 8 nibbles).
  // Count a multiply and an add for each lane, excluding packing and indexing.
  const int lanes = metric == BenchMetric::Int4 ? 8 : 4;
  const double ops = double(workItems) * iterations * timing.dispatches * lanes * 2;
  const double rate = ops / timing.seconds / 1e9;
  if (!std::isfinite(rate) || rate <= 0) return {false, "Invalid GPU throughput"};
  std::ostringstream out;
  out << std::fixed << std::setprecision(2) << rate << (integer(metric) ? " GOPS" : " GFLOPS");
  if (emulated) out << " (emulated)";
  timing.describe(out);
  return {true, out.str(), rate, std::nullopt, emulated};
}

}  // namespace aiz::bench
