#pragma once

#include <aiz/metrics/npu_info.h>
#include <algorithm>
#include <charconv>
#include <cctype>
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

// Preserve the hardware ID tables and description fallbacks for each vendor.
// A driver-provided name takes precedence over a model hint.
inline bool identifyWindowsNpu(NpuDeviceInfo& info, bool acceleratorClass) {
  struct Model {
    unsigned device;
    const char* name;
    double tops;
  };
  static constexpr Model intel[] = {
      {0x7D1D, "Intel AI Boost (Meteor Lake NPU)", 10},
      {0xAD1D, "Intel AI Boost (Arrow Lake NPU)", 13},
      {0xB01D, "Intel AI Boost (Lunar Lake NPU)", 48},
      {0x643E, "Intel AI Boost (Panther Lake NPU)", 60},
  };
  static constexpr Model amd[] = {
      {0x1502, "AMD Ryzen AI (Phoenix/Hawk Point NPU)", 10},
      {0x17F0, "AMD Ryzen AI (Strix Point NPU)", 50},
      {0x17F1, "AMD Ryzen AI (Strix Point NPU)", 50},
      {0x17E0, "AMD Ryzen AI (Strix Halo NPU)", 50},
      {0x17F8, "AMD Ryzen AI (Kraken Point NPU)", 55},
  };
  const auto match = [&](const auto& models, std::initializer_list<const char*> hints, const char* fallback) {
    for (const auto& model : models) {
      if (model.device != info.deviceId) continue;
      if (info.name.empty()) info.name = model.name;
      info.peakTops = model.tops;
      return true;
    }
    const auto name = upperAscii(info.name);
    if (!acceleratorClass && std::none_of(hints.begin(), hints.end(), [&](const auto* hint) {
          return name.find(hint) != std::string::npos;
        })) return false;
    if (info.name.empty()) info.name = fallback;
    return true;
  };
  if (info.vendorId == 0x8086) {
    info.vendor = NpuVendor::Intel;
    return match(intel, {"NPU", "NEURAL", "AI BOOST", "VPU"}, "Intel Neural Processing Unit");
  }
  if (info.vendorId == 0x1002 || info.vendorId == 0x1022) {
    info.vendor = NpuVendor::AMD;
    return match(amd, {"NPU", "XDNA", "RYZEN AI", "NEURAL", "AI ACCELERATOR"}, "AMD Ryzen AI NPU");
  }
  return false;
}

}  // namespace aiz::detail
