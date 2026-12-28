#pragma once

#include <aiz/platform/metrics/io.h>

#include <cstdint>
#include <optional>
#include <string>

namespace aiz::platform {

struct NetworkCounters {
  std::uint64_t rxBytes = 0;
  std::uint64_t txBytes = 0;
  DeviceBytes devices;

  void add(const std::string& id, IoBytes bytes) {
    devices.emplace(id, bytes);
    rxBytes += bytes.input;
    txBytes += bytes.output;
  }
};

std::optional<NetworkCounters> readNetworkCounters(const std::string& interfaceFilter = "");

}  // namespace aiz::platform
