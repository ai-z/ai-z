#include <aiz/metrics/process_list.h>

#include <aiz/platform/process.h>

#include <algorithm>
#include <unordered_map>

namespace aiz {

std::optional<ProcessIdentity> readProcessIdentity(int pid) {
  const auto processes = platform::enumerateUserProcesses();
  for (const auto& p : processes) {
    if (static_cast<int>(p.pid) != pid) continue;
    ProcessIdentity id;
    id.name = p.name;
    id.cmdline = p.cmdline;
    id.ramBytes = p.memoryBytes;
    return id;
  }
  return std::nullopt;
}

bool isUserProcess(int pid) {
  return platform::isUserProcess(static_cast<platform::ProcessId>(pid));
}

std::vector<CpuProcessInfo> ProcessSampler::sampleTop(std::size_t maxCount) {
  std::vector<CpuProcessInfo> out;
  if (maxCount == 0) return out;

  const auto totalJiffies = platform::readTotalCpuJiffies();
  if (!totalJiffies) {
    hasPrev_ = false;
    prevProcJiffies_.clear();
    return out;
  }

  const auto deltaTotal = hasPrev_ && *totalJiffies > prevTotalJiffies_ ? *totalJiffies - prevTotalJiffies_ : 0;

  std::unordered_map<int, ProcessTimes> curProcJiffies;
  curProcJiffies.reserve(1024);

  const auto processes = platform::enumerateUserProcesses();
  for (const auto& p : processes) {
    const int pid = static_cast<int>(p.pid);
    if (pid <= 0) continue;

    curProcJiffies[pid] = {p.startTicks, p.cpuJiffies};

    double cpuPct = 0.0;
    const auto it = prevProcJiffies_.find(pid);
    if (deltaTotal && it != prevProcJiffies_.end() && p.startTicks == it->second.startTicks &&
        p.cpuJiffies >= it->second.cpuJiffies) {
      const auto deltaProc = p.cpuJiffies - it->second.cpuJiffies;
      cpuPct = 100.0 * std::min(deltaProc, deltaTotal) / deltaTotal;
    }

    out.push_back(CpuProcessInfo{pid, p.name, p.cmdline, cpuPct, p.memoryBytes, p.startTicks});
  }

  prevTotalJiffies_ = *totalJiffies;
  prevProcJiffies_ = std::move(curProcJiffies);
  hasPrev_ = true;

  std::sort(out.begin(), out.end(), [](const CpuProcessInfo& a, const CpuProcessInfo& b) {
    if (a.cpuPct != b.cpuPct) return a.cpuPct > b.cpuPct;
    return a.pid < b.pid;
  });

  if (out.size() > maxCount) out.resize(maxCount);
  return out;
}

}  // namespace aiz
