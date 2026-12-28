#include <aiz/metrics/gpu_memory_util.h>
#include <aiz/metrics/gpu_usage.h>
#include <aiz/metrics/gpu_sampler.h>

#include "nvidia_counters.h"

namespace aiz {
namespace {

std::optional<Sample> usage(bool memory) {
  if (const auto summary = nvml::summary()) {
    const auto pct = memory ? summary->memoryActivity : summary->utilization;
    if (pct) return Sample{*pct, "%", "nvml (" + std::to_string(summary->devices) + ")"};
  }
  const auto gpu = sampleGpuTelemetry(0);
  if (!gpu) return {};
  auto pct = memory ? gpu->memActivityPct : gpu->utilPct;
  // Preserve the legacy scalar fallback where memory controller activity
  // was not available. Per-device APIs always expose these independently.
  if (memory && !pct && gpu->vendor != GpuVendor::Amd && gpu->vendor != GpuVendor::Nvidia)
    pct = gpu->vramPercent();
  if (pct) return Sample{*pct, "%", gpu->source};
  return {};
}

}  // namespace

std::optional<Sample> GpuUsageCollector::sample() { return usage(false); }
std::optional<Sample> GpuMemoryUtilCollector::sample() { return usage(true); }

}  // namespace aiz
