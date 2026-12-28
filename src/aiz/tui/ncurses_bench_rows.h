#pragma once

#include <aiz/hw/hardware_info.h>
#include "../metrics/gpu_inventory.h"
#include <aiz/tui/tui_core.h>

namespace aiz::ncurses {

void buildBenchRows(BenchmarkView& view, const HardwareInfo& hw, unsigned int gpuCount,
                    const GpuInventory& inventory, const std::vector<std::string>& fallbackNames);
std::string runBenchmarkTable();

}  // namespace aiz::ncurses
