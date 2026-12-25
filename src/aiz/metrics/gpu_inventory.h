#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>
#include <aiz/metrics/nvidia_nvml.h>

#include <algorithm>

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

inline GpuInventory detectGpus() {
  return {nvmlGpuCount().value_or(0), enumerateLinuxGpus()};
}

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

// Windows telemetry has its own DXGI ordering. Build one LUID-based
// benchmark inventory for both the TUI and headless report.
#if defined(AI_Z_PLATFORM_WINDOWS)
GpuInventory detectBenchmarkGpus();
#else
inline GpuInventory detectBenchmarkGpus() { return detectGpus(); }
#endif

}  // namespace aiz
