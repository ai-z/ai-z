#include "process_sampler.h"
#include "../../metrics/telemetry_readings.h"

#include <algorithm>
#include <windows.h>

namespace aiz::platform {

std::optional<double> processCpuPercent(uint64_t ticks, double seconds, unsigned processors) {
  if (seconds <= 0 || processors == 0) return std::nullopt;
  // GetProcessTimes counts 100 ns ticks across every thread and processor group.
  return std::clamp(ticks / (seconds * 100000.0 * processors), 0.0, 100.0);
}

std::vector<WindowsProcessReading> WindowsProcessSampler::sample() {
  const auto now = std::chrono::steady_clock::now();
  const double seconds = std::chrono::duration<double>(now - sampled_).count();
  const auto processors = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
  std::map<uint32_t, metrics::WindowsGpuProcessInfo> graphics;
  for (const auto& gpu : metrics::readWindowsGpuProcessList()) graphics.emplace(gpu.pid, gpu);
  std::map<uint32_t, WindowsProcess> current;
  std::vector<WindowsProcessReading> rows;
  for (auto& process : enumerateWindowsProcesses()) {
    auto& reading = rows.emplace_back();
    reading.process = std::move(process);
    const auto& p = reading.process;
    const auto it = previous_.find(p.pid);
    if (p.created && it != previous_.end() && p.created == it->second.created) {
      const auto& prior = it->second;
      if (p.cpuTicks && prior.cpuTicks && *p.cpuTicks >= *prior.cpuTicks)
        reading.cpu = processCpuPercent(*p.cpuTicks - *prior.cpuTicks, seconds, processors);
      if (seconds > 0 && p.readBytes && prior.readBytes && *p.readBytes >= *prior.readBytes)
        reading.readBytesPerSecond = (*p.readBytes - *prior.readBytes) / seconds;
      if (seconds > 0 && p.writeBytes && prior.writeBytes && *p.writeBytes >= *prior.writeBytes)
        reading.writeBytesPerSecond = (*p.writeBytes - *prior.writeBytes) / seconds;
      if (const auto g = graphics.find(p.pid); g != graphics.end()) {
        reading.gpu = g->second.busiestEngine;
        reading.gpuMemoryGiB = g->second.memoryGiB;
      }
    }
    current.emplace(p.pid, p);
  }
  previous_.swap(current);
  sampled_ = now;
  return rows;
}
}  // namespace aiz::platform
