#include <aiz/metrics/npu_info.h>
#include <aiz/dyn/onnxruntime.h>

#include <memory>
#include <sstream>
#include <string_view>

#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
#include <onnxruntime_c_api.h>
#endif

namespace aiz {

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
  result.status = NpuStatus::NoDevice;

  for (const auto probe : {detail::probeIntelNpu, detail::probeAmdNpu}) {
    auto vendor = probe();
    if (vendor.status == NpuStatus::Available) {
      for (auto& device : vendor.devices) result.devices.push_back(std::move(device));
      result.status = NpuStatus::Available;
    } else if (vendor.status == NpuStatus::NoDriver && result.status != NpuStatus::Available) {
      result.status = NpuStatus::NoDriver;
    }
  }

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
#if !defined(__linux__) && !defined(_WIN32)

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
