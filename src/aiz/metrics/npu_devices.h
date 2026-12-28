#pragma once

#include <aiz/metrics/npu_info.h>

#if defined(AI_Z_PLATFORM_LINUX)
#include <filesystem>
#endif

namespace aiz::detail {

NpuVendor npuVendorForId(std::uint32_t vendorId);

struct NpuModel {
  NpuVendor vendor;
  std::uint32_t device;
  const char* name;
  double tops;
};

const NpuModel* findNpuModel(NpuVendor vendor, std::uint32_t device);
// Apply known performance hints and keep the driver's name when present.
void describeNpu(NpuDeviceInfo& info);

struct NpuProbes {
  NpuAvailability intel;
  NpuAvailability amd;
};

#if defined(AI_Z_PLATFORM_LINUX)
NpuProbes probePlatformNpus(const std::filesystem::path& sys = "/sys");
#else
inline NpuProbes probePlatformNpus() { return {probeIntelNpu(), probeAmdNpu()}; }
#endif

}  // namespace aiz::detail
