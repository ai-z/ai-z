#pragma once

#include <aiz/metrics/ram_usage.h>
#include <aiz/metrics/gpu_sensors.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace aiz::ncurses {

#if defined(_WIN32)
// Per-process GPU usage from Windows PDH counters (GPU Engine).
struct WindowsGpuProcessInfo {
  std::uint32_t pid = 0;
  double gpuUtilPct = 0.0;
  double vramUsedGiB = 0.0;
};

// Read per-process GPU utilization and VRAM usage from Windows PDH counters.
// Works for all GPU vendors (Intel, AMD, NVIDIA).
std::vector<WindowsGpuProcessInfo> readWindowsGpuProcessList();
#endif

struct GpuTelemetry : GpuSensors {
  std::optional<double> memUtilPct;
  std::optional<double> watts;
  std::string name;
  std::string source;
  std::optional<double> smActivePct;  // Busy streaming multiprocessors, 0–100%.
};

std::optional<GpuTelemetry> readNvmlGpuTelemetry(unsigned int index, bool includeLink);
#if defined(AI_Z_PLATFORM_WINDOWS)
std::optional<GpuTelemetry> readWindowsGpuTelemetry(unsigned int index, std::optional<std::uint64_t> luid);
#endif

// Returns one representative package temperature per detected CPU device.
std::vector<double> readCpuTemperatures();

#if defined(_WIN32)
// Diagnostics for Windows PDH GPU memory counters.
std::string windowsPdhGpuMemoryDiagnostics();
#endif

std::string formatRamText(const std::optional<RamUsage>& ram);

}  // namespace aiz::ncurses
