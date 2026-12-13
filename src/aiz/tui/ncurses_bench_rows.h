#pragma once

#include <aiz/hw/hardware_info.h>
#include "../metrics/gpu_inventory.h"
#include <aiz/tui/tui_core.h>

namespace aiz::ncurses {

void rebuildBenchRows(TuiState& state, const HardwareInfo& hw, unsigned int gpuCount, const GpuInventory& inventory);

}  // namespace aiz::ncurses
