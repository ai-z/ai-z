#pragma once

#include "npu_devices.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <initializer_list>
#include <string_view>

namespace aiz::detail {

inline std::string upperAscii(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::toupper(c); });
  return text;
}

inline unsigned pciId(std::string_view hardwareId, std::string_view key) {
  const auto pos = hardwareId.find(key);
  if (pos == hardwareId.npos || pos + key.size() + 4 > hardwareId.size()) return 0;
  const auto* start = hardwareId.data() + pos + key.size();
  unsigned value{};
  const auto [end, ec] = std::from_chars(start, start + 4, value, 16);
  return ec == std::errc{} && end == start + 4 ? value : 0;
}

inline bool identifyWindowsNpu(NpuDeviceInfo& info, bool acceleratorClass) {
  info.vendor = npuVendorForId(info.vendorId);
  if (info.vendor == NpuVendor::Unknown) return false;
  if (acceleratorClass || findNpuModel(info.vendor, info.deviceId)) return true;
  const auto name = upperAscii(info.name);
  const auto matches = [&](std::initializer_list<const char*> hints) {
    return std::any_of(hints.begin(), hints.end(), [&](const auto* hint) {
      return name.find(hint) != std::string::npos;
    });
  };
  if (info.vendor == NpuVendor::Intel) return matches({"NPU", "NEURAL", "AI BOOST", "VPU"});
  return matches({"NPU", "XDNA", "RYZEN AI", "NEURAL", "AI ACCELERATOR"});
}

}  // namespace aiz::detail
