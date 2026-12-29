#include "amd_specs.h"

#include <iomanip>
#include <sstream>

namespace aiz::hw {
namespace {

std::string watts(std::uint64_t microWatts) {
  std::ostringstream out;
  out << microWatts / 1e6;
  return out.str();
}

std::string cacheSize(std::uint64_t kib) {
  return kib % 1024 ? std::to_string(kib) + " KiB" : std::to_string(kib / 1024) + " MiB";
}

std::string linkText(const AmdPcieLink& link) {
  auto text = std::to_string(link.width) + "x";
  if (link.generation) text += "@" + std::to_string(link.generation) + ".0";
  return text;
}

}  // namespace

void appendAmdSpecs(std::vector<std::string>& lines, const AmdSpecs& s) {
  const auto add = [&](const std::string& key, const std::string& value) {
    if (!value.empty()) lines.push_back(" " + key + ": " + value);
  };
  add("Driver Version", s.driverVersion);
  add("Architecture", s.architecture);
  add("Device type", s.deviceType);
  if (s.computeUnits) add("Compute units", std::to_string(s.computeUnits));
  add("Memory type", s.memoryType);
  add("Memory vendor", s.memoryVendor);
  if (s.memoryBusBits) add("Memory bus", std::to_string(s.memoryBusBits) + "-bit");
  if (s.maxBandwidthGBps > 0) {
    std::ostringstream speed;
    speed << s.maxBandwidthGBps << " GB/s";
    add("Max Memory Bandwidth", speed.str());
  }
  if (s.l2KiB) add("L2 cache", cacheSize(s.l2KiB));
  if (s.l3KiB) add("L3 cache", cacheSize(s.l3KiB));
  if (s.graphicsMaxMHz) add("Max Graphics Clock", std::to_string(s.graphicsMaxMHz) + " MHz");
  if (s.memoryMaxMHz) add("Max Memory Clock", std::to_string(s.memoryMaxMHz) + " MHz");
  if (s.powerCapUw) add("Power limit", watts(s.powerCapUw) + " W");
  if (s.minPowerUw && s.maxPowerUw > s.minPowerUw)
    add("Power range", watts(s.minPowerUw) + "-" + watts(s.maxPowerUw) + " W");
  else if (s.maxPowerUw && s.maxPowerUw != s.powerCapUw)
    add("Max Power Limit", watts(s.maxPowerUw) + " W");
  if (s.link) add("PCIe", linkText(*s.link));
  if (s.maxLink) add("PCIe max", linkText(*s.maxLink));
  if (s.deviceId) {
    std::ostringstream id;
    id << "0x" << std::hex << std::setw(4) << std::setfill('0') << s.deviceId;
    add("Device ID", id.str());
  }
  add("VBIOS", s.vbios);
  add("AV1", s.av1);
}

}  // namespace aiz::hw
