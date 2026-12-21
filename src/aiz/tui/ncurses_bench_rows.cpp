#include "ncurses_bench_rows.h"

#include <aiz/bench/factory.h>
#include "../bench/gpu_benchmarks.h"
#include "ncurses_probe.h"

#include <algorithm>
#include <utility>

namespace aiz::ncurses {

void buildBenchRows(TuiState& state, const HardwareInfo& hw, unsigned int gpuCount, const GpuInventory& inventory) {
  auto& view = state.benchmarks;
  const auto names = parseGpuNames(hw, gpuCount);
  for (unsigned int i = 0; i < gpuCount; ++i) {
    const auto* device = inventory.device(i);
    std::string name = device && !device->name.empty() ? device->name : names[i];
    if (name == "GPU" + std::to_string(i)) {
      name = i < state.gpuDeviceNames.size() ? state.gpuDeviceNames[i] : "";
    }
    BenchDevice gpu{"GPU " + std::to_string(i), name, {}};
    for (auto& spec : makeGpuBenchmarks(i, inventory, gpuCount)) gpu.tests.emplace_back(std::move(spec));
    // Preserve the factory's backend order within each measurement.
    std::stable_sort(gpu.tests.begin(), gpu.tests.end(), [](const auto& a, const auto& b) {
      return a.spec.metric < b.spec.metric;
    });
    view.devices.push_back(std::move(gpu));
  }

  BenchDevice cpu{"CPU", hw.cpuName, {}};
  cpu.tests.emplace_back(BenchSpec{BenchMetric::MatMul, "CPU", makeOrtCpuMatMulBenchmark()});
  cpu.tests.emplace_back(BenchSpec{BenchMetric::Memory, "CPU", makeOrtCpuMemoryBandwidthBenchmark()});
  view.devices.push_back(std::move(cpu));
  for (int d = 0; d < static_cast<int>(view.devices.size()); ++d) {
    const auto& tests = view.devices[d].tests;
    for (int i = 0; i < static_cast<int>(tests.size()); ++i) {
      if (tests[i].available) {
        view.selected = {d, i};
        return;
      }
    }
  }
}

}  // namespace aiz::ncurses
