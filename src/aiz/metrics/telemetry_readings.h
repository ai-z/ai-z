#pragma once

#include "nvidia_counters.h"
#include "intel_gpu.h"
#if defined(AI_Z_PLATFORM_WINDOWS)
#include "windows_adapter.h"
#endif
#include <aiz/metrics/telemetry.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#if defined(AI_Z_PLATFORM_LINUX)
namespace aiz::platform::probe { class Client; }
#endif

namespace aiz::metrics {

#if defined(AI_Z_PLATFORM_WINDOWS)
WindowsProcessMap readWindowsProcessCounters();
WindowsAdapterMap readWindowsAdapterCounters();
#endif

struct GpuTelemetry : GpuTelemetrySnapshot {
  std::string name;
};

std::optional<GpuTelemetry> readNvmlGpuTelemetry(unsigned int index, nvml::CounterSelection selected, bool traffic);
#if defined(AI_Z_PLATFORM_LINUX)
std::optional<GpuTelemetry> readNvmlStream(platform::probe::Client& client, unsigned index,
                                           nvml::CounterSelection selected, bool traffic, bool sm);
#elif defined(AI_Z_PLATFORM_WINDOWS)
std::optional<GpuTelemetry> readWindowsGpuTelemetry(std::uint64_t luid,
                                                     const std::string& pci = {}, IntelGpuSampler* sampler = nullptr,
                                                     IntelReadOptions options = {});
#endif

// Returns one representative package temperature per detected CPU device.
std::vector<double> readCpuTemperatures();
#if defined(AI_Z_PLATFORM_LINUX)
std::vector<double> readCpuTemperatures(const std::filesystem::path& hwmonRoot);
#endif

}  // namespace aiz::metrics
