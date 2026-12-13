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

}  // namespace aiz
