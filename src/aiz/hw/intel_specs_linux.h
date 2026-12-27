#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>

namespace aiz::hw {

// Fill gaps in one adapter's Sysman specification lines.
void appendIntelLinuxSpecs(std::vector<std::string>& specs, const LinuxGpuDevice& device);

}  // namespace aiz::hw
