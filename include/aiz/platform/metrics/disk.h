#pragma once

#include <aiz/platform/metrics/io.h>

#include <cstdint>
#include <optional>
#include <string>

namespace aiz::platform {

struct DiskCounters {
  std::uint64_t readBytes = 0;
  std::uint64_t writeBytes = 0;
  DeviceBytes devices;

  void add(const std::string& id, IoBytes bytes) {
    devices.emplace(id, bytes);
    readBytes += bytes.input;
    writeBytes += bytes.output;
  }
};

std::optional<DiskCounters> readDiskCounters(const std::string& deviceFilter = "");

}  // namespace aiz::platform
