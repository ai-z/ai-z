#pragma once

#include <aiz/hw/hardware_info.h>

namespace aiz::hw {

std::string nvmlVramSummary();
void populateNvidiaVersions(HardwareInfo& info);
void populateNpus(HardwareInfo& info);

}  // namespace aiz::hw
