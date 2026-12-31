#pragma once

#include "gpu_compute.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>

namespace aiz::bench::vram {

inline bool isMemory(BenchMetric metric) {
  return metric == BenchMetric::VramRead || metric == BenchMetric::VramWrite || metric == BenchMetric::VramCopy;
}

// Every lane processes one aligned uint4 per pass. Consecutive lanes access
// consecutive vectors, then advance by one grid. Keep the shader ABI identical
// across backends. Mode 0 also initializes the input for reads and copies.
inline constexpr std::uint32_t write = 0, read = 1, copy = 2;
using Vector = std::array<std::uint32_t, 4>;
using Samples = std::array<Vector, 3>;
inline constexpr std::size_t gridBytes = workItems * sizeof(Vector);
inline constexpr std::size_t targetBytes = 256u << 20;
inline constexpr std::size_t minimumBytes = 128u << 20;

struct Plan {
  std::uint32_t mode;
  std::uint32_t passes;

  explicit Plan(BenchMetric metric, std::uint64_t limit = targetBytes)
      : mode(metric == BenchMetric::VramRead ? read : metric == BenchMetric::VramCopy ? copy : write),
        passes(static_cast<std::uint32_t>(std::min<std::uint64_t>(limit, targetBytes) / gridBytes)) {}

  std::size_t bytes() const { return passes * gridBytes; }
  std::size_t scratchBytes() const {
    if (mode == read) return gridBytes;  // One checksum per work item.
    if (mode == copy) return bytes();
    return sizeof(Vector);  // Unused second binding in the write kernel.
  }
  std::size_t sampleOffset(std::size_t i) const {
    const auto size = mode == read ? gridBytes : bytes();
    return i == 0 ? 0 : i == 1 ? size / 2 : size - sizeof(Vector);
  }
};

// Try the complete buffer pair at each size. Alloc returns false only for
// out-of-memory and throws on other driver errors. The caller owns successful
// allocations, including the first buffer if the second allocation throws.
template <class Pointer, class Alloc, class Free>
Plan allocateBuffers(BenchMetric metric, Pointer& data, Pointer& scratch, Alloc alloc, Free free) {
  for (const auto limit : {targetBytes, minimumBytes}) {
    Plan plan(metric, limit);
    Pointer buffer{};
    if (!alloc(buffer, plan.bytes())) continue;
    data = buffer;
    Pointer second{};
    if (alloc(second, plan.scratchBytes())) {
      scratch = second;
      return plan;
    }
    free(data);
    data = {};
  }
  throw std::runtime_error("Insufficient GPU memory for 128 MiB VRAM workload");
}

// Index-dependent data avoids filling the entire buffer with a constant.
// Use unsigned arithmetic to match wrapping vector sums on the device.
inline Vector pattern(std::uint32_t index) {
  return {index * 2654435761u + 1u, index * 2246822519u + 3u,
          index * 3266489917u + 5u, index * 668265263u + 7u};
}

inline Vector expected(const Plan& plan, std::uint32_t index) {
  if (plan.mode != read) return pattern(index);
  Vector sum{};
  for (unsigned i = 0; i < plan.passes; ++i) {
    const auto v = pattern(index + i * workItems);
    for (unsigned j = 0; j < 4; ++j) sum[j] += v[j];
  }
  return sum;
}

inline BenchResult result(const Plan& plan, KernelTiming timing, const Samples& samples) {
  if (plan.bytes() < minimumBytes) return {false, "GPU buffer limit below 128 MiB"};
  if (!timing.valid()) return {false, "Invalid GPU memory timing"};
  for (std::size_t i = 0; i < samples.size(); ++i) {
    const auto index = static_cast<std::uint32_t>(plan.sampleOffset(i) / sizeof(Vector));
    if (samples[i] != expected(plan, index)) return {false, "GPU memory verification failed"};
  }
  // Effective bandwidth excludes checksum stores and host transfers. A copy
  // reads and writes the full buffer, so it contributes twice the traffic.
  const double traffic = double(plan.bytes()) * timing.dispatches * (plan.mode == copy ? 2 : 1);
  const double rate = traffic / timing.seconds / 1e9;
  if (!std::isfinite(rate) || rate <= 0) return {false, "Invalid GPU memory bandwidth"};
  std::ostringstream out;
  out << std::fixed << std::setprecision(2) << rate << " GB/s (" << (plan.bytes() >> 20) << " MiB";
  if (plan.mode == copy) out << ", read + write";
  out << ") (device-timed batch)";
  timing.describe(out);
  return {true, out.str(), rate, std::nullopt, false, std::to_string(plan.bytes() >> 20) + " MiB, device-timed batch"};
}

}  // namespace aiz::bench::vram
