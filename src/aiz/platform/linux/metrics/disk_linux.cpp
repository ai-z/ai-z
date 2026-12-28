#include "io_linux.h"
#include "proc_counters.h"

#include <cctype>
#include <fstream>
#include <limits>
#include <sstream>

namespace aiz::platform {
namespace fs = std::filesystem;

std::optional<DiskCounters> parseDiskStats(std::istream& in, const fs::path& blockRoot, const std::string& prefix) {
  DiskCounters result;
  std::error_code ec;
  const bool sysfs = fs::is_directory(blockRoot, ec);
  for (std::string line; std::getline(in, line);) {
    std::istringstream fields(line);
    std::string device;
    std::array<unsigned, 2> id;
    if (!readProcCounters(fields, id) || !(fields >> device)) continue;
    if (!device.starts_with(prefix) || device.find('/') != std::string::npos) continue;
    std::array<std::uint64_t, 7> counters;
    if (!readProcCounters(fields, counters)) continue;
    const auto read = counters[2], written = counters[6];
    constexpr auto maxSectors = std::numeric_limits<std::uint64_t>::max() / 512;
    if (read > maxSectors || written > maxSectors) continue;

    // /sys/block lists whole devices, including names ending in a digit.
    // An exact filter can also select an individual partition.
    if (device != prefix) {
      if (prefix.empty() && (device.starts_with("loop") || device.starts_with("ram") ||
                             device.starts_with("zram"))) continue;
      if (sysfs) {
        if (!fs::is_directory(blockRoot / device, ec)) continue;
        // Device mapper and RAID include traffic already counted on their members.
        if (prefix.empty() && !fs::is_empty(blockRoot / device / "slaves", ec) && !ec) continue;
      } else {
        // Restricted containers may expose diskstats without sysfs.
        const bool numbered = device.starts_with("nvme") || device.starts_with("mmcblk");
        if (numbered ? device.find('p') != std::string::npos : std::isdigit(static_cast<unsigned char>(device.back())))
          continue;
      }
    }
    result.add(std::to_string(id[0]) + ":" + std::to_string(id[1]) + ":" + device, {read * 512, written * 512});
  }
  if (in.bad() || result.devices.empty()) return {};
  return result;
}

std::optional<DiskCounters> readDiskCounters(const std::string& prefix) {
  std::ifstream in("/proc/diskstats");
  return parseDiskStats(in, "/sys/block", prefix);
}

}  // namespace aiz::platform
