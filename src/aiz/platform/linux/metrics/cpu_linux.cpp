#include "cpu_linux.h"
#include "proc_counters.h"

#include <charconv>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

namespace aiz::platform {

// Aggregate and per-core rows share the first eight fields. The following
// guest counters are already included in user and nice.
static std::optional<CpuTimes> readTicks(std::istream& row) {
  std::array<std::uint64_t, 8> ticks;
  if (!readProcCounters(row, ticks)) return {};
  CpuTimes times;
  for (const auto value : ticks) {
    if (value > std::numeric_limits<std::uint64_t>::max() - times.total) return {};
    times.total += value;
  }
  times.idle = ticks[3] + ticks[4];  // idle and iowait
  return times;
}

std::optional<CpuTimes> parseCpuTimes(std::istream& stat) {
  std::string line, label;
  if (!std::getline(stat, line)) return {};
  std::istringstream row(line);
  if (!(row >> label) || label != "cpu") return {};
  auto times = readTicks(row);
  if (!times || !times->total) return {};
  return times;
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

    if (auto times = readTicks(iss)) current.emplace(id, *times);
  }

  std::vector<CpuCoreUsage> usage;
  usage.reserve(current.size());
  for (const auto& [id, times] : current) {
    std::optional<double> busy;
    const auto prev = previous_.find(id);
    if (prev != previous_.end()) busy = times.busySince(prev->second);
    usage.push_back({0, id, busy});
  }
  previous_ = std::move(current);
  return usage;
}

std::optional<CpuTimes> readCpuTimes() {
  std::ifstream stat("/proc/stat");
  return parseCpuTimes(stat);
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
