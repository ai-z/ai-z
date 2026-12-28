#pragma once

#include <aiz/metrics/amd_adlx.h>
#include <aiz/metrics/linux_gpu_sysfs.h>

#include <filesystem>

namespace aiz::hw {

// One board at hardware probe time. A missing size, count or clock is zero.
struct AmdSpecs {
  std::string architecture, deviceType, memoryType, memoryVendor, vbios, driverVersion;
  std::string av1;
  double maxBandwidthGBps = 0;
  unsigned computeUnits = 0, memoryBusBits = 0, deviceId = 0;
  unsigned graphicsMaxMHz = 0, memoryMaxMHz = 0;
  std::uint64_t l2KiB = 0, l3KiB = 0;
  std::uint64_t powerCapUw = 0, minPowerUw = 0, maxPowerUw = 0;
  std::optional<AmdPcieLink> link, maxLink;
};

#if defined(AI_Z_PLATFORM_WINDOWS)
AmdSpecs readAdlxSpecs(const std::optional<AmdAdapterLuid>& luid);
#elif defined(AI_Z_PLATFORM_LINUX)
AmdSpecs readAmdSmiSpecs(const std::string& pciSlotName);
void fillAmdLinuxSpecs(AmdSpecs& specs, const LinuxGpuDevice& device,
                       const std::filesystem::path& nodes = "/sys/class/kfd/kfd/topology/nodes");
#endif
void appendAmdSpecs(std::vector<std::string>& lines, const AmdSpecs& specs);

}  // namespace aiz::hw
