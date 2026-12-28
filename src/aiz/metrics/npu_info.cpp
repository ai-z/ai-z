#include "npu_devices.h"
#include <aiz/dyn/onnxruntime.h>

#include <iomanip>
#include <memory>
#include <sstream>
#include <string_view>
#include <utility>

#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
#include <onnxruntime_c_api.h>
#endif

namespace aiz {

NpuVendor detail::npuVendorForId(std::uint32_t vendorId) {
  if (vendorId == 0x8086) return NpuVendor::Intel;
  if (vendorId == 0x1002 || vendorId == 0x1022) return NpuVendor::AMD;
  return NpuVendor::Unknown;
}

const detail::NpuModel* detail::findNpuModel(NpuVendor vendor, std::uint32_t device) {
  static constexpr NpuModel models[] = {
      {NpuVendor::Intel, 0x7D1D, "Intel AI Boost (Meteor Lake NPU)", 10},
      {NpuVendor::Intel, 0xAD1D, "Intel AI Boost (Arrow Lake NPU)", 13},
      {NpuVendor::Intel, 0xB01D, "Intel AI Boost (Lunar Lake NPU)", 48},
      {NpuVendor::Intel, 0x643E, "Intel AI Boost (Panther Lake NPU)", 60},
      {NpuVendor::AMD, 0x1502, "AMD Ryzen AI (Phoenix/Hawk Point NPU)", 10},
      {NpuVendor::AMD, 0x17F0, "AMD Ryzen AI (Strix Point NPU)", 50},
      {NpuVendor::AMD, 0x17F1, "AMD Ryzen AI (Strix Point NPU)", 50},
      {NpuVendor::AMD, 0x17E0, "AMD Ryzen AI (Strix Halo NPU)", 50},
      {NpuVendor::AMD, 0x17F8, "AMD Ryzen AI (Kraken Point NPU)", 55},
  };
  for (const auto& model : models) {
    if (model.vendor == vendor && model.device == device) return &model;
  }
  return nullptr;
}

void detail::describeNpu(NpuDeviceInfo& info) {
  if (const auto* model = findNpuModel(info.vendor, info.deviceId)) {
    if (info.name.empty()) info.name = model->name;
    info.peakTops = model->tops;
  }
  if (info.name.empty())
    info.name = info.vendor == NpuVendor::Intel ? "Intel Neural Processing Unit" : "AMD Ryzen AI NPU";

  // Keep the existing labels and precision in each platform's hardware report.
  std::ostringstream number, tops;
#if defined(AI_Z_PLATFORM_WINDOWS)
  number << std::uppercase;
  tops << std::fixed << std::setprecision(1);
  const char* driver = " Driver Version: ";
#else
  const char* driver = " Driver: ";
#endif
  number << " Device ID: 0x" << std::hex << info.deviceId;
  info.detailLines.push_back(number.str());
  if (info.peakTops) {
    tops << " Peak Performance: " << *info.peakTops << " TOPS (INT8)";
    info.detailLines.push_back(tops.str());
  }
  if (!info.driverVersion.empty()) info.detailLines.push_back(driver + info.driverVersion);
  if (info.vendor == NpuVendor::AMD) info.detailLines.push_back(" Architecture: AMD XDNA");
}

std::string npuVendorToString(NpuVendor vendor) {
  switch (vendor) {
    case NpuVendor::Intel: return "Intel";
    case NpuVendor::AMD: return "AMD";
    default: return "Unknown";
  }
}

std::string npuStatusToString(NpuStatus status) {
  switch (status) {
    case NpuStatus::Available: return "Available";
    case NpuStatus::NoDevice: return "No device";
    case NpuStatus::NoDriver: return "No driver";
    case NpuStatus::Unsupported: return "Unsupported";
    default: return "Unknown";
  }
}

NpuAvailability probeNpuDevices() {
  NpuAvailability result;
  auto [intel, amd] = detail::probePlatformNpus();
  result.devices = std::move(intel.devices);
  for (auto& device : amd.devices) result.devices.push_back(std::move(device));
  if (!result.devices.empty()) result.status = NpuStatus::Available;
  else if (intel.status == NpuStatus::NoDriver || amd.status == NpuStatus::NoDriver)
    result.status = NpuStatus::NoDriver;

  // Set overall diagnostics
  if (result.devices.empty()) {
    if (result.status == NpuStatus::NoDriver) {
      result.diagnostics = "NPU hardware detected but driver not loaded.";
    } else {
      result.diagnostics = "No NPU devices detected.";
    }
  } else {
    std::ostringstream summary;
    summary << result.devices.size() << " NPU(s) available: ";
    for (size_t i = 0; i < result.devices.size(); ++i) {
      if (i > 0) summary << ", ";
      summary << result.devices[i].name;
    }
    result.diagnostics = summary.str();
  }

  return result;
}

OrtNpuProvider probeOrtNpuProviders() {
  OrtNpuProvider result;
#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
  const auto* ort = dyn::onnxruntime::api();
  if (!ort) return result;
  int count = 0;
  char** names = nullptr;
  if (auto* status = ort->GetAvailableProviders(&names, &count)) {
    ort->ReleaseStatus(status);
    return result;
  }
  const auto release = [ort, count](char** list) {
    if (auto* status = ort->ReleaseAvailableProviders(list, count)) ort->ReleaseStatus(status);
  };
  std::unique_ptr<char*, decltype(release)> providers(names, release);
  for (int i = 0; i < count; ++i) {
    const std::string_view name(names[i]);
    if (name == "OpenVINOExecutionProvider") result.intelProviderName = name;
    if (name == "VitisAIExecutionProvider") result.amdProviderName = name;
  }
  // Availability requires a verified session on the requested device.
#endif
  return result;
}

// Stub implementations for platforms where the specific probe isn't available
#if !defined(AI_Z_PLATFORM_LINUX) && !defined(AI_Z_PLATFORM_WINDOWS)

namespace detail {

NpuAvailability probeIntelNpu() {
  NpuAvailability result;
  result.status = NpuStatus::Unsupported;
  result.diagnostics = "Intel NPU detection not supported on this platform.";
  return result;
}

NpuAvailability probeAmdNpu() {
  NpuAvailability result;
  result.status = NpuStatus::Unsupported;
  result.diagnostics = "AMD NPU detection not supported on this platform.";
  return result;
}

}  // namespace detail

#endif

}  // namespace aiz
