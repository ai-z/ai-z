#pragma once

#include "../metrics/gpu_inventory.h"
#include <aiz/tui/tui_core.h>

namespace aiz::ncurses {

void buildBenchRows(BenchmarkView& view, const GpuInventory& inventory, const std::string& cpuName);
int printBenchmarkTable();

}  // namespace aiz::ncurses
