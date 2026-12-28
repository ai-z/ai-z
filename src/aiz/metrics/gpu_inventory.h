#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>
#include <aiz/metrics/nvidia_nvml.h>

#include <algorithm>
#if defined(AI_Z_PLATFORM_WINDOWS)
#include "windows_adapter.h"
#endif

namespace aiz {

// NVML owns the first indices. DRM indices are local to the remaining list.
struct GpuInventory {
  unsigned int nvmlCount;
  std::vector<LinuxGpuDevice> drm;

  GpuInventory(unsigned int n, std::vector<LinuxGpuDevice> devices)
      : nvmlCount(n), drm(std::move(devices)) {
    if (n) std::erase_if(drm, [](const auto& device) { return device.vendor == GpuVendor::Nvidia; });
  }
  unsigned int size() const { return nvmlCount + static_cast<unsigned int>(drm.size()); }
  const LinuxGpuDevice* device(unsigned int index) const {
    return index >= nvmlCount && index < size() ? &drm[index - nvmlCount] : nullptr;
  }
};

// Identity and fallback source shared by one-shot and streaming samplers.
struct GpuTelemetry;
GpuTelemetry gpuMetadata(const GpuInventory& inventory, unsigned int index);

#if defined(AI_Z_PLATFORM_WINDOWS)
// DXGI adapters also carry their LUID for per-device telemetry.
GpuInventory detectGpus();
// DXGI session identities for NVML adapters, matched by unambiguous PCI address.
std::vector<metrics::WindowsAdapter> windowsNvmlAdapters(unsigned count);
#else
inline GpuInventory detectGpus() {
  return {nvmlGpuCount().value_or(0), enumerateLinuxGpus()};
}
#endif

// Static adapter information shared by the hardware report and dmon.
struct GpuDetails {
  std::string name;
  double memoryGiB = 0;
  std::string computeDriver;
  bool openClMemory = false;
};

#if defined(AI_Z_PLATFORM_LINUX)
GpuDetails readDrmGpuDetails(const GpuInventory& inventory, unsigned index);
#endif

inline GpuInventory detectBenchmarkGpus() { return detectGpus(); }

}  // namespace aiz
