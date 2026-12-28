#include "telemetry_readings.h"

#include <aiz/metrics/nvidia_nvml.h>
#include <aiz/metrics/amd_adlx.h>
#include <aiz/metrics/intel_igcl.h>
#if defined(AI_Z_PLATFORM_WINDOWS)
#include <aiz/metrics/windows_d3dkmt.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../platform/windows/dxgi_adapter.h"
#include <pdh.h>
#include <pdhmsg.h>
#include <mutex>
#endif

#include <chrono>
#include <thread>
#include <ios>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace aiz::metrics {


#if defined(AI_Z_PLATFORM_WINDOWS)
namespace {

static bool windowsEnvFlagSet(const char* name) {
  if (!name) return false;
  if (const char* v = std::getenv(name)) {
    if (*v == '\0') return false;
    if (v[0] == '0' && v[1] == '\0') return false;
    return true;
  }
  return false;
}

struct PdhQueryState {
  HQUERY query = nullptr;
  HCOUNTER counter = nullptr;
  std::mutex mutex;
  std::chrono::steady_clock::time_point retryAfter{};
  bool primed = false;

  ~PdhQueryState() { if (query) PdhCloseQuery(query); }
  void retry() {
    if (query) PdhCloseQuery(query);
    query = nullptr;
    counter = nullptr;
    primed = false;
    retryAfter = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  }
};

struct PdhArrayResult {
  // The counter items and their instance names both point into this aligned buffer.
  std::vector<std::uint64_t> buffer;
  PDH_FMT_COUNTERVALUE_ITEM_W* items = nullptr;
  DWORD count = 0;
  bool isLarge = false;
};

std::optional<PdhArrayResult> readPdhArray(PdhQueryState& state, const wchar_t* path, DWORD format = PDH_FMT_LARGE) {
  std::lock_guard lock(state.mutex);
  if (!state.query) {
    if (std::chrono::steady_clock::now() < state.retryAfter) return std::nullopt;
    if (PdhOpenQueryW(nullptr, 0, &state.query) != ERROR_SUCCESS ||
        PdhAddEnglishCounterW(state.query, path, 0, &state.counter) != ERROR_SUCCESS) {
      state.retry();
      return std::nullopt;
    }
  }
  if (PdhCollectQueryData(state.query) != ERROR_SUCCESS) {
    state.retry();
    return std::nullopt;
  }
  if (!state.primed) {
    state.primed = true;
    return std::nullopt;
  }

  DWORD bufferSize = 0;
  DWORD itemCount = 0;
  PDH_STATUS status = PdhGetFormattedCounterArrayW(state.counter, format, &bufferSize, &itemCount, nullptr);
  if (format == PDH_FMT_DOUBLE && (status != static_cast<PDH_STATUS>(PDH_MORE_DATA) || !bufferSize || !itemCount)) {
    format = PDH_FMT_LARGE;
    bufferSize = itemCount = 0;
    status = PdhGetFormattedCounterArrayW(state.counter, format, &bufferSize, &itemCount, nullptr);
  }
  if (status != static_cast<PDH_STATUS>(PDH_MORE_DATA) || !bufferSize || !itemCount) return std::nullopt;

  PdhArrayResult result;
  const std::size_t words = (static_cast<std::size_t>(bufferSize) + sizeof(std::uint64_t) - 1) / sizeof(std::uint64_t);
  result.buffer.resize(words);
  result.items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(result.buffer.data());
  result.count = itemCount;

  DWORD alignedBytes = static_cast<DWORD>(result.buffer.size() * sizeof(std::uint64_t));
  DWORD itemCount2 = itemCount;
  status = PdhGetFormattedCounterArrayW(state.counter, format, &alignedBytes, &itemCount2, result.items);
  if (status != ERROR_SUCCESS) return std::nullopt;
  result.count = itemCount2;
  result.isLarge = format == PDH_FMT_LARGE;
  return result;
}

bool containsEngType(std::wstring_view name, std::wstring_view token) {
  return name.find(token) != std::wstring_view::npos;
}

bool parseHex(std::wstring_view s, std::size_t& pos, std::uint32_t& out) {
  std::uint32_t value = 0;
  std::size_t i = pos;
  if (i + 1 < s.size() && s[i] == L'0' && (s[i + 1] == L'x' || s[i + 1] == L'X')) {
    i += 2;
  }
  std::size_t start = i;
  while (i < s.size() && std::iswxdigit(s[i])) {
    wchar_t ch = s[i];
    value *= 16;
    if (ch >= L'0' && ch <= L'9') value += static_cast<std::uint32_t>(ch - L'0');
    else if (ch >= L'a' && ch <= L'f') value += static_cast<std::uint32_t>(10 + (ch - L'a'));
    else if (ch >= L'A' && ch <= L'F') value += static_cast<std::uint32_t>(10 + (ch - L'A'));
    ++i;
  }
  if (i == start) return false;
  pos = i;
  out = value;
  return true;
}

bool parseLuidFromInstance(std::wstring_view inst, LUID& out) {
  const std::wstring_view key = L"luid_";
  const std::size_t start = inst.find(key);
  if (start == std::wstring_view::npos) return false;
  std::size_t pos = start + key.size();
  std::uint32_t high = 0;
  std::uint32_t low = 0;
  if (!parseHex(inst, pos, high)) return false;
  if (pos >= inst.size() || inst[pos] != L'_') return false;
  ++pos;
  if (!parseHex(inst, pos, low)) return false;
  out.HighPart = static_cast<long>(high);
  out.LowPart = static_cast<unsigned long>(low);
  return true;
}

// Parse PID from instance name like "pid_10160_luid_0x00000000_0x0000acd3_phys_0_eng_0_engtype_3d"
bool parsePidFromInstance(std::wstring_view inst, std::uint32_t& pid) {
  const std::wstring_view key = L"pid_";
  if (inst.size() < key.size() || inst.substr(0, key.size()) != key) return false;
  std::size_t pos = key.size();
  std::uint32_t value = 0;
  std::size_t start = pos;
  while (pos < inst.size() && inst[pos] >= L'0' && inst[pos] <= L'9') {
    value = value * 10 + static_cast<std::uint32_t>(inst[pos] - L'0');
    ++pos;
  }
  if (pos == start) return false;
  pid = value;
  return true;
}

// Internal helper: per-process GPU utilization from GPU Engine counters.
struct ProcGpuAccum {
  std::optional<double> busiestEngine;
  bool hasMemory = false;
  double utilPct = 0.0;
  double vramBytes = 0.0;
};

std::unordered_map<std::uint32_t, ProcGpuAccum> readWindowsGpuProcessMapInternal() {
  std::unordered_map<std::uint32_t, ProcGpuAccum> out;
  if (windowsEnvFlagSet("AI_Z_DISABLE_PDH")) return out;

  // Read GPU Engine utilization per process.
  static PdhQueryState gpuEngState;
  auto engArr = readPdhArray(gpuEngState, L"\\GPU Engine(*)\\Utilization Percentage", PDH_FMT_DOUBLE);
  if (engArr) {
    for (DWORD i = 0; i < engArr->count; ++i) {
      const auto* name = engArr->items[i].szName;
      if (!name) continue;
      const std::wstring_view inst(name);
      // Filter to relevant engine types.
      if (!(containsEngType(inst, L"engtype_3D") ||
            containsEngType(inst, L"engtype_Copy") ||
            containsEngType(inst, L"engtype_Compute") ||
            containsEngType(inst, L"engtype_VideoDecode") ||
            containsEngType(inst, L"engtype_VideoEncode") ||
            containsEngType(inst, L"engtype_VideoProcessing"))) {
        continue;
      }
      std::uint32_t pid = 0;
      if (!parsePidFromInstance(inst, pid) || pid == 0) continue;
      double v = engArr->isLarge ? static_cast<double>(engArr->items[i].FmtValue.largeValue) : engArr->items[i].FmtValue.doubleValue;
      if (!std::isfinite(v)) continue;
      if (engArr->items[i].FmtValue.CStatus > PDH_CSTATUS_NEW_DATA || v < 0) continue;
      out[pid].utilPct += v;
      out[pid].busiestEngine = std::clamp(std::max(out[pid].busiestEngine.value_or(0), v), 0.0, 100.0);
    }
  }

  // Read GPU Process Memory (VRAM) usage per process.
  static PdhQueryState procDedState;
  static PdhQueryState procSharedState;
  auto pdu = readPdhArray(procDedState, L"\\GPU Process Memory(*)\\Dedicated Usage");
  auto psu = readPdhArray(procSharedState, L"\\GPU Process Memory(*)\\Shared Usage");
  if (pdu) {
    for (DWORD i = 0; i < pdu->count; ++i) {
      const auto* name = pdu->items[i].szName;
      if (!name) continue;
      const std::wstring_view inst(name);
      std::uint32_t pid = 0;
      if (!parsePidFromInstance(inst, pid) || pid == 0) continue;
      if (pdu->items[i].FmtValue.CStatus > PDH_CSTATUS_NEW_DATA) continue;
      out[pid].hasMemory = true;
      const double bytes = static_cast<double>(pdu->items[i].FmtValue.largeValue);
      if (bytes > 0.0) out[pid].vramBytes += bytes;
    }
  }
  if (psu) {
    for (DWORD i = 0; i < psu->count; ++i) {
      const auto* name = psu->items[i].szName;
      if (!name) continue;
      const std::wstring_view inst(name);
      std::uint32_t pid = 0;
      if (!parsePidFromInstance(inst, pid) || pid == 0) continue;
      if (psu->items[i].FmtValue.CStatus > PDH_CSTATUS_NEW_DATA) continue;
      out[pid].hasMemory = true;
      const double bytes = static_cast<double>(psu->items[i].FmtValue.largeValue);
      if (bytes > 0.0) out[pid].vramBytes += bytes;
    }
  }

  return out;
}


}  // namespace
#endif

#if defined(AI_Z_PLATFORM_WINDOWS)
WindowsAdapterMap readWindowsAdapterCounters() {
  WindowsAdapterMap result;
  if (windowsEnvFlagSet("AI_Z_DISABLE_PDH")) return result;
  static PdhQueryState dedicated, shared;
  auto collect = [&](PdhQueryState& query, const wchar_t* counter, auto field) {
    const auto values = readPdhArray(query, counter);
    if (!values) return;
    for (DWORD i = 0; i < values->count; ++i) {
      const auto& item = values->items[i];
      LUID luid{};
      if (!item.szName || item.FmtValue.CStatus > PDH_CSTATUS_NEW_DATA ||
          !parseLuidFromInstance(item.szName, luid) || item.FmtValue.largeValue < 0) continue;
      const uint64_t key = (static_cast<uint64_t>(luid.HighPart) << 32) | luid.LowPart;
      auto& value = result[key].*field;
      value = value.value_or(0) + static_cast<double>(item.FmtValue.largeValue) / (1ULL << 30);
    }
  };
  collect(dedicated, LR"(\GPU Adapter Memory(*)\Dedicated Usage)", &WindowsAdapterCounters::dedicatedGiB);
  collect(shared, LR"(\GPU Adapter Memory(*)\Shared Usage)", &WindowsAdapterCounters::sharedGiB);
  // GPU Engine instances include the PID and the physical engine identity.
  // Sum processes sharing one engine, then take the busiest engine per adapter.
  static PdhQueryState engines;
  if (const auto readings = readPdhArray(engines, LR"(\GPU Engine(*)\Utilization Percentage)", PDH_FMT_DOUBLE)) {
    std::map<std::pair<uint64_t, std::wstring>, double> byEngine;
    for (DWORD i = 0; i < readings->count; ++i) {
      const auto& item = readings->items[i];
      LUID luid{};
      if (!item.szName || item.FmtValue.CStatus > PDH_CSTATUS_NEW_DATA ||
          !parseLuidFromInstance(item.szName, luid)) continue;
      const std::wstring_view instance(item.szName);
      const auto suffix = instance.find(L"_phys_");
      const double pct = readings->isLarge ? static_cast<double>(item.FmtValue.largeValue) : item.FmtValue.doubleValue;
      if (suffix == instance.npos || !std::isfinite(pct) || pct < 0) continue;
      const uint64_t key = (static_cast<uint64_t>(luid.HighPart) << 32) | luid.LowPart;
      byEngine[{key, std::wstring(instance.substr(suffix))}] += pct;
    }
    for (const auto& [engine, value] : byEngine) {
      auto& adapter = result[engine.first];
      const double pct = std::min(100.0, value);
      adapter.busiestPct = std::max(adapter.busiestPct.value_or(0), pct);
      if (containsEngType(engine.second, L"engtype_Compute"))
        adapter.computePct = std::max(adapter.computePct.value_or(0), pct);
      if (containsEngType(engine.second, L"engtype_Copy"))
        adapter.copyPct = std::max(adapter.copyPct.value_or(0), pct);
    }
  }
  return result;
}

std::vector<WindowsGpuProcessInfo> readWindowsGpuProcessList() {
  std::vector<WindowsGpuProcessInfo> out;
  const auto procMap = readWindowsGpuProcessMapInternal();
  out.reserve(procMap.size());
  for (const auto& kv : procMap) {
    // Skip entries with no meaningful GPU activity.
    if (kv.second.utilPct <= 0.0 && kv.second.vramBytes <= 0.0) continue;
    WindowsGpuProcessInfo info;
    info.pid = kv.first;
    info.gpuUtilPct = std::clamp(kv.second.utilPct, 0.0, 100.0);
    info.vramUsedGiB = kv.second.vramBytes / (1024.0 * 1024.0 * 1024.0);
    info.busiestEngine = kv.second.busiestEngine;
    if (kv.second.hasMemory) info.memoryGiB = info.vramUsedGiB;
    out.push_back(info);
  }
  return out;
}
#endif

std::vector<double> readCpuTemperatures() {
#if defined(AI_Z_PLATFORM_LINUX)
  return readCpuTemperatures("/sys/class/hwmon");
#else
  return {};
#endif
}

#if defined(AI_Z_PLATFORM_LINUX)
std::vector<double> readCpuTemperatures(const std::filesystem::path& hwmonRoot) {
  namespace fs = std::filesystem;
  std::vector<double> temperatures;
  std::error_code ec;
  if (!fs::exists(hwmonRoot, ec) || ec) return temperatures;

  const auto readLine = [](const fs::path& path) -> std::string {
    std::ifstream input(path);
    std::string value;
    std::getline(input, value);
    return value;
  };
  const auto isCpuHwmon = [](const std::string& name) {
    return name == "coretemp" || name == "k10temp" || name == "zenpower" ||
           name == "cpu_thermal" || name == "soc_thermal";
  };

  for (fs::directory_iterator hwmonIt(hwmonRoot, ec), end; !ec && hwmonIt != end; hwmonIt.increment(ec)) {
    const auto& hwmon = *hwmonIt;
    if (!hwmon.is_directory(ec)) continue;
    if (!isCpuHwmon(readLine(hwmon.path() / "name"))) continue;

    std::optional<double> fallback;
    std::optional<double> packageTemperature;
    for (fs::directory_iterator entIt(hwmon.path(), ec); !ec && entIt != end; entIt.increment(ec)) {
      const auto& ent = *entIt;
      if (!ent.is_regular_file(ec)) continue;
      const auto fileName = ent.path().filename().string();
      if (fileName.size() <= 10 || fileName.rfind("temp", 0) != 0 ||
          fileName.substr(fileName.size() - 6) != "_input") {
        continue;
      }

      double temperatureC = 0.0;
      try {
        temperatureC = std::stod(readLine(ent.path())) / 1000.0;
      } catch (...) {
        continue;
      }
      if (!std::isfinite(temperatureC) || temperatureC <= 0.0 || temperatureC >= 200.0) continue;
      if (!fallback) fallback = temperatureC;

      const auto stem = fileName.substr(0, fileName.size() - 6);
      std::string label = readLine(hwmon.path() / (stem + "_label"));
      std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      if (label.rfind("package", 0) == 0 || label == "tctl" || label == "cpu") {
        packageTemperature = temperatureC;
        break;
      }
    }
    if (packageTemperature) temperatures.push_back(*packageTemperature);
    else if (fallback) temperatures.push_back(*fallback);
  }
  return temperatures;
}
#endif

#if defined(AI_Z_PLATFORM_WINDOWS)
std::optional<GpuTelemetry> readWindowsGpuTelemetry(std::uint64_t adapterId,
                                                     const std::string& pci, IntelGpuSampler* sampler,
                                                     IntelReadOptions options) {
  GpuTelemetry t;
  bool any = false;
  const LUID id{static_cast<DWORD>(adapterId), static_cast<LONG>(adapterId >> 32)};
  const auto adapter = platform::dxgiAdapter<IDXGIAdapter1>(id);
  DXGI_ADAPTER_DESC1 desc{};
  if (!adapter || FAILED(adapter->GetDesc1(&desc))) return std::nullopt;
  const bool isAmd = desc.VendorId == 0x1002 || desc.VendorId == 0x1022;
  const AmdAdapterLuid luid{id.LowPart, id.HighPart};
  if (desc.VendorId == 0x8086) {
    IntelAdapterPciIds ids;
    ids.vendorId = desc.VendorId;
    ids.deviceId = desc.DeviceId;
    ids.revisionId = desc.Revision;
    ids.subSysId = desc.SubSysId;
    ids.luid = IntelAdapterLuid{id.LowPart, id.HighPart};

    if (!pci.empty()) {
      LinuxGpuTelemetry sysman;
      IntelGpuSampler once;
      fillIntelSysman(pci, sysman, sampler ? *sampler : once, options);
      if (!sampler && once.primed()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        sysman = {};
        fillIntelSysman(pci, sysman, once, options);
      }
      if (!sysman.source.empty()) {
        t.watts = sysman.watts;
        t.source = sysman.source;
        static_cast<GpuSensors&>(t) = std::move(sysman);
        any = true;
      }
    }
    if (const auto igcl = readIgclTelemetryForPciIds(ids)) {
      if (!t.utilPct) t.utilPct = igcl->gpuUtilPct;
      if (!t.tempC) t.tempC = igcl->tempC;
      if (!t.watts) t.watts = igcl->powerW;
      if (!t.gpuClockMHz) t.gpuClockMHz = igcl->gpuClockMHz;
      if (!t.memClockMHz) t.memClockMHz = igcl->memClockMHz;
      if (!t.memoryTempC) t.memoryTempC = igcl->vramTempC;
      if (!t.voltageMv) t.voltageMv = igcl->voltageMv;
      if (!t.memVoltageMv) t.memVoltageMv = igcl->memVoltageMv;
      if (!t.videoActivityPct) t.videoActivityPct = igcl->mediaActivityPct;
      if (!t.memoryReadMBps) t.memoryReadMBps = igcl->vramReadBandwidthMBps;
      if (!t.memoryWriteMBps) t.memoryWriteMBps = igcl->vramWriteBandwidthMBps;
      if (!t.packageEnergyMilliJoules) t.packageEnergyMilliJoules = igcl->energyMilliJoules;
      if (!t.packagePowerWatts) t.packagePowerWatts = igcl->powerW;
      if (!t.fanRpm && igcl->fanSpeedRpm) t.fanRpm = static_cast<unsigned>(*igcl->fanSpeedRpm);
      if (!t.throttled) {
        t.throttled = igcl->throttled;
        t.throttleReason = igcl->throttleState;
      }
      // PCIe link info from IGCL.
      if (!t.pcieLinkWidth && igcl->pcieLinkWidth && *igcl->pcieLinkWidth > 0) {
        t.pcieLinkWidth = static_cast<unsigned int>(*igcl->pcieLinkWidth);
      }
      if (!t.pcieLinkGen && igcl->pcieLinkGen && *igcl->pcieLinkGen > 0) {
        t.pcieLinkGen = static_cast<unsigned int>(*igcl->pcieLinkGen);
      }
      // Fallback: use Windows SetupAPI for PCIe link if IGCL didn't provide it.
      // Only use if values look plausible (Gen2+ and at least x4 lanes for discrete GPUs).
      if (!t.pcieLinkWidth) {
        if (const auto pcie = queryWinPcieLinkInfo(id)) {
          // Intel discrete GPUs should be at least PCIe 3.0 x8 - filter out implausible values
          if (pcie->currentLinkWidth >= 4 && pcie->currentLinkSpeed >= 2) {
            t.pcieLinkWidth = static_cast<unsigned int>(pcie->currentLinkWidth);
            t.pcieLinkGen = static_cast<unsigned int>(pcie->currentLinkSpeed);
          }
        }
      }
      // Throttle state as pstate for Intel GPUs.
      if (t.source.empty() && !igcl->throttleState.empty()) {
        t.pstate = igcl->throttleState;
      }
      if (t.source.empty()) t.source = "igcl";
      any = true;
    }
  }

  if (isAmd) {
    if (const auto adlx = readAdlxTelemetryForDxgi(luid)) {
      if (adlx->gpuUtilPct) t.utilPct = *adlx->gpuUtilPct;
      if (adlx->tempC) t.tempC = *adlx->tempC;
      t.hotspotC = adlx->hotspotC;
      t.memoryTempC = adlx->memoryTempC;
      t.voltageMv = adlx->voltageMv;
      t.fanRpm = adlx->fanRpm;
      if (adlx->powerW) t.watts = *adlx->powerW;
      if (adlx->gpuClockMHz) t.gpuClockMHz = *adlx->gpuClockMHz;
      if (adlx->memClockMHz) t.memClockMHz = *adlx->memClockMHz;
      if (adlx->vramUsedGiB) t.vramUsedGiB = *adlx->vramUsedGiB;
      if (adlx->vramTotalGiB) t.vramTotalGiB = *adlx->vramTotalGiB;
      if (t.source.empty()) t.source = "adlx";
      any = true;
    }
  }

  // D3DKMT fallback for performance data (temp, power, fan, memory clock) - works for any vendor.
  if (!t.tempC || !t.watts || !t.memClockMHz || (isAmd && !t.fanRpm)) {
    if (const auto perf = queryD3dkmtAdapterPerfData(id)) {
      if (isAmd && !t.fanRpm && perf->fanRpm > 0 && perf->fanRpm != UINT32_MAX)
        t.fanRpm = perf->fanRpm;
      if (!t.tempC && perf->temperatureC > 0.0) {
        t.tempC = perf->temperatureC;
      }
      if (!t.watts && perf->powerWatts && *perf->powerWatts > 0.0) {
        t.watts = *perf->powerWatts;
      }
      // Memory clock from D3DKMT (Hz to MHz conversion)
      if (!t.memClockMHz && perf->memoryFrequencyHz > 0) {
        t.memClockMHz = static_cast<unsigned int>(perf->memoryFrequencyHz / 1000000);
      }
      if (t.source.empty()) t.source = "d3dkmt";
      any = true;
    }
  }

  // Width alone is still useful; some backends can't reliably report a Gen.
  if (!t.pcieLinkWidth) {
    if (isAmd) {
      if (const auto link = readAdlxPcieLinkForDxgi(luid)) {
        t.pcieLinkWidth = link->width;
        if (link->generation) t.pcieLinkGen = link->generation;
        any = true;
      } else {
        // Still show *why* it's missing (so the UI doesn't just show "--" silently).
        t.pcieLinkNote = amdPcieLinkNoteForDxgi(luid);
      }
    }
  }

  if (any) return t;
  return std::nullopt;
}
#endif

}  // namespace aiz::metrics
