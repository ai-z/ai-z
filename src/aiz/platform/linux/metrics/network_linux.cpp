#include "io_linux.h"
#include "proc_counters.h"

#include <fstream>
#include <sstream>

namespace aiz::platform {

std::optional<NetworkCounters> parseNetworkStats(std::istream& in, const std::string& prefix) {
  NetworkCounters result;
  for (std::string line; std::getline(in, line);) {
    const auto begin = line.find_first_not_of(" \t");
    const auto colon = line.rfind(':');
    if (colon == std::string::npos || begin >= colon) continue;
    const auto name = line.substr(begin, colon - begin);
    if (prefix.empty() ? name == "lo" : !name.starts_with(prefix)) continue;
    std::istringstream fields(line.substr(colon + 1));
    std::array<std::uint64_t, 9> counters;
    if (readProcCounters(fields, counters)) result.add(name, {counters[0], counters[8]});
  }
  if (in.bad() || result.devices.empty()) return {};
  return result;
}

std::optional<NetworkCounters> readNetworkCounters(const std::string& prefix) {
  std::ifstream in("/proc/net/dev");
  return parseNetworkStats(in, prefix);
}

}  // namespace aiz::platform
