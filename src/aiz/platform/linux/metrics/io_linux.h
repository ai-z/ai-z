#pragma once

#include <aiz/platform/metrics/disk.h>
#include <aiz/platform/metrics/network.h>

#include <filesystem>
#include <iosfwd>

namespace aiz::platform {

std::optional<DiskCounters> parseDiskStats(std::istream& in, const std::filesystem::path& blockRoot,
                                          const std::string& prefix = {});
std::optional<NetworkCounters> parseNetworkStats(std::istream& in, const std::string& prefix = {});

}  // namespace aiz::platform
