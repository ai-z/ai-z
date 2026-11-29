#include <aiz/metrics/cpu_usage.h>

#include <aiz/platform/metrics/cpu.h>

namespace aiz {

std::optional<Sample> CpuUsageCollector::sample() {
  const auto times = platform::readCpuTimes();
  if (!times) return std::nullopt;

  const std::uint64_t idle = times->idle;
  const std::uint64_t total = times->total;

  if (!hasPrev_) {
    hasPrev_ = true;
    prevIdle_ = idle;
    prevTotal_ = total;
    return Sample{0.0, "%", "warming"};
  }

  const std::uint64_t idleDelta = idle - prevIdle_;
  const std::uint64_t totalDelta = total - prevTotal_;
  prevIdle_ = idle;
  prevTotal_ = total;

  if (totalDelta == 0) {
    return Sample{0.0, "%", ""};
  }

  const double busy = 100.0 * (1.0 - (static_cast<double>(idleDelta) / static_cast<double>(totalDelta)));
  return Sample{busy, "%", ""};
}

std::optional<Sample> maxCpuCoreUsage(std::span<const CpuCoreUsage> cores) {
  std::optional<Sample> hottest;
  for (const auto& core : cores) {
    if (core.busyPct && (!hottest || *core.busyPct > hottest->value)) {
      hottest = Sample{*core.busyPct, "%", ""};
    }
  }

  return hottest;
}

std::optional<Sample> CpuMaxCoreUsageCollector::sample() {
  return maxCpuCoreUsage(cores_.sample());
}

}  // namespace aiz
