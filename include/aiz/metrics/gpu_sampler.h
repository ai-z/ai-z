#pragma once

#include <optional>
#include <string>
#include <vector>
#include <aiz/metrics/linux_gpu_sysfs.h>

namespace aiz {

/// Unified GPU telemetry for library consumers.
/// Aggregates data from NVML and platform-specific sources.
struct GpuTelemetry : GpuSensors {
  unsigned int index = 0;
  std::string name;
  GpuVendor vendor = GpuVendor::Unknown;

  std::optional<double> powerWatts;
  std::string source;
  std::string pciSlotName;
  std::optional<std::string> engineSource() const {
    if (engineUtilPct.empty()) return {};
    return source.ends_with("+fdinfo") ? "clients" : "device";
  }

  std::optional<double> smActivePct;  // Requires successive samples from the same GPU reader.
};

/// Returns total GPU count across all backends (NVML + DRM or DXGI).
unsigned int gpuCount();

/// Sample telemetry for a specific GPU by index.
/// NVML devices first, then other DRM or DXGI adapters. AMD uses AMD SMI, ROCm SMI and sysfs.
/// Returns nullopt if the index is invalid or no data available.
std::optional<GpuTelemetry> sampleGpuTelemetry(unsigned int index);

/// Sample telemetry for all detected GPUs.
std::vector<GpuTelemetry> sampleAllGpuTelemetry();

}  // namespace aiz
