#pragma once

#include <cstdint>
#include <map>
#include <string>

namespace aiz::platform {

struct IoBytes {
  std::uint64_t input, output;
};

// Each counter belongs to one device. Device sets can change between polls.
using DeviceBytes = std::map<std::string, IoBytes>;

}  // namespace aiz::platform
