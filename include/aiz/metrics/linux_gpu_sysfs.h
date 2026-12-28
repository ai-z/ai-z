#pragma once

#include <aiz/metrics/gpu_sensors.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace aiz {

enum class GpuVendor {
  Unknown,
  Nvidia,
  Amd,
  Intel,
};

struct LinuxGpuDevice {
  unsigned int index = 0;          // stable index within our enumeration
  std::string drmCard{};           // e.g. "card0"
  std::string sysfsDevicePath{};   // e.g. "/sys/class/drm/card0/device"
  std::string pciSlotName{};       // e.g. "0000:03:00.0" (from PCI_SLOT_NAME)
  GpuVendor vendor = GpuVendor::Unknown;
  std::string driver{};           // e.g. "amdgpu", "i915", "xe", "nvidia"
  std::string name{};
  std::optional<std::uint64_t> luid{};  // DXGI identity on Windows.
  std::uint64_t dedicatedBytes = 0;  // Dedicated GPU memory if reported at enumeration.
};

struct LinuxGpuTelemetry : GpuSensors {
  std::optional<double> watts;
  std::string name;
  std::string source;
};

// Returns a best-effort enumeration of GPUs on Linux via /sys/class/drm.
// On non-Linux platforms, returns an empty list.
std::vector<LinuxGpuDevice> enumerateLinuxGpus();

// Convenience wrapper around enumerateLinuxGpus().size().
unsigned int linuxGpuCount();

// Reads best-effort telemetry for the GPU with the given index in enumerateLinuxGpus().
// Returns nullopt if sysfs data is unavailable.
std::optional<LinuxGpuTelemetry> readLinuxGpuTelemetry(unsigned int index);
std::optional<LinuxGpuTelemetry> readLinuxGpuTelemetry(const std::vector<LinuxGpuDevice>& gpus, unsigned int index);

}  // namespace aiz
