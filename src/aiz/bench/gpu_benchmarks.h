#pragma once

#include <aiz/bench/factory.h>
#include <aiz/metrics/linux_gpu_sysfs.h>

#include <vector>

namespace aiz {

// Shared ordering for the TUI and report. HIP resolves by PCI slot, since
// HIP_VISIBLE_DEVICES can change runtime indices independently of DRM.
using GpuBenchmarks = std::vector<std::unique_ptr<IBenchmark>>;
GpuBenchmarks makeGpuBenchmarks(unsigned int index, const LinuxGpuDevice* device);

}  // namespace aiz
