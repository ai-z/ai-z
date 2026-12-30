#pragma once

#include <aiz/bench/factory.h>
#include "../metrics/gpu_inventory.h"

#include <vector>

namespace aiz {

// Shared catalog for the TUI and report. Runtime ordinals belong to
// individual backends and may differ from the displayed GPU number.
using GpuBenchmarks = std::vector<BenchSpec>;
GpuBenchmarks makeGpuBenchmarks(unsigned index, const GpuInventory& inventory, BenchCategory category = BenchCategory::Basic);

namespace bench {

struct DevicePlan {
  enum class Kind { Cpu, Gpu } kind;
  unsigned index;
  std::string name;
  std::vector<BenchSpec> tests;
};

std::vector<DevicePlan> catalog(const GpuInventory& inventory, std::string cpuName, BenchCategory category = BenchCategory::Basic);

std::unique_ptr<IBenchmark> cpuMatMul(BenchMetric metric);
std::unique_ptr<IBenchmark> cpuMemoryCopy(BenchMetric metric);
std::unique_ptr<IBenchmark> openClTransfer(unsigned index, BenchMetric metric);

}  // namespace bench

std::unique_ptr<IBenchmark> makeCudaCompute(unsigned int index, BenchMetric metric);
std::unique_ptr<IBenchmark> makeVulkanCompute(unsigned int index, BenchMetric metric);
std::unique_ptr<IBenchmark> makeOpenClCompute(unsigned int index, BenchMetric metric);

}  // namespace aiz
