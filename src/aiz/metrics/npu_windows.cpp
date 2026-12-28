#include "npu_windows.h"

#define WIN32_LEAN_AND_MEAN
#include "../platform/windows/utf8.h"
#include <setupapi.h>

#include <cwchar>
#include <iomanip>
#include <memory>
#include <sstream>

namespace aiz::detail {
namespace {

constexpr GUID processingAccelerator =
    {0x50127dc3, 0x0f36, 0x415e, {0xa6, 0xcc, 0x4c, 0xb3, 0xbe, 0x91, 0x0b, 0x65}};
constexpr GUID computeAccelerator =
    {0xf01a9d53, 0x3ff6, 0x48d2, {0x9f, 0x97, 0xc8, 0xa7, 0x00, 0x4b, 0xe1, 0x0c}};

std::wstring property(HDEVINFO devices, SP_DEVINFO_DATA& device, DWORD key) {
  DWORD bytes = 0;
  SetupDiGetDeviceRegistryPropertyW(devices, &device, key, nullptr, nullptr, 0, &bytes);
  if (!bytes) return {};
  std::wstring text(bytes / sizeof(wchar_t) + 1, L'\0');
  if (!SetupDiGetDeviceRegistryPropertyW(devices, &device, key, nullptr,
                                         reinterpret_cast<PBYTE>(text.data()), bytes, nullptr)) return {};
  text.resize(std::wcslen(text.c_str()));  // First item for REG_MULTI_SZ hardware IDs.
  return text;
}

std::string driverVersion(const std::wstring& driver) {
  if (driver.empty()) return {};
  const auto path = L"SYSTEM\\CurrentControlSet\\Control\\Class\\" + driver;
  wchar_t version[256]{};
  DWORD bytes = sizeof(version);
  if (RegGetValueW(HKEY_LOCAL_MACHINE, path.c_str(), L"DriverVersion", RRF_RT_REG_SZ, nullptr, version, &bytes)
      != ERROR_SUCCESS) return {};
  return platform::wideToUtf8(version);
}

void appendDevices(std::vector<NpuDeviceInfo>& results, NpuVendor vendor, const GUID* deviceClass = nullptr) {
  const auto handle = SetupDiGetClassDevsW(deviceClass, deviceClass ? nullptr : L"PCI", nullptr,
                                           DIGCF_PRESENT | (deviceClass ? 0 : DIGCF_ALLCLASSES));
  if (handle == INVALID_HANDLE_VALUE) return;
  const std::unique_ptr<void, decltype(&SetupDiDestroyDeviceInfoList)> owner(handle, SetupDiDestroyDeviceInfoList);

  SP_DEVINFO_DATA device{};
  device.cbSize = sizeof(device);
  for (DWORD i = 0; SetupDiEnumDeviceInfo(handle, i, &device); ++i) {
    const auto id = upperAscii(platform::wideToUtf8(property(handle, device, SPDRP_HARDWAREID)));
    NpuDeviceInfo info;
    info.vendorId = pciId(id, "VEN_");
    if (vendor == NpuVendor::Intel && info.vendorId != 0x8086) continue;
    if (vendor == NpuVendor::AMD && info.vendorId != 0x1002 && info.vendorId != 0x1022) continue;
    info.deviceId = pciId(id, "DEV_");
    info.name = platform::wideToUtf8(property(handle, device, SPDRP_DEVICEDESC));
    if (!identifyWindowsNpu(info, deviceClass != nullptr)) continue;

    wchar_t path[512]{};
    if (SetupDiGetDeviceInstanceIdW(handle, &device, path, 512, nullptr))
      info.devicePath = platform::wideToUtf8(path);
    info.driverVersion = driverVersion(property(handle, device, SPDRP_DRIVER));
    std::ostringstream number;
    number << " Device ID: 0x" << std::hex << std::uppercase << info.deviceId;
    info.detailLines.push_back(number.str());
    if (info.peakTops) {
      std::ostringstream tops;
      tops << " Peak Performance: " << std::fixed << std::setprecision(1) << *info.peakTops << " TOPS (INT8)";
      info.detailLines.push_back(tops.str());
    }
    if (!info.driverVersion.empty()) info.detailLines.push_back(" Driver Version: " + info.driverVersion);
    if (vendor == NpuVendor::AMD) info.detailLines.push_back(" Architecture: AMD XDNA");
    results.push_back(std::move(info));
  }
}

}  // namespace

NpuAvailability probeIntelNpu() {
  NpuAvailability result;
  appendDevices(result.devices, NpuVendor::Intel, &processingAccelerator);
  appendDevices(result.devices, NpuVendor::Intel, &computeAccelerator);
  if (result.devices.empty()) appendDevices(result.devices, NpuVendor::Intel);
  if (!result.devices.empty()) result.status = NpuStatus::Available;
  result.diagnostics = result.devices.empty() ? "No Intel NPU detected." : "Intel NPU available.";
  return result;
}

NpuAvailability probeAmdNpu() {
  NpuAvailability result;
  appendDevices(result.devices, NpuVendor::AMD);
  if (!result.devices.empty()) result.status = NpuStatus::Available;
  result.diagnostics = result.devices.empty() ? "No AMD Ryzen AI NPU detected." : "AMD Ryzen AI NPU available.";
  return result;
}

}  // namespace aiz::detail
