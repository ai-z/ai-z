#pragma once

#include <aiz/bench/bench.h>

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
inline constexpr int repeats = 10;
using Sample = std::array<std::uint32_t, 4>;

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
    default: return "unknown";
  }
}

// Pass this at dispatch time. The FP16 recurrence stays in the range of
// exactly representable integers. The other precisions use a non-unit factor.
inline float multiplier(BenchMetric metric) {
  return metric == BenchMetric::Fp16 ? 1.0f : 0.9990234375f;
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
      const auto expected = expectedDot(i, metric == BenchMetric::Int4 ? 4 : 8);
      if (sample[i] != static_cast<std::uint32_t>(expected)) return false;
    } else {
      // The manylinux2014 wheel toolchain lacks std::bit_cast.
      float x;
      static_assert(sizeof(x) == sizeof(sample[i]));
      std::memcpy(&x, &sample[i], sizeof(x));
      const float expected = metric == BenchMetric::Fp64 ? expectedFma<double>(i, multiplier(metric))
                                                         : expectedFma<float>(i, multiplier(metric));
      // Some Vulkan drivers contract the FMA differently. Allow rounding noise.
      const float tolerance = metric == BenchMetric::Fp64 ? 1e-8f : 0.00002f * std::abs(expected);
      if (!std::isfinite(x) || std::abs(x - expected) > tolerance) return false;
    }
  }
  return true;
}

inline BenchResult computeResult(BenchMetric metric, double seconds, const Sample& sample, bool emulated) {
  if (!(seconds > 0) || !std::isfinite(seconds)) return {false, "Invalid GPU timing"};
  if (!verified(metric, sample)) return {false, "GPU arithmetic verification failed"};
  // Four independent FMAs or one packed dot (4 signed bytes / 8 nibbles).
  // Count a multiply and an add for each lane, excluding packing and indexing.
  const int lanes = metric == BenchMetric::Int4 ? 8 : 4;
  const double ops = double(workItems) * iterations * repeats * lanes * 2;
  const double rate = ops / seconds / 1e9;
  if (!std::isfinite(rate) || rate <= 0) return {false, "Invalid GPU throughput"};
  std::ostringstream out;
  out << std::fixed << std::setprecision(2) << rate << (integer(metric) ? " GOPS" : " GFLOPS");
  if (emulated) out << " (emulated)";
  return {true, out.str(), rate, std::nullopt, emulated};
}

}  // namespace aiz::bench
