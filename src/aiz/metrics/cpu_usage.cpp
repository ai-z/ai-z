#include <aiz/metrics/cpu_usage.h>

#include <utility>

namespace aiz {

std::optional<Sample> CpuUsageCollector::sample() {
  auto previous = std::exchange(previous_, platform::readCpuTimes());
  if (!previous || !previous_) return {};
  const auto busy = previous_->busySince(*previous);
  if (!busy) return {};
  return Sample{*busy, "%", ""};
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
