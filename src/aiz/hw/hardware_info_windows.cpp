#include <aiz/hw/hardware_info.h>
#include "cpu_identity.h"
#include "hardware_summary.h"
#include "amd_specs.h"
#include "nvidia_specs.h"
#include "../bench/gpu_identity.h"
#include "../metrics/gpu_inventory.h"
#include "../metrics/intel_gpu.h"

#include <aiz/dyn/cuda.h>
#include <aiz/metrics/amd_adlx.h>
#include <aiz/metrics/intel_igcl.h>
#include <aiz/metrics/windows_d3dkmt.h>
#include <aiz/metrics/nvidia_nvml.h>
#include <aiz/platform/metrics/memory.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_4.h>
#include <intrin.h>

#include <cmath>
#include <map>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace aiz {

static constexpr const char* kUnknown = "--";

static std::string wideToUtf8(const wchar_t* s) {
  if (!s) return {};
  int len = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
  if (len <= 1) return {};
  std::string out(len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), len, nullptr, nullptr);
  out.pop_back();
  return out;
}

static std::string readRegString(const wchar_t* keyPath, const wchar_t* valueName) {
  HKEY hKey;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, keyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
    return {};
  }

  wchar_t buf[256]{};
  DWORD size = sizeof(buf);
  if (RegQueryValueExW(hKey, valueName, nullptr, nullptr, reinterpret_cast<LPBYTE>(buf), &size) != ERROR_SUCCESS) {
    RegCloseKey(hKey);
    return {};
  }
  RegCloseKey(hKey);
  return wideToUtf8(buf);
}

static std::string probeOsPrettyNameWindows() {
  auto name = readRegString(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName");
  const auto display = readRegString(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion");
  // CurrentVersion can retain the Windows 10 marketing name after an upgrade.
  if (name.starts_with("Windows 10")) {
    const auto build = readRegString(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
    unsigned number{};
    if (std::from_chars(build.data(), build.data() + build.size(), number).ec == std::errc{} && number >= 22000)
      name.replace(0, 10, "Windows 11");
  }
  if (!name.empty() && !display.empty()) return name + " " + display;
  if (!name.empty()) return name;
  return "Windows";
}

static std::string probeKernelVersionWindows() {
  const auto build = readRegString(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
  if (!build.empty()) return "Build " + build;
  return kUnknown;
}

static std::string probeCpuNameWindows() {
  int cpuInfo[4]{};
  char brand[49]{};

  __cpuid(cpuInfo, 0x80000000);
  if (static_cast<unsigned int>(cpuInfo[0]) >= 0x80000004) {
    __cpuid(reinterpret_cast<int*>(brand), 0x80000002);
    __cpuid(reinterpret_cast<int*>(brand + 16), 0x80000003);
    __cpuid(reinterpret_cast<int*>(brand + 32), 0x80000004);
    return std::string(brand);
  }
  return kUnknown;
}

static std::string probeCpuLogicalCoresWindows() {
  SYSTEM_INFO sysInfo;
  GetSystemInfo(&sysInfo);
  return std::to_string(sysInfo.dwNumberOfProcessors);
}

static std::string probeCpuPhysicalCoresWindows() {
  DWORD length = 0;
  GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
  if (length == 0) return kUnknown;

  std::vector<char> buffer(length);
  auto* info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data());
  if (!GetLogicalProcessorInformationEx(RelationProcessorCore, info, &length)) return kUnknown;

  DWORD count = 0;
  char* ptr = buffer.data();
  while (ptr < buffer.data() + length) {
    auto* current = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(ptr);
    if (current->Relationship == RelationProcessorCore) ++count;
    ptr += current->Size;
  }
  return count ? std::to_string(count) : kUnknown;
}

static std::string probeRamSummary() {
  const auto mem = platform::readMemoryInfo();
  if (!mem) return kUnknown;
  const double totalGiB = static_cast<double>(mem->totalBytes) / (1024.0 * 1024.0 * 1024.0);
  std::ostringstream oss;
  oss.setf(std::ios::fixed);
  oss.precision(1);
  oss << totalGiB << " GiB";
  return oss.str();
}

static std::string formatGiB(std::uint64_t bytes) {
  if (!bytes) return std::string(kUnknown);
  const double totalGiB = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
  std::ostringstream oss;
  oss.setf(std::ios::fixed);
  oss.precision(1);
  oss << totalGiB << " GiB";
  return oss.str();
}

struct DxgiGpuInfo {
  std::string name;
  std::uint64_t dedicatedBytes = 0;
  std::uint64_t sharedBytes = 0;
  std::uint32_t vendorId = 0;
  std::uint32_t deviceId = 0;
  std::uint32_t subsysId = 0;
  std::uint32_t revision = 0;
  std::optional<AmdAdapterLuid> adapterLuid;
  unsigned int duplicateCount = 1;
};

static std::vector<DxgiGpuInfo> probeDxgiGpus() {
  IDXGIFactory1* factory = nullptr;
  if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
    return {};
  }

  std::vector<DxgiGpuInfo> gpus;
  std::unordered_map<std::string, std::size_t> byKey;
  for (UINT i = 0; ; ++i) {
    IDXGIAdapter1* adapter = nullptr;
    if (FAILED(factory->EnumAdapters1(i, &adapter)) || !adapter) break;

    DXGI_ADAPTER_DESC1 desc{};
    if (SUCCEEDED(adapter->GetDesc1(&desc))) {
      // Skip known software / placeholder adapters.
      const std::string name = wideToUtf8(desc.Description);
      const bool isSoftware = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
      const bool isBasicRenderDriver = (desc.VendorId == 0x1414) || (name == "Microsoft Basic Render Driver");

      if (!isSoftware && !isBasicRenderDriver) {
        DxgiGpuInfo info;
        info.name = name;
        info.dedicatedBytes = desc.DedicatedVideoMemory;
        info.sharedBytes = desc.SharedSystemMemory;
        info.vendorId = desc.VendorId;
        info.deviceId = desc.DeviceId;
        info.subsysId = desc.SubSysId;
        info.revision = desc.Revision;
        // Prefer the adapter LUID for matching.
        info.adapterLuid = AmdAdapterLuid{static_cast<std::uint32_t>(desc.AdapterLuid.LowPart),
                  static_cast<std::int32_t>(desc.AdapterLuid.HighPart)};

        // Identical boards have different LUIDs, even when every model
        // and memory field agrees.
        const auto k = std::to_string(bench::readLuid(&desc.AdapterLuid));

        if (const auto it = byKey.find(k); it != byKey.end()) {
          gpus[it->second].duplicateCount++;
        } else {
          byKey.emplace(k, gpus.size());
          gpus.push_back(std::move(info));
        }
      }
    }

    adapter->Release();
  }

  factory->Release();
  return gpus;
}

std::vector<metrics::WindowsAdapter> windowsNvmlAdapters(unsigned count) {
  std::vector<metrics::WindowsAdapter> result(count);
  if (!count) return result;
  using Slot = std::array<unsigned, 3>;
  std::map<Slot, std::vector<unsigned>> nvml;
  std::map<Slot, std::vector<metrics::WindowsAdapter>> windows;
  for (unsigned i = 0; i < count; ++i) {
    const auto pci = bench::parsePciAddress(readNvmlPciBusIdForGpu(i).value_or(""));
    if (pci) nvml[{(*pci)[1], (*pci)[2], (*pci)[3]}].push_back(i);
  }
  for (const auto& adapter : probeDxgiGpus()) {
    if (!adapter.adapterLuid || adapter.vendorId != 0x10de) continue;
    LUID luid{adapter.adapterLuid->lowPart, adapter.adapterLuid->highPart};
    if (const auto slot = queryWindowsAdapterAddress(luid))
      windows[*slot].push_back({bench::readLuid(&luid), adapter.dedicatedBytes});
  }
  for (const auto& [slot, indices] : nvml) {
    const auto matched = windows.find(slot);
    if (indices.size() == 1 && matched != windows.end() && matched->second.size() == 1)
      result[indices.front()] = matched->second.front();
  }
  return result;
}

GpuInventory detectGpus() {
  std::vector<LinuxGpuDevice> adapters;
  for (const auto& info : probeDxgiGpus()) {
    LinuxGpuDevice device;
    device.vendor = bench::gpuVendor(info.vendorId);
    device.name = info.name;
    device.dedicatedBytes = info.dedicatedBytes;
    if (info.adapterLuid) {
      const auto luid = *info.adapterLuid;
      device.luid = (static_cast<std::uint64_t>(luid.highPart) << 32) | luid.lowPart;
      if (device.vendor == GpuVendor::Intel) device.pciSlotName = intelPciForLuid(*device.luid);
    }
    adapters.push_back(std::move(device));
  }
  return {nvmlGpuCount().value_or(0), std::move(adapters)};
}

static std::string vendorNameFromId(std::uint32_t vendorId) {
  switch (vendorId) {
    case 0x10DE:
      return "nvidia";
    case 0x1002:
    case 0x1022:
      return "amd";
    case 0x8086:
      return "intel";
    default:
      return {};
  }
}

static std::string probeCudaVersion() {
  std::string err;
  const auto* cu = dyn::cuda::api(&err);
  if (!cu) return kUnknown;
  if (!cu->cuInit || !cu->cuDriverGetVersion) return kUnknown;
  if (cu->cuInit(0) != dyn::cuda::CUDA_SUCCESS) return kUnknown;

  int v = 0;
  if (cu->cuDriverGetVersion(&v) != dyn::cuda::CUDA_SUCCESS || v <= 0) return kUnknown;
  const int major = v / 1000;
  const int minor = (v % 1000) / 10;
  return std::to_string(major) + "." + std::to_string(minor);
}

static std::string probeNvmlVersion() {
  if (auto v = readNvmlLibraryVersion()) return *v;
  return kUnknown;
}

static std::string probeGpuName() {
  if (auto n = readNvmlGpuNameForGpu(0)) return *n;
  return kUnknown;
}

static std::string probeGpuDriver() {
  if (auto v = readNvmlDriverVersion()) return "nvidia " + *v;
  return kUnknown;
}

static void appendDxgiGpus(std::vector<std::string>& lines, const std::vector<DxgiGpuInfo>& gpus, unsigned index) {
  const bool hasNvml = index > 0;
  const std::string indent = " ";
  for (const auto& gpu : gpus) {
    if (hasNvml && bench::gpuVendor(gpu.vendorId) == GpuVendor::Nvidia) continue;
    const std::string name = gpu.name.empty() ? std::string(kUnknown) : gpu.name;
    {
      std::string header = "GPU" + std::to_string(index++) + ": " + name;
      if (gpu.duplicateCount > 1) header += " (x" + std::to_string(gpu.duplicateCount) + ")";
      lines.push_back(std::move(header));
    }

    const std::uint64_t mem = gpu.dedicatedBytes ? gpu.dedicatedBytes : gpu.sharedBytes;
    if (mem) {
      std::ostringstream l;
      l << indent << "Memory: " << formatGiB(mem);
      if (gpu.dedicatedBytes) l << " (Dedicated)";
      else if (gpu.sharedBytes) l << " (Shared)";
      lines.push_back(l.str());
    }

    if (bench::gpuVendor(gpu.vendorId) == GpuVendor::Intel && gpu.adapterLuid) {
      const auto luid = *gpu.adapterLuid;
      auto pci = intelPciForLuid((static_cast<std::uint64_t>(luid.highPart) << 32) | luid.lowPart);
      if (!pci.empty()) {
        lines.push_back(indent + std::string("PCI address: ") + pci);
        appendIntelSpecs(lines, pci);
      }
    }
    if (bench::gpuVendor(gpu.vendorId) == GpuVendor::Amd) {
      auto specs = hw::readAdlxSpecs(gpu.adapterLuid);
      if (gpu.deviceId < UINT16_MAX) specs.deviceId = gpu.deviceId;
      hw::appendAmdSpecs(lines, specs);
      if (!specs.link) {
        const std::string note = amdPcieLinkNoteForDxgi(gpu.adapterLuid);
        if (!note.empty()) {
          lines.push_back(indent + std::string("PCIe: unavailable (") + note + ")");
        } else {
          const auto st = adlxStatus();
          if (st == AdlxStatus::MissingDll) {
            lines.push_back(indent + std::string("PCIe: unavailable (ADLX not found)"));
          } else if (st == AdlxStatus::Unusable) {
            lines.push_back(indent + std::string("PCIe: unavailable (ADLX unusable)"));
          }
        }
      }
    }
  }
}

static std::vector<std::string> driverStatus() {
  std::vector<std::string> lines;
  {
    const auto a = adlxAvailability();
    if (a.available) {
      std::string s = a.backend.empty() ? std::string("available") : a.backend;
      if (!a.dll.empty()) s += " (" + a.dll + ")";
      lines.push_back("ADLX: " + s);
    } else {
      const auto st = adlxStatus();
      if (st == AdlxStatus::MissingDll) lines.push_back("ADLX: unavailable (amdadlx64.dll not found)");
      else lines.push_back("ADLX: unavailable");
    }
  }
  {
    const auto a = igclAvailability();
    if (a.available) {
      std::string s = a.backend.empty() ? std::string("available") : a.backend;
      if (!a.dll.empty()) s += " (" + a.dll + ")";
      lines.push_back("IGCL: " + s);
    } else {
      const auto st = igclStatus();
      if (st == IgclStatus::MissingDll) lines.push_back("IGCL: unavailable (ControlLib.dll not found)");
      else lines.push_back("IGCL: unavailable");
    }
  }
  return lines;
}

hw::CpuIdentity hw::cpuIdentity() {
  return {probeCpuNameWindows(), probeCpuLogicalCoresWindows()};
}

HardwareInfo HardwareInfo::probe() {
  HardwareInfo info;
  info.osPretty = probeOsPrettyNameWindows();
  info.kernelVersion = probeKernelVersionWindows();
  const auto cpu = hw::cpuIdentity();
  info.cpuName = cpu.name;
  info.cpuPhysicalCores = probeCpuPhysicalCoresWindows();
  info.cpuLogicalCores = cpu.logicalCores;
  info.cpuCacheL1 = kUnknown;
  info.cpuCacheL2 = kUnknown;
  info.cpuCacheL3 = kUnknown;
  info.cpuInstructions = kUnknown;
  info.ramSummary = probeRamSummary();
  info.gpuName = probeGpuName();
  info.gpuDriver = probeGpuDriver();
  const unsigned nvmlCount = nvmlGpuCount().value_or(0);
  info.perGpuLines = hw::probeNvidiaGpus(nvmlCount);
  info.vramSummary = hw::nvmlVramSummary();
  info.cudaVersion = probeCudaVersion();
  info.nvmlVersion = probeNvmlVersion();
  info.driverDetails = driverStatus();
  info.rocmVersion = kUnknown;
  info.openclVersion = kUnknown;
  info.vulkanVersion = kUnknown;

  // Keep Hardware in the same NVML-then-DXGI order as the live sampler.
  const auto dxgiGpus = probeDxgiGpus();
  appendDxgiGpus(info.perGpuLines, dxgiGpus, nvmlCount);
  if (!nvmlCount && !dxgiGpus.empty()) {
    const auto& first = dxgiGpus.front();
    if (!first.name.empty()) info.gpuName = first.name;
    const std::uint64_t mem = first.dedicatedBytes ? first.dedicatedBytes : first.sharedBytes;
    if (mem) info.vramSummary = formatGiB(mem);
    const std::string vendor = vendorNameFromId(first.vendorId);
    info.gpuDriver = vendor.empty() ? std::string("windows") : vendor + " (windows)";
  }

  hw::populateNpus(info);
  return info;
}

}  // namespace aiz
