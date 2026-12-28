#pragma once

#include <aiz/hw/hardware_info.h>

namespace aiz::hw {

std::string nvmlVramSummary();
void populateNpus(HardwareInfo& info);

}  // namespace aiz::hw
