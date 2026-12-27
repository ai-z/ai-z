#pragma once

#include "process_inventory.h"
#include <chrono>
#include <map>

namespace aiz::platform {
struct WindowsProcessReading {
  WindowsProcess process;
  std::optional<double> cpu, gpu, gpuMemoryGiB, readBytesPerSecond, writeBytesPerSecond;
};

std::optional<double> processCpuPercent(uint64_t ticks, double seconds, unsigned processors);

class WindowsProcessSampler {
public:
  std::vector<WindowsProcessReading> sample();
private:
  std::map<uint32_t, WindowsProcess> previous_;
  std::chrono::steady_clock::time_point sampled_{};
};
}  // namespace aiz::platform
