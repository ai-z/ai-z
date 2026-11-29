#include "cpu_linux.h"

#include <charconv>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

namespace aiz::platform {

static bool readProcStat(std::uint64_t& idleOut, std::uint64_t& totalOut) {
  std::ifstream in("/proc/stat");
  if (!in.is_open()) return false;

  std::string line;
  if (!std::getline(in, line)) return false;

  std::istringstream iss(line);
  std::string cpu;
  iss >> cpu;
  if (cpu != "cpu") return false;

  std::uint64_t user = 0, nice = 0, system = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
  iss >> user >> nice >> system >> idle >> iowait >> irq >> softirq >> steal;

  idleOut = idle + iowait;
  totalOut = user + nice + system + idle + iowait + irq + softirq + steal;
  return totalOut != 0;
}

std::vector<CpuCoreUsage> ProcStatCoreSampler::sample(std::istream& stat) {
  std::map<unsigned int, CpuTimes> current;
  std::string line;
  while (std::getline(stat, line) && line.starts_with("cpu")) {
    std::istringstream iss(line);
    std::string cpu;
    iss >> cpu;
    if (cpu.size() <= 3) continue;

    unsigned int id = 0;
    const auto* end = cpu.data() + cpu.size();
    const auto [ptr, error] = std::from_chars(cpu.data() + 3, end, id);
    if (ptr != end || error != std::errc{}) continue;

    std::uint64_t user = 0, nice = 0, system = 0, idleV = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
    if (iss >> user >> nice >> system >> idleV >> iowait >> irq >> softirq >> steal) {
      const auto idle = idleV + iowait;
      current.emplace(id, CpuTimes{idle, user + nice + system + idle + irq + softirq + steal});
    }
  }

  std::vector<CpuCoreUsage> usage;
  usage.reserve(current.size());
  for (const auto& [id, times] : current) {
    std::optional<double> busy;
    const auto prev = previous_.find(id);
    if (prev != previous_.end() && times.total > prev->second.total && times.idle >= prev->second.idle) {
      const auto totalDelta = times.total - prev->second.total;
      const auto idleDelta = times.idle - prev->second.idle;
      if (idleDelta <= totalDelta) busy = 100.0 * static_cast<double>(totalDelta - idleDelta) / totalDelta;
    }
    usage.push_back({0, id, busy});
  }
  previous_ = std::move(current);
  return usage;
}

std::optional<CpuTimes> readCpuTimes() {
  std::uint64_t idle = 0;
  std::uint64_t total = 0;
  if (!readProcStat(idle, total)) return std::nullopt;
  return CpuTimes{idle, total};
}

}  // namespace aiz::platform

namespace aiz {

struct CpuCoreUsageCollector::Impl {
  platform::ProcStatCoreSampler sampler;
};

CpuCoreUsageCollector::CpuCoreUsageCollector() : impl_(std::make_unique<Impl>()) {}
CpuCoreUsageCollector::~CpuCoreUsageCollector() = default;

std::vector<CpuCoreUsage> CpuCoreUsageCollector::sample() {
  std::ifstream stat("/proc/stat");
  return impl_->sampler.sample(stat);
}

}  // namespace aiz
