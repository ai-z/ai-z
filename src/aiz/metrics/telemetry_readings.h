#pragma once

#include "nvidia_counters.h"
#include "intel_gpu.h"
#include <aiz/metrics/telemetry.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace aiz::metrics {

#if defined(_WIN32)
// Per-process GPU usage from Windows PDH counters (GPU Engine).
struct WindowsGpuProcessInfo {
  std::uint32_t pid = 0;
  std::optional<double> busiestEngine;
  std::optional<double> memoryGiB;
  double gpuUtilPct = 0.0;
  double vramUsedGiB = 0.0;
};

// Read per-process GPU utilization and VRAM usage from Windows PDH counters.
// Works for all GPU vendors (Intel, AMD, NVIDIA).
std::vector<WindowsGpuProcessInfo> readWindowsGpuProcessList();

struct WindowsAdapterCounters {
  std::optional<double> busiestPct, computePct, copyPct;
  std::optional<double> dedicatedGiB, sharedGiB;
};
std::map<std::uint64_t, WindowsAdapterCounters> readWindowsAdapterCounters();
#endif

struct GpuTelemetry : GpuTelemetrySnapshot {
  std::string name;
};

std::optional<GpuTelemetry> readNvmlGpuTelemetry(unsigned int index, nvml::CounterSelection selected, bool traffic);
#if defined(AI_Z_PLATFORM_WINDOWS)
std::optional<GpuTelemetry> readWindowsGpuTelemetry(unsigned int index, std::optional<std::uint64_t> luid,
                                                     const std::string& pci = {}, IntelGpuSampler* sampler = nullptr,
                                                     IntelReadOptions options = {});
#endif

// Returns one representative package temperature per detected CPU device.
std::vector<double> readCpuTemperatures();

}  // namespace aiz::metrics
