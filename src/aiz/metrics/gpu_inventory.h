#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>
#include <aiz/metrics/nvidia_nvml.h>

#include <utility>

namespace aiz {

struct NvmlAdapter {
  std::string name{};
  std::string pciSlotName{};
  std::optional<std::uint64_t> luid{};
  std::uint64_t dedicatedBytes = 0;

  bool operator==(const NvmlAdapter&) const = default;
};

std::vector<NvmlAdapter> detectNvmlAdapters();

// NVML owns the first indices. DRM or DXGI supplies the remaining cards.
struct GpuInventory {
  std::vector<NvmlAdapter> nvml;
  std::vector<LinuxGpuDevice> drm;

  GpuInventory(std::vector<NvmlAdapter> nvidia, std::vector<LinuxGpuDevice> devices);
  GpuInventory(unsigned count, std::vector<LinuxGpuDevice> devices)
      : GpuInventory(std::vector<NvmlAdapter>(count), std::move(devices)) {}

  unsigned nvmlCount() const { return static_cast<unsigned>(nvml.size()); }
  unsigned size() const { return nvmlCount() + static_cast<unsigned>(drm.size()); }
  const LinuxGpuDevice* device(unsigned index) const {
    return index >= nvmlCount() && index < size() ? &drm[index - nvmlCount()] : nullptr;
  }
};

GpuInventory detectGpus();

// Identity and fallback source shared by one-shot and streaming samplers.
struct GpuTelemetry;
GpuTelemetry gpuMetadata(const GpuInventory& inventory, unsigned int index);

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
