#include "pages.h"
#include "../tui/ncurses_telemetry.h"
#include <aiz/platform/process.h>
#include <algorithm>

using nlohmann::json;

json WindowsProcesses::sample() {
  const auto now = std::chrono::steady_clock::now();
  const double seconds = std::chrono::duration<double>(now - sampled_).count();
  const auto total = aiz::platform::readTotalCpuJiffies();
  const auto processes = aiz::platform::enumerateWindowsProcesses();
  std::map<uint32_t, aiz::ncurses::WindowsGpuProcessInfo> graphics;
  for (const auto& gpu : aiz::ncurses::readWindowsGpuProcessList()) graphics.emplace(gpu.pid, gpu);

  std::map<uint32_t, aiz::platform::WindowsProcess> current;
  json result = json::array();
  for (const auto& p : processes) {
    json row = {{"pid", p.pid}, {"name", p.name}, {"path", p.path}};
    if (p.created) row["created"] = *p.created;
    if (p.workingSet) row["workingSet"] = *p.workingSet;
    const auto it = previous_.find(p.pid);
    if (p.created && it != previous_.end() && p.created == it->second.created) {
      const auto& prior = it->second;
      if (p.cpuTicks && prior.cpuTicks && *p.cpuTicks >= *prior.cpuTicks &&
          total && systemTime_ && *total > *systemTime_) {
        row["cpu"] = 100.0 * (*p.cpuTicks - *prior.cpuTicks) / (*total - *systemTime_);
      }
      if (seconds > 0 && p.readBytes && prior.readBytes && *p.readBytes >= *prior.readBytes)
        row["read"] = (*p.readBytes - *prior.readBytes) / seconds;
      if (seconds > 0 && p.writeBytes && prior.writeBytes && *p.writeBytes >= *prior.writeBytes)
        row["write"] = (*p.writeBytes - *prior.writeBytes) / seconds;
      if (const auto g = graphics.find(p.pid); g != graphics.end()) {
        if (g->second.busiestEngine) row["gpu"] = *g->second.busiestEngine;
        if (g->second.memoryGiB) row["gpuMemory"] = *g->second.memoryGiB;
      }
    }
    current.emplace(p.pid, p);
    result.push_back(std::move(row));
  }
  previous_.swap(current);
  sampled_ = now;
  systemTime_ = total;
  return result;
}
