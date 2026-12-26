#include "intel_gpu.h"

#include <utility>

namespace aiz {

std::optional<IntelLevelZeroPcieRate> IntelLevelZeroPcieRateSampler::sample(
    std::optional<IntelLevelZeroPcieCounters> counters) {
  const auto previous = std::exchange(previous_, counters);
  if (!previous || !counters || counters->timestampUs <= previous->timestampUs ||
      counters->rxBytes < previous->rxBytes || counters->txBytes < previous->txBytes) {
    return std::nullopt;
  }
  // Match AI-Z's existing PCIe display units (1024^2 bytes per displayed MB).
  const double scale = 1'000'000.0 / (1024.0 * 1024.0) /
                       static_cast<double>(counters->timestampUs - previous->timestampUs);
  return IntelLevelZeroPcieRate{
      static_cast<double>(counters->rxBytes - previous->rxBytes) * scale,
      static_cast<double>(counters->txBytes - previous->txBytes) * scale,
  };
}

}  // namespace aiz

#if defined(AI_Z_HAS_LEVEL_ZERO_SYSMAN)

#if INTPTR_MAX == INT64_MAX
#include "../../../third_party/level_zero/zes_api.h"
#else
#include <level_zero/zes_api.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>

namespace aiz {
namespace {

struct Sysman {
  std::shared_ptr<platform::DynamicLibrary> lib;

  template<class Function>
  Function load(const char* name) {
    Function fn{};
    if (lib && lib->isValid()) lib->loadSymbol(name, fn);
    return fn;
  }

  // Only discovery is required. Older loaders omit individual entry points.
#define ZES_FN(name) decltype(&::zes##name) name = load<decltype(&::zes##name)>("zes" #name)
  ZES_FN(Init);
  ZES_FN(DriverGet);
  ZES_FN(DeviceGet);
  ZES_FN(DeviceGetProperties);
  ZES_FN(DeviceGetEccState);
#ifdef ZES_DEVICE_HEALTH_EXT_NAME
  ZES_FN(DeviceGetHealthStatusExt);
#endif
  ZES_FN(DevicePciGetProperties);
  ZES_FN(DevicePciGetState);
  ZES_FN(DevicePciGetStats);
  ZES_FN(DeviceEnumMemoryModules);
  ZES_FN(MemoryGetProperties);
  ZES_FN(MemoryGetState);
  ZES_FN(MemoryGetBandwidth);
  ZES_FN(DeviceEnumEngineGroups);
  ZES_FN(EngineGetProperties);
  ZES_FN(EngineGetActivity);
  ZES_FN(DeviceEnumPowerDomains);
  ZES_FN(DeviceGetCardPowerDomain);
  ZES_FN(PowerGetProperties);
  ZES_FN(PowerGetEnergyCounter);
  ZES_FN(PowerGetLimits);
  ZES_FN(PowerGetLimitsExt);
  ZES_FN(DeviceEnumFrequencyDomains);
  ZES_FN(FrequencyGetProperties);
  ZES_FN(FrequencyGetState);
  ZES_FN(DeviceEnumTemperatureSensors);
  ZES_FN(TemperatureGetProperties);
  ZES_FN(TemperatureGetState);
  ZES_FN(DeviceEnumFans);
  ZES_FN(FanGetState);
  ZES_FN(DeviceEnumFabricPorts);
  ZES_FN(FabricPortGetThroughput);
  ZES_FN(DeviceEnumRasErrorSets);
  ZES_FN(RasGetProperties);
  ZES_FN(RasGetState);
#ifdef ZES_RAS_GET_STATE_EXP_NAME
  ZES_FN(RasGetStateExp);
#endif
#undef ZES_FN
};

template<class T, class Function, class... Args>
std::vector<T> enumerate(Function fn, Args... args) {
  std::uint32_t count = 0;
  if (!fn || fn(args..., &count, nullptr) != ZE_RESULT_SUCCESS || !count) return {};
  std::vector<T> values(count);
  if constexpr (std::is_same_v<T, zes_power_limit_ext_desc_t>) {
    for (auto& v : values) v.stype = ZES_STRUCTURE_TYPE_POWER_LIMIT_EXT_DESC;
  }
  if (fn(args..., &count, values.data()) != ZE_RESULT_SUCCESS || count > values.size()) return {};
  values.resize(count);
  return values;
}

template<class T>
T structure(zes_structure_type_t type) {
  T result{};
  result.stype = type;
  return result;
}

struct Device {
  const Sysman& api;
  zes_device_handle_t handle;
  zes_pci_properties_t pci;
  std::string name;
  zes_pwr_handle_t card = nullptr;
  zes_pwr_handle_t package = nullptr;
  std::optional<double> maxLimitWatts;
  std::vector<zes_mem_handle_t> memory = enumerate<zes_mem_handle_t>(api.DeviceEnumMemoryModules, handle);
  std::vector<zes_engine_handle_t> engines = enumerate<zes_engine_handle_t>(api.DeviceEnumEngineGroups, handle);
  std::vector<zes_freq_handle_t> clocks = enumerate<zes_freq_handle_t>(api.DeviceEnumFrequencyDomains, handle);
  std::vector<zes_temp_handle_t> temps = enumerate<zes_temp_handle_t>(api.DeviceEnumTemperatureSensors, handle);
  std::vector<zes_fan_handle_t> fans = enumerate<zes_fan_handle_t>(api.DeviceEnumFans, handle);
  std::vector<zes_fabric_port_handle_t> ports = enumerate<zes_fabric_port_handle_t>(api.DeviceEnumFabricPorts, handle);
  std::vector<zes_ras_handle_t> errors = enumerate<zes_ras_handle_t>(api.DeviceEnumRasErrorSets, handle);

  Device(const Sysman& api, zes_device_handle_t handle, zes_pci_properties_t pci)
      : api(api), handle(handle), pci(pci) {
    auto props = structure<zes_device_properties_t>(ZES_STRUCTURE_TYPE_DEVICE_PROPERTIES);
    props.core.stype = ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES;
    if (api.DeviceGetProperties && api.DeviceGetProperties(handle, &props) == ZE_RESULT_SUCCESS) {
      name = props.modelName;
      if (name.empty() || name == "unknown") name = props.core.name;
      if (name == "unknown") name.clear();
    }
    if (api.DeviceGetCardPowerDomain && api.DeviceGetCardPowerDomain(handle, &card) != ZE_RESULT_SUCCESS)
      card = nullptr;
    if (!api.PowerGetProperties) return;
    for (auto h : enumerate<zes_pwr_handle_t>(api.DeviceEnumPowerDomains, handle)) {
      if (h == card) continue;
      auto p = structure<zes_power_properties_t>(ZES_STRUCTURE_TYPE_POWER_PROPERTIES);
      auto ext = structure<zes_power_ext_properties_t>(ZES_STRUCTURE_TYPE_POWER_EXT_PROPERTIES);
      auto limit = structure<zes_power_limit_ext_desc_t>(ZES_STRUCTURE_TYPE_POWER_LIMIT_EXT_DESC);
      ext.defaultLimit = &limit;
      p.pNext = &ext;
      if (api.PowerGetProperties(h, &p) != ZE_RESULT_SUCCESS || p.onSubdevice) continue;
      if (ext.domain == ZES_POWER_DOMAIN_CARD) card = h;
      if (ext.domain == ZES_POWER_DOMAIN_PACKAGE) package = h;
    }
    if (card) {
      auto p = structure<zes_power_properties_t>(ZES_STRUCTURE_TYPE_POWER_PROPERTIES);
      if (api.PowerGetProperties(card, &p) == ZE_RESULT_SUCCESS && p.maxLimit > 0)
        maxLimitWatts = p.maxLimit / 1000.0;
    }
  }
};

std::map<std::string, Device> discover(const Sysman& api) {
  std::map<std::string, Device> devices;
  if (!api.Init || !api.DevicePciGetProperties || api.Init(0) != ZE_RESULT_SUCCESS) return devices;
  for (auto driver : enumerate<zes_driver_handle_t>(api.DriverGet)) {
    for (auto handle : enumerate<zes_device_handle_t>(api.DeviceGet, driver)) {
      auto pci = structure<zes_pci_properties_t>(ZES_STRUCTURE_TYPE_PCI_PROPERTIES);
      if (api.DevicePciGetProperties(handle, &pci) != ZE_RESULT_SUCCESS) continue;
      const auto& a = pci.address;
      std::ostringstream bdf;
      bdf << std::hex << std::setfill('0') << std::setw(4) << a.domain << ':' << std::setw(2) << a.bus
          << ':' << std::setw(2) << a.device << '.' << a.function;
      devices.try_emplace(bdf.str(), api, handle, pci);
    }
  }
  return devices;
}

}  // namespace

struct IntelSysman::Impl {
  explicit Impl(std::unique_ptr<platform::DynamicLibrary> loader) : api{std::move(loader)} {}
  Sysman api;
  std::map<std::string, Device> devices = discover(api);

  const Device* lookup(const std::string& pci) const {
    const auto it = devices.find(pci);
    return it == devices.end() ? nullptr : &it->second;
  }
};

IntelSysman::IntelSysman(std::unique_ptr<platform::DynamicLibrary> loader)
    : impl_(std::make_unique<Impl>(std::move(loader))) {}
IntelSysman::~IntelSysman() = default;

namespace {
const IntelSysman& sysman() {
#if defined(AI_Z_PLATFORM_WINDOWS)
  static const IntelSysman instance(platform::loadLibrary({"ze_loader.dll"}));
#else
  static const IntelSysman instance(platform::loadLibrary({"libze_loader.so.1", "libze_loader.so"}));
#endif
  return instance;
}

std::optional<IntelLevelZeroMemory> memoryUsage(const Device& d, GpuSensors* sensors = nullptr) {
  if (!d.api.MemoryGetProperties || !d.api.MemoryGetState) return {};
  std::uint64_t used = 0, total = 0;
  for (auto h : d.memory) {
    auto p = structure<zes_mem_properties_t>(ZES_STRUCTURE_TYPE_MEM_PROPERTIES);
    if (d.api.MemoryGetProperties(h, &p) != ZE_RESULT_SUCCESS || p.location != ZES_MEM_LOC_DEVICE) continue;
    auto state = structure<zes_mem_state_t>(ZES_STRUCTURE_TYPE_MEM_STATE);
#ifdef ZES_MEM_PAGE_OFFLINE_STATE_EXP_NAME
    // A driver may accept an unknown extension without writing its outputs.
    auto pages = structure<zes_mem_page_offline_state_exp_t>(ZES_STRUCTURE_TYPE_MEMORY_PAGE_OFFLINE_STATE_EXP);
    pages.memoryPageOffline = UINT32_MAX;
    if (sensors) state.pNext = &pages;
#endif
    if (d.api.MemoryGetState(h, &state) != ZE_RESULT_SUCCESS) {
      if (!state.pNext) continue;
      state.pNext = nullptr;
      if (d.api.MemoryGetState(h, &state) != ZE_RESULT_SUCCESS) continue;
    }
#ifdef ZES_MEM_PAGE_OFFLINE_STATE_EXP_NAME
    if (sensors && state.pNext && pages.memoryPageOffline != UINT32_MAX)
      sensors->offlineMemoryPages = sensors->offlineMemoryPages.value_or(0) + pages.memoryPageOffline;
#endif
    const auto size = p.physicalSize ? p.physicalSize : state.size;
    if (size == UINT64_MAX || state.free > size) continue;
    total += size;
    used += size - state.free;
  }
  if (!total) return {};
  constexpr double gib = 1ULL << 30;
  return IntelLevelZeroMemory{used / gib, total / gib};
}

IntelLevelZeroPcieReading pciStats(const Device& d, GpuSensors& t, bool traffic) {
  if (!d.api.DevicePciGetStats || !(d.pci.haveReplayCounters || (traffic && d.pci.haveBandwidthCounters)))
    return {};
  zes_pci_stats_t stats{};
  const auto result = d.api.DevicePciGetStats(d.handle, &stats);
  if (result == ZE_RESULT_ERROR_INSUFFICIENT_PERMISSIONS) return {std::nullopt, true};
  if (result != ZE_RESULT_SUCCESS) return {};
  if (stats.speed.gen > 0) t.pcieLinkGen = stats.speed.gen;
  if (stats.speed.width > 0) t.pcieLinkWidth = stats.speed.width;
  if (d.pci.haveReplayCounters && stats.replayCounter != UINT64_MAX) t.pcieReplayCount = stats.replayCounter;
  if (!traffic || !d.pci.haveBandwidthCounters || stats.rxCounter == UINT64_MAX || stats.txCounter == UINT64_MAX)
    return {};
  return {IntelLevelZeroPcieCounters{stats.rxCounter, stats.txCounter, stats.timestamp}};
}

template<class T>
void maximum(std::optional<T>& result, T value) {
  if (!result || *result < value) result = value;
}

std::string throttleReasons(unsigned flags) {
  if (!flags) return "none";
  std::string result;
  constexpr const char* names[] = {"PL1", "PL2", "current", "thermal", "PSU", "SW", "HW"};
  for (unsigned i = 0; flags; ++i, flags >>= 1) {
    if (!(flags & 1)) continue;
    if (!result.empty()) result += '+';
    result += i < std::size(names) ? names[i] : "bit" + std::to_string(i);
  }
  return result;
}

void readClocks(const Device& d, GpuSensors& t) {
  if (!d.api.FrequencyGetProperties || !d.api.FrequencyGetState) return;
  std::optional<unsigned> reasons;
  for (auto h : d.clocks) {
    auto p = structure<zes_freq_properties_t>(ZES_STRUCTURE_TYPE_FREQ_PROPERTIES);
    auto state = structure<zes_freq_state_t>(ZES_STRUCTURE_TYPE_FREQ_STATE);
    if (d.api.FrequencyGetProperties(h, &p) != ZE_RESULT_SUCCESS ||
        d.api.FrequencyGetState(h, &state) != ZE_RESULT_SUCCESS) continue;
    if (p.type == ZES_FREQ_DOMAIN_GPU && state.throttleReasons != UINT32_MAX)
      reasons = reasons.value_or(0) | state.throttleReasons;
    if (state.actual >= 0 && state.actual < UINT32_MAX) {
      const auto mhz = static_cast<unsigned>(std::round(state.actual));
      if (p.type == ZES_FREQ_DOMAIN_GPU) maximum(t.gpuClockMHz, mhz);
      if (p.type == ZES_FREQ_DOMAIN_MEMORY) maximum(t.memClockMHz, mhz);
      if (p.type == ZES_FREQ_DOMAIN_MEDIA) maximum(t.videoClockMHz, mhz);
    }
    if (state.currentVoltage >= 0 && state.currentVoltage < UINT32_MAX / 1000) {
      const auto mv = static_cast<unsigned>(std::round(state.currentVoltage * 1000));
      if (p.type == ZES_FREQ_DOMAIN_GPU) maximum(t.voltageMv, mv);
      if (p.type == ZES_FREQ_DOMAIN_MEMORY) maximum(t.memVoltageMv, mv);
    }
  }
  if (reasons) {
    t.throttled = *reasons != 0;
    t.throttleReason = throttleReasons(*reasons);
  }
}

void readCooling(const Device& d, GpuSensors& t) {
  if (d.api.FanGetState) {
    for (auto h : d.fans) {
      std::int32_t speed;
      if (d.api.FanGetState(h, ZES_FAN_SPEED_UNITS_RPM, &speed) == ZE_RESULT_SUCCESS && speed >= 0)
        maximum(t.fanRpm, static_cast<unsigned>(speed));
      if (d.api.FanGetState(h, ZES_FAN_SPEED_UNITS_PERCENT, &speed) == ZE_RESULT_SUCCESS && speed >= 0 && speed <= 100)
        maximum(t.fanPct, static_cast<double>(speed));
    }
  }
  if (!d.api.TemperatureGetProperties || !d.api.TemperatureGetState) return;
  std::optional<double> global;
  for (auto h : d.temps) {
    auto p = structure<zes_temp_properties_t>(ZES_STRUCTURE_TYPE_TEMP_PROPERTIES);
    double c;
    if (d.api.TemperatureGetProperties(h, &p) != ZE_RESULT_SUCCESS ||
        d.api.TemperatureGetState(h, &c) != ZE_RESULT_SUCCESS || !(c >= 0 && c < 200)) continue;
    if (p.type == ZES_TEMP_SENSORS_GPU) maximum(t.tempC, c);
    if (p.type == ZES_TEMP_SENSORS_GLOBAL) maximum(global, c);
    if (p.type == ZES_TEMP_SENSORS_MEMORY) maximum(t.memoryTempC, c);
    // Board and regulator sensors may be aggregate (6, 8) or individual (10, 11).
    if (p.type == 6 || p.type == 10) maximum(t.boardTempC, c);
    if (p.type == 8 || p.type == 11) maximum(t.regulatorTempC, c);
  }
  if (!t.tempC) t.tempC = global;
}

void readLimits(const Device& d, GpuSensors& t) {
  if (!d.card) return;
  t.powerMaxLimitWatts = d.maxLimitWatts;
  for (const auto& p : enumerate<zes_power_limit_ext_desc_t>(d.api.PowerGetLimitsExt, d.card)) {
    if (p.limitUnit != ZES_LIMIT_UNIT_POWER || p.limit < 0 || (!p.enabledStateLocked && !p.enabled)) continue;
    if (p.level == ZES_POWER_LEVEL_SUSTAINED) t.powerLimitWatts = p.limit / 1000.0;
    if (p.level == ZES_POWER_LEVEL_BURST) t.powerBurstWatts = p.limit / 1000.0;
    if (p.level == ZES_POWER_LEVEL_PEAK) t.powerPeakWatts = p.limit / 1000.0;
  }
  if (!t.powerLimitWatts && d.api.PowerGetLimits) {
    zes_power_sustained_limit_t sustained{};
    if (d.api.PowerGetLimits(d.card, &sustained, nullptr, nullptr) == ZE_RESULT_SUCCESS &&
        sustained.enabled && sustained.power >= 0) t.powerLimitWatts = sustained.power / 1000.0;
  }
  if (!t.powerLimitWatts) t.powerLimitWatts = t.powerBurstWatts;
}

struct Interval {
  using Counter = IntelGpuSampler::Counter;
  std::map<const void*, Counter> previous;
  std::map<const void*, Counter>& current;

  std::optional<Counter> delta(const void* key, Counter next) {
    if (next.value == UINT64_MAX || next.second == UINT64_MAX || next.time == UINT64_MAX) return {};
    current.emplace(key, next);
    const auto it = previous.find(key);
    if (it == previous.end()) return {};
    const auto& old = it->second;
    if (next.time <= old.time || next.value < old.value || next.second < old.second) return {};
    return Counter{next.time - old.time, next.value - old.value, next.second - old.second};
  }
};

void readPower(const Device& d, LinuxGpuTelemetry& t, Interval& interval) {
  readLimits(d, t);
  if (!d.api.PowerGetEnergyCounter) return;
  for (auto h : {d.card, d.package}) {
    zes_power_energy_counter_t energy{};
    if (!h || d.api.PowerGetEnergyCounter(h, &energy) != ZE_RESULT_SUCCESS || energy.energy == UINT64_MAX) continue;
    const bool card = h == d.card;
    (card ? t.energyMilliJoules : t.packageEnergyMilliJoules) = energy.energy / 1000;
    if (auto diff = interval.delta(h, {energy.timestamp, energy.energy})) {
      // Microjoules divided by microseconds give watts.
      (card ? t.powerAverageWatts : t.packagePowerWatts) = static_cast<double>(diff->value) / diff->time;
    }
  }
  t.watts = t.powerAverageWatts;
}

void readBandwidth(const Device& d, GpuSensors& t, Interval& interval) {
  double read = 0, write = 0, peak = 0;
  bool complete = d.api.MemoryGetBandwidth && !d.memory.empty();
  if (d.api.MemoryGetBandwidth) {
    for (auto h : d.memory) {
      zes_mem_bandwidth_t bw{};
      if (d.api.MemoryGetBandwidth(h, &bw) != ZE_RESULT_SUCCESS) {
        complete = false;
        continue;
      }
      auto diff = interval.delta(h, {bw.timestamp, bw.readCounter, bw.writeCounter});
      if (!diff) {
        complete = false;
        continue;
      }
      // Bytes per microsecond are decimal MB/s. Each module has its own timer.
      read += static_cast<double>(diff->value) / diff->time;
      write += static_cast<double>(diff->second) / diff->time;
      if (!bw.maxBandwidth || bw.maxBandwidth == UINT64_MAX) peak = -1;
      else if (peak >= 0) peak += bw.maxBandwidth / 1e6;
    }
  }
  if (complete) {
    t.memoryReadMBps = read;
    t.memoryWriteMBps = write;
    if (peak > 0) t.memoryBandwidthPct = std::min(100.0, 100 * (read + write) / peak);
  }
  if (!d.api.FabricPortGetThroughput) return;
  for (size_t i = 0; i < d.ports.size(); ++i) {
    const auto h = d.ports[i];
    zes_fabric_port_throughput_t bw{};
    if (d.api.FabricPortGetThroughput(h, &bw) != ZE_RESULT_SUCCESS) continue;
    const auto diff = interval.delta(h, {bw.timestamp, bw.rxCounter, bw.txCounter});
    if (!diff) continue;
    const auto port = "port_" + std::to_string(i);
    const double rx = static_cast<double>(diff->value) / diff->time;
    const double tx = static_cast<double>(diff->second) / diff->time;
    t.xeLinkMBps[port + "_rx"] = rx;
    t.xeLinkMBps[port + "_tx"] = tx;
    t.xeLinkRxMBps = t.xeLinkRxMBps.value_or(0) + rx;
    t.xeLinkTxMBps = t.xeLinkTxMBps.value_or(0) + tx;
  }
}

void readEngines(const Device& d, GpuSensors& t, Interval& interval) {
  if (!d.api.EngineGetActivity || !d.api.EngineGetProperties) return;
  std::optional<double> busiest;
  for (size_t i = 0; i < d.engines.size(); ++i) {
    const auto h = d.engines[i];
    auto p = structure<zes_engine_properties_t>(ZES_STRUCTURE_TYPE_ENGINE_PROPERTIES);
    zes_engine_stats_t stats{};
    if (d.api.EngineGetProperties(h, &p) != ZE_RESULT_SUCCESS ||
        d.api.EngineGetActivity(h, &stats) != ZE_RESULT_SUCCESS) continue;
    const auto diff = interval.delta(h, {stats.timestamp, stats.activeTime});
    if (!diff) continue;
    const double pct = std::min(100.0, 100.0 * diff->value / diff->time);
    maximum(busiest, pct);
    const auto record = [&](const char* name, std::optional<double>& target) {
      maximum(target, pct);
      std::string key = p.onSubdevice ? "tile_" + std::to_string(p.subdeviceId) + "_" : "";
      t.engineUtilPct[key + name + "_" + std::to_string(i)] = pct;
    };
    switch (p.type) {
      case ZES_ENGINE_GROUP_ALL: record("all", t.utilPct); break;
      case ZES_ENGINE_GROUP_COMPUTE_ALL: record("compute_group", t.computeUtilPct); break;
      case ZES_ENGINE_GROUP_RENDER_ALL: record("render_group", t.renderUtilPct); break;
      case ZES_ENGINE_GROUP_COPY_ALL: record("copy_group", t.copyUtilPct); break;
      case ZES_ENGINE_GROUP_MEDIA_ALL: record("media_group", t.videoActivityPct); break;
      case ZES_ENGINE_GROUP_3D_ALL: record("3d_group", t.threeDUtilPct); break;
      case ZES_ENGINE_GROUP_COMPUTE_SINGLE: record("compute", t.computeUtilPct); break;
      case ZES_ENGINE_GROUP_RENDER_SINGLE: record("render", t.renderUtilPct); break;
      case ZES_ENGINE_GROUP_COPY_SINGLE: record("copy", t.copyUtilPct); break;
      case ZES_ENGINE_GROUP_MEDIA_DECODE_SINGLE: record("decode", t.decoderUtilPct); break;
      case ZES_ENGINE_GROUP_MEDIA_ENCODE_SINGLE: record("encode", t.encoderUtilPct); break;
      case ZES_ENGINE_GROUP_MEDIA_ENHANCEMENT_SINGLE: record("enhancement", t.mediaEnhancementUtilPct); break;
      case ZES_ENGINE_GROUP_3D_SINGLE: record("3d", t.threeDUtilPct); break;
      case ZES_ENGINE_GROUP_3D_RENDER_COMPUTE_ALL: record("3d_render_compute", busiest); break;
      default:
        // MEDIA_CODEC_SINGLE (14) is combined encode/decode on newer drivers.
        if (p.type == 14) record("codec", t.videoActivityPct);
        break;
    }
  }
  if (!t.utilPct) t.utilPct = busiest;
}

void readErrors(const Device& d, GpuSensors& t) {
  auto ecc = structure<zes_device_ecc_properties_t>(ZES_STRUCTURE_TYPE_DEVICE_ECC_PROPERTIES);
  if (d.api.DeviceGetEccState && d.api.DeviceGetEccState(d.handle, &ecc) == ZE_RESULT_SUCCESS) {
    if (ecc.currentState == ZES_DEVICE_ECC_STATE_ENABLED) t.eccEnabled = true;
    if (ecc.currentState == ZES_DEVICE_ECC_STATE_DISABLED) t.eccEnabled = false;
  }
#ifdef ZES_DEVICE_HEALTH_EXT_NAME
  zes_device_health_status_ext_t status{};
  if (d.api.DeviceGetHealthStatusExt && d.api.DeviceGetHealthStatusExt(d.handle, &status) == ZE_RESULT_SUCCESS) {
    switch (status) {
      case ZES_DEVICE_HEALTH_STATUS_EXT_OK: t.deviceHealth = "ok"; break;
      case ZES_DEVICE_HEALTH_STATUS_EXT_WARNING: t.deviceHealth = "warning"; break;
      case ZES_DEVICE_HEALTH_STATUS_EXT_CRITICAL: t.deviceHealth = "critical"; break;
      case ZES_DEVICE_HEALTH_STATUS_EXT_FAILED: t.deviceHealth = "failed"; break;
      default: break;
    }
  }
#endif
  if (!d.api.RasGetProperties) return;
  for (auto h : d.errors) {
    auto p = structure<zes_ras_properties_t>(ZES_STRUCTURE_TYPE_RAS_PROPERTIES);
    if (d.api.RasGetProperties(h, &p) != ZE_RESULT_SUCCESS) continue;
    if (p.type != ZES_RAS_ERROR_TYPE_CORRECTABLE && p.type != ZES_RAS_ERROR_TYPE_UNCORRECTABLE) continue;
    const bool corrected = p.type == ZES_RAS_ERROR_TYPE_CORRECTABLE;
    const auto record = [&](unsigned category, std::uint64_t count) {
      // The first seven categories have the same IDs in the base and extended APIs.
      constexpr const char* names[] = {"reset", "programming", "driver", "compute", "non_compute",
                                       "cache", "display", "memory", "scale", "l3_fabric",
                                       "pcie", "fabric", "soc_internal"};
      if (count == UINT64_MAX) return;
      std::string key = category < std::size(names) ? names[category] : "category_" + std::to_string(category);
      key += corrected ? "_correctable" : "_uncorrectable";
      auto& total = t.rasErrors[key];
      total += count;
      if (category == 7) (corrected ? t.eccCorrectable : t.eccUncorrectable) = total;
    };
#ifdef ZES_RAS_GET_STATE_EXP_NAME
    const auto errors = enumerate<zes_ras_state_exp_t>(d.api.RasGetStateExp, h);
    if (!errors.empty()) {
      for (const auto& e : errors) record(e.category, e.errorCounter);
      continue;
    }
#endif
    auto state = structure<zes_ras_state_t>(ZES_STRUCTURE_TYPE_RAS_STATE);
    if (d.api.RasGetState && d.api.RasGetState(h, false, &state) == ZE_RESULT_SUCCESS) {
      for (unsigned i = 0; i < std::size(state.category); ++i) record(i, state.category[i]);
    }
  }
  for (const std::string name : {"cache", "non_compute"}) {
    const auto cor = t.rasErrors.find(name + "_correctable");
    const auto unc = t.rasErrors.find(name + "_uncorrectable");
    if (cor != t.rasErrors.end() && unc != t.rasErrors.end() && UINT64_MAX - cor->second >= unc->second)
      t.rasErrors[name + "_total"] = cor->second + unc->second;
  }
}
}  // namespace

void configureIntelEuProfiling(bool enabled) {
  if (!enabled || std::getenv("ZET_ENABLE_METRICS")) return;
#if defined(AI_Z_PLATFORM_WINDOWS)
  _putenv_s("ZET_ENABLE_METRICS", "1");
#else
  setenv("ZET_ENABLE_METRICS", "1", 0);
#endif
}

void fillIntelSysman(const std::string& pci, LinuxGpuTelemetry& t, IntelGpuSampler& sampler, IntelReadOptions options) {
  if (!pci.empty()) sysman().read(pci, t, sampler, options);
}

void IntelSysman::read(const std::string& pci, LinuxGpuTelemetry& t, IntelGpuSampler& sampler,
                       IntelReadOptions options) const {
  // The compute runtime reads this switch at initialization. Avoid activating
  // profiling counters in applications that have not requested them.
  const char* metrics = std::getenv("ZET_ENABLE_METRICS");
  if (!options.eu || !metrics || std::string_view(metrics) != "1") {
    sampler.eu.reset();
    sampler.triedEu = false;
  } else if (!sampler.triedEu) {
    sampler.triedEu = true;
    sampler.eu = openIntelEuStream(impl_->api.lib, pci);
  } else if (sampler.eu && sampler.eu->read(t)) {
    t.source = "level-zero";
  }
  const auto* d = impl_->lookup(pci);
  if (!d) return;
  t.source = "level-zero";
  t.name = d->name;
  Interval interval{std::exchange(sampler.domains, {}), sampler.domains};
  if (const auto mem = memoryUsage(*d, options.ras ? &t : nullptr)) {
    t.vramUsedGiB = mem->usedGiB;
    t.vramTotalGiB = mem->totalGiB;
  }
  readClocks(*d, t);
  readCooling(*d, t);
  readPower(*d, t, interval);
  const auto beforeEngines = sampler.domains.size();
  if (options.engines) readEngines(*d, t, interval);
  sampler.hasEngines = sampler.domains.size() > beforeEngines;
  if (options.bandwidth) readBandwidth(*d, t, interval);
  if (options.ras) readErrors(*d, t);

  const auto stats = pciStats(*d, t, options.pcieTraffic);
  sampler.hasPcie = stats.counters.has_value();
  t.pciePermissionDenied = options.pcieTraffic && d->pci.haveBandwidthCounters && stats.permissionDenied;
  if (const auto rate = sampler.pcie.sample(stats.counters)) {
    t.pcieRxMBps = rate->rxMBps;
    t.pcieTxMBps = rate->txMBps;
  }
  auto state = structure<zes_pci_state_t>(ZES_STRUCTURE_TYPE_PCI_STATE);
  if (d->api.DevicePciGetState && d->api.DevicePciGetState(d->handle, &state) == ZE_RESULT_SUCCESS) {
    if (state.speed.gen > 0) t.pcieLinkGen = state.speed.gen;
    if (state.speed.width > 0) t.pcieLinkWidth = state.speed.width;
  }
}

std::optional<IntelLevelZeroMemory> readIntelLevelZeroMemoryForPci(const std::string& pci) {
  if (pci.empty()) return {};
  return sysman().memory(pci);
}

std::optional<IntelLevelZeroMemory> IntelSysman::memory(const std::string& pci) const {
  if (const auto* d = impl_->lookup(pci)) return memoryUsage(*d);
  return {};
}

IntelLevelZeroPcieReading readIntelLevelZeroPcieForPci(const std::string& pci) {
  if (pci.empty()) return {};
  return sysman().pcie(pci);
}

IntelLevelZeroPcieReading IntelSysman::pcie(const std::string& pci) const {
  GpuSensors ignored;
  if (const auto* d = impl_->lookup(pci); d && d->pci.haveBandwidthCounters) return pciStats(*d, ignored, true);
  return {};
}

std::string intelDeviceName(const std::string& pci) {
  if (pci.empty()) return {};
  return sysman().name(pci);
}

std::string IntelSysman::name(const std::string& pci) const {
  if (const auto* d = impl_->lookup(pci)) return d->name;
  return {};
}

void appendIntelSpecs(std::vector<std::string>& lines, const std::string& pci) {
  if (!pci.empty()) sysman().appendSpecs(lines, pci);
}

void IntelSysman::appendSpecs(std::vector<std::string>& lines, const std::string& pci) const {
  const auto* d = impl_->lookup(pci);
  if (!d) return;
  auto props = structure<zes_device_properties_t>(ZES_STRUCTURE_TYPE_DEVICE_PROPERTIES);
  props.core.stype = ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES;
  if (d->api.DeviceGetProperties && d->api.DeviceGetProperties(d->handle, &props) == ZE_RESULT_SUCCESS) {
    if (props.numSubdevices) lines.push_back(" Tiles: " + std::to_string(props.numSubdevices));
    const auto& core = props.core;
    const auto eus = core.numSlices * core.numSubslicesPerSlice * core.numEUsPerSubslice;
    if (eus) lines.push_back(" Execution units: " + std::to_string(eus));
    if (core.deviceId) {
      std::ostringstream id;
      id << " Device ID: 0x" << std::hex << std::setw(4) << std::setfill('0') << core.deviceId;
      lines.push_back(id.str());
    }
    if (props.driverVersion[0] && std::string_view(props.driverVersion) != "unknown")
      lines.push_back(" Driver Version: " + std::string(props.driverVersion));
  }
  const auto link = [&](const char* label, zes_pci_speed_t speed) {
    if (speed.width > 0 && speed.gen > 0)
      lines.push_back(label + std::to_string(speed.width) + "x@" + std::to_string(speed.gen));
  };
  auto state = structure<zes_pci_state_t>(ZES_STRUCTURE_TYPE_PCI_STATE);
  if (d->api.DevicePciGetState && d->api.DevicePciGetState(d->handle, &state) == ZE_RESULT_SUCCESS)
    link(" PCIe: ", state.speed);
  link(" PCIe max: ", d->pci.maxSpeed);
  std::map<std::string, unsigned> clocks;
  if (d->api.FrequencyGetProperties) {
    for (auto h : d->clocks) {
      auto p = structure<zes_freq_properties_t>(ZES_STRUCTURE_TYPE_FREQ_PROPERTIES);
      if (d->api.FrequencyGetProperties(h, &p) != ZE_RESULT_SUCCESS || !(p.max > 0 && p.max < UINT32_MAX)) continue;
      if (p.type != ZES_FREQ_DOMAIN_GPU && p.type != ZES_FREQ_DOMAIN_MEMORY && p.type != ZES_FREQ_DOMAIN_MEDIA) continue;
      const auto name = p.type == ZES_FREQ_DOMAIN_GPU ? "Graphics" : p.type == ZES_FREQ_DOMAIN_MEMORY ? "Memory" : "Media";
      clocks[name] = std::max(clocks[name], static_cast<unsigned>(p.max));
    }
  }
  for (const auto& [name, mhz] : clocks)
    lines.push_back(" Max " + name + " Clock: " + std::to_string(mhz) + " MHz");
  GpuSensors limits;
  readLimits(*d, limits);
  if (limits.powerLimitWatts) {
    std::ostringstream watts;
    watts << " Power limit: " << *limits.powerLimitWatts << " W";
    lines.push_back(watts.str());
  }
  if (limits.powerMaxLimitWatts) {
    std::ostringstream watts;
    watts << " Max configurable power limit: " << *limits.powerMaxLimitWatts << " W";
    lines.push_back(watts.str());
  }
  if (d->api.MemoryGetProperties) {
    for (auto h : d->memory) {
      auto p = structure<zes_mem_properties_t>(ZES_STRUCTURE_TYPE_MEM_PROPERTIES);
      if (d->api.MemoryGetProperties(h, &p) != ZE_RESULT_SUCCESS || p.location != ZES_MEM_LOC_DEVICE) continue;
      constexpr const char* types[] = {"HBM", "DDR", "DDR3", "DDR4", "DDR5", "LPDDR", "LPDDR3",
                                       "LPDDR4", "LPDDR5", "SRAM", "L1", "L3", "GRF", "SLM",
                                       "GDDR4", "GDDR5", "GDDR5X", "GDDR6", "GDDR6X", "GDDR7",
                                       "LPDDR5X", "HBM2", "DDR2", "HBM2E", "HBM3", "HBM3E", "HBM4", "LPDDR6"};
      if (static_cast<unsigned>(p.type) < std::size(types))
        lines.push_back(" Memory type: " + std::string(types[p.type]));
      if (p.busWidth > 0) lines.push_back(" Memory bus: " + std::to_string(p.busWidth) + "-bit");
      if (p.numChannels > 0) lines.push_back(" Memory channels: " + std::to_string(p.numChannels));
      break;
    }
  }
}

}  // namespace aiz

#else
namespace aiz {
void configureIntelEuProfiling(bool) {}
void fillIntelSysman(const std::string&, LinuxGpuTelemetry&, IntelGpuSampler&, IntelReadOptions) {}
std::string intelDeviceName(const std::string&) { return {}; }
void appendIntelSpecs(std::vector<std::string>&, const std::string&) {}
std::optional<IntelLevelZeroMemory> readIntelLevelZeroMemoryForPci(const std::string&) { return {}; }
IntelLevelZeroPcieReading readIntelLevelZeroPcieForPci(const std::string&) { return {}; }
}  // namespace aiz
#endif
