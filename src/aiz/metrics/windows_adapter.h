#pragma once

#include <aiz/metrics/telemetry.h>

#include <cstdint>
#include <map>
#include <optional>

namespace aiz::metrics {

struct WindowsAdapter {
  std::optional<std::uint64_t> luid;
  std::uint64_t dedicatedBytes = 0;
};

struct WindowsAdapterCounters {
  std::optional<double> busiestPct, computePct, copyPct;
  std::optional<double> dedicatedGiB, sharedGiB;
};
using WindowsAdapterMap = std::map<std::uint64_t, WindowsAdapterCounters>;

// Only match by adapter identity. A process budget or shared system RAM
// cannot be used as a denominator for dedicated memory occupancy.
inline void applyAdapterCounters(GpuTelemetrySnapshot& gpu, const WindowsAdapter& adapter,
                                 const WindowsAdapterMap& readings) {
  if (!adapter.luid) return;
  if ((!gpu.vramTotalGiB || *gpu.vramTotalGiB <= 0) && adapter.dedicatedBytes)
    gpu.vramTotalGiB = static_cast<double>(adapter.dedicatedBytes) / (1ULL << 30);
  const auto it = readings.find(*adapter.luid);
  if (it == readings.end()) return;
  const auto& pdh = it->second;
  if (!gpu.vramUsedGiB) gpu.vramUsedGiB = pdh.dedicatedGiB;
  if (!gpu.utilPct) gpu.utilPct = pdh.busiestPct;
  if (!gpu.computeUtilPct) gpu.computeUtilPct = pdh.computePct;
  if (!gpu.copyUtilPct) gpu.copyUtilPct = pdh.copyPct;
  if (gpu.source.empty()) gpu.source = "pdh";
}

}  // namespace aiz::metrics
