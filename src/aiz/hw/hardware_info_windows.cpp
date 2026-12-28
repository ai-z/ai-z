#include <aiz/hw/hardware_info.h>
#include "cpu_identity.h"
#include "hardware_summary.h"
#include "amd_specs.h"
#include "nvidia_specs.h"
#include "../bench/gpu_identity.h"
#include "../metrics/gpu_inventory.h"
#include "../metrics/intel_gpu.h"

#include <aiz/metrics/amd_adlx.h>
#include <aiz/metrics/intel_igcl.h>
#include <aiz/metrics/windows_d3dkmt.h>
#include <aiz/metrics/nvidia_nvml.h>
#include <aiz/platform/metrics/memory.h>

#define WIN32_LEAN_AND_MEAN
#include "../platform/windows/utf8.h"
#include <dxgi1_4.h>
#include <intrin.h>

#include <array>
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

static std::string readRegString(const wchar_t* keyPath, const wchar_t* valueName) {
  HKEY hKey;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, keyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
    return {};
  }

  wchar_t buf[256]{};
  DWORD size = sizeof(buf) - sizeof(wchar_t);
  if (RegQueryValueExW(hKey, valueName, nullptr, nullptr, reinterpret_cast<LPBYTE>(buf), &size) != ERROR_SUCCESS) {
    RegCloseKey(hKey);
    return {};
  }
  RegCloseKey(hKey);
  return platform::wideToUtf8(buf);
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

static std::string formatCpuCache(std::uint64_t bytes) {
  if (!bytes) return kUnknown;
  std::ostringstream out;
  if (bytes % (1024 * 1024) == 0) out << bytes / (1024 * 1024) << " MiB";
  else if (bytes % 1024 == 0) out << bytes / 1024 << " KiB";
  else out << bytes << " bytes";
  return out.str();
}

static std::array<std::string, 3> probeCpuCachesWindows() {
  DWORD length = 0;
  GetLogicalProcessorInformationEx(RelationCache, nullptr, &length);
  if (length == 0) return {kUnknown, kUnknown, kUnknown};

  std::vector<char> buffer(length);
  auto* info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data());
  if (!GetLogicalProcessorInformationEx(RelationCache, info, &length)) return {kUnknown, kUnknown, kUnknown};

  std::array<std::uint64_t, 3> unified{}, data{}, instruction{};
  char* ptr = buffer.data();
  while (ptr < buffer.data() + length) {
    const auto* current = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(ptr);
    if (current->Relationship == RelationCache && current->Cache.Level >= 1 && current->Cache.Level <= 3) {
      const auto level = current->Cache.Level - 1;
      const auto size = static_cast<std::uint64_t>(current->Cache.CacheSize);
      auto& target = current->Cache.Type == CacheInstruction ? instruction :
                     current->Cache.Type == CacheData ? data : unified;
      if (size > target[level]) target[level] = size;
    }
    ptr += current->Size;
  }

  std::string l1;
  if (unified[0]) l1 = formatCpuCache(unified[0]);
  else if (data[0] && instruction[0]) l1 = formatCpuCache(data[0]) + " (d) + " + formatCpuCache(instruction[0]) + " (i)";
  else if (data[0] || instruction[0]) l1 = formatCpuCache(data[0] ? data[0] : instruction[0]);
  else l1 = kUnknown;
  return {std::move(l1), formatCpuCache(unified[1]), formatCpuCache(unified[2])};
}

static std::string probeCpuInstructionsWindows() {
  int basic[4]{};
  __cpuid(basic, 0);
  const auto maximum = static_cast<unsigned>(basic[0]);
  int leaf1[4]{}, leaf7[4]{};
  if (maximum >= 1) __cpuid(leaf1, 1);
  if (maximum >= 7) __cpuidex(leaf7, 7, 0);
  const auto bit = [](int value, unsigned index) { return (static_cast<unsigned>(value) & (1u << index)) != 0; };

  std::string result;
  const auto add = [&](bool supported, const char* label) {
    if (!supported) return;
    if (!result.empty()) result += ' ';
    result += label;
  };
  add(bit(leaf1[3], 23), "MMX");
  add(bit(leaf1[3], 25), "SSE");
  add(bit(leaf1[3], 26), "SSE2");
  add(bit(leaf1[2], 0), "SSE3");
  add(bit(leaf1[2], 9), "SSSE3");
  add(bit(leaf1[2], 19), "SSE4.1");
  add(bit(leaf1[2], 20), "SSE4.2");
  add(bit(leaf1[2], 23), "POPCNT");
  add(bit(leaf1[2], 25), "AES");
  add(bit(leaf1[2], 1), "PCLMUL");
  add(bit(leaf1[2], 12), "FMA");
  add(bit(leaf1[2], 29), "F16C");
  add(bit(leaf1[2], 28), "AVX");
  add(bit(leaf7[1], 5), "AVX2");
  add(bit(leaf7[1], 3), "BMI1");
  add(bit(leaf7[1], 8), "BMI2");
  add(bit(leaf7[1], 16), "AVX-512F");
  add(bit(leaf7[1], 30), "AVX-512BW");
  add(bit(leaf7[1], 17), "AVX-512DQ");
  add(bit(leaf7[1], 31), "AVX-512VL");
  add(bit(leaf7[1], 28), "AVX-512CD");
  add(bit(leaf7[2], 11), "AVX-512VNNI");
  return result.empty() ? std::string(kUnknown) : result;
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
      const std::string name = platform::wideToUtf8(desc.Description);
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

static GpuInventory inventoryFor(const std::vector<DxgiGpuInfo>& gpus) {
  auto nvidia = detectNvmlAdapters();
  std::vector<LinuxGpuDevice> adapters(gpus.size());
  using Slot = std::array<unsigned, 3>;
  std::map<Slot, std::vector<unsigned>> nvmlSlots, dxgiSlots;
  for (unsigned i = 0; i < nvidia.size(); ++i) {
    const auto pci = bench::parsePciAddress(nvidia[i].pciSlotName);
    if (pci) nvmlSlots[{(*pci)[1], (*pci)[2], (*pci)[3]}].push_back(i);
  }
  for (unsigned i = 0; i < gpus.size(); ++i) {
    const auto& info = gpus[i];
    auto& device = adapters[i];
    device.index = i;
    device.vendor = bench::gpuVendor(info.vendorId);
    device.name = info.name;
    device.dedicatedBytes = info.dedicatedBytes;
    if (!info.adapterLuid) continue;
    LUID luid{info.adapterLuid->lowPart, info.adapterLuid->highPart};
    device.luid = bench::readLuid(&luid);
    if (device.vendor == GpuVendor::Intel) device.pciSlotName = intelPciForLuid(*device.luid);
    if (device.vendor == GpuVendor::Nvidia && !nvmlSlots.empty()) {
      if (const auto slot = queryWindowsAdapterAddress(luid)) dxgiSlots[*slot].push_back(i);
    }
  }

  // Windows doesn't supply a PCI domain here. Accept only one-to-one matches.
  for (const auto& [slot, indices] : nvmlSlots) {
    const auto match = dxgiSlots.find(slot);
    if (indices.size() != 1 || match == dxgiSlots.end() || match->second.size() != 1) continue;
    const auto& adapter = adapters[match->second.front()];
    auto& gpu = nvidia[indices.front()];
    gpu.luid = adapter.luid;
    gpu.dedicatedBytes = adapter.dedicatedBytes;
  }
  return {std::move(nvidia), std::move(adapters)};
}

GpuInventory detectGpus() {
  return inventoryFor(probeDxgiGpus());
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

static std::string probeGpuName() {
  if (auto n = readNvmlGpuNameForGpu(0)) return *n;
  return kUnknown;
}

static std::string probeGpuDriver() {
  if (auto v = readNvmlDriverVersion()) return "nvidia " + *v;
  return kUnknown;
}

static void appendDxgiGpus(std::vector<std::string>& lines, const std::vector<DxgiGpuInfo>& gpus,
                           const GpuInventory& inventory) {
  unsigned index = inventory.nvmlCount();
  const std::string indent = " ";
  for (const auto& device : inventory.drm) {
    const auto& gpu = gpus[device.index];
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

    if (device.vendor == GpuVendor::Intel && !device.pciSlotName.empty()) {
      lines.push_back(indent + std::string("PCI address: ") + device.pciSlotName);
      appendIntelSpecs(lines, device.pciSlotName);
    }
    if (device.vendor == GpuVendor::Amd) {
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
  const auto caches = probeCpuCachesWindows();
  info.cpuCacheL1 = caches[0];
  info.cpuCacheL2 = caches[1];
  info.cpuCacheL3 = caches[2];
  info.cpuInstructions = probeCpuInstructionsWindows();
  info.ramSummary = probeRamSummary();
  info.gpuName = probeGpuName();
  info.gpuDriver = probeGpuDriver();
  const auto dxgiGpus = probeDxgiGpus();
  const auto inventory = inventoryFor(dxgiGpus);
  info.perGpuLines = hw::probeNvidiaGpus(inventory.nvmlCount());
  info.vramSummary = hw::nvmlVramSummary();
  hw::populateNvidiaVersions(info);
  info.driverDetails = driverStatus();
  info.rocmVersion = kUnknown;
  info.openclVersion = kUnknown;
  info.vulkanVersion = kUnknown;

  // Keep Hardware in the same NVML-then-DXGI order as the live sampler.
  appendDxgiGpus(info.perGpuLines, dxgiGpus, inventory);
  if (inventory.nvml.empty() && !dxgiGpus.empty()) {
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
