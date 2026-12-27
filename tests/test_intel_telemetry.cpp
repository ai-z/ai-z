#include "test_framework.h"
#include "../src/aiz/metrics/intel_gpu.h"

#include <algorithm>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <fstream>

#if defined(AI_Z_HAS_LEVEL_ZERO_SYSMAN) && INTPTR_MAX == INT64_MAX
#include "../third_party/level_zero/zes_api.h"

namespace {
using namespace aiz;
constexpr auto base = 1ULL << 56;

// Simulate a partial loader with independent counter clocks. Device order
// intentionally disagrees with PCI order. No GPU or installed loader is needed.
struct Loader : platform::DynamicLibrary {
  static inline std::uint64_t tick;
  static inline bool denied;
  static inline bool peak;
  static inline bool reset;

  template<class H>
  static H handle(unsigned id) { return reinterpret_cast<H>(static_cast<std::uintptr_t>(id)); }

  template<class H, unsigned start, unsigned size>
  static ze_result_t enumerate(zes_device_handle_t, uint32_t* count, H* out) {
    *count = size;
    if (out) for (unsigned i = 0; i < size; ++i) out[i] = handle<H>(start + i);
    return ZE_RESULT_SUCCESS;
  }

  bool isValid() const override { return true; }
  void* getSymbol(const char* symbol) override {
    const std::string_view name(symbol);
#define ENTRY(fn, ...) if (name == #fn) return reinterpret_cast<void*>(static_cast<decltype(&::fn)>(__VA_ARGS__))
    ENTRY(zesInit, [](zes_init_flags_t) { return ZE_RESULT_SUCCESS; });
    ENTRY(zesDriverGet, [](uint32_t* n, zes_driver_handle_t* out) {
      *n = 1;
      if (out) *out = handle<zes_driver_handle_t>(1);
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceGet, [](zes_driver_handle_t, uint32_t* n, zes_device_handle_t* out) {
      *n = 2;
      if (out) {
        out[0] = handle<zes_device_handle_t>(2);
        out[1] = handle<zes_device_handle_t>(1);
      }
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceGetProperties, [](zes_device_handle_t, zes_device_properties_t* p) {
      std::strcpy(p->modelName, "Intel test card");
      p->numSubdevices = 2;
      p->core.numSlices = 4;
      p->core.numSubslicesPerSlice = 8;
      p->core.numEUsPerSubslice = 16;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceGetEccState, [](zes_device_handle_t, zes_device_ecc_properties_t* p) {
      p->currentState = ZES_DEVICE_ECC_STATE_DISABLED;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceGetHealthStatusExt, [](zes_device_handle_t, zes_device_health_status_ext_t* p) {
      *p = ZES_DEVICE_HEALTH_STATUS_EXT_WARNING;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDevicePciGetProperties, [](zes_device_handle_t dev, zes_pci_properties_t* p) {
      p->address = {dev == handle<zes_device_handle_t>(1) ? 1u : 0u, 0xab, 2, 1};
      p->haveBandwidthCounters = true;
      p->haveReplayCounters = p->address.domain == 1;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDevicePciGetStats, [](zes_device_handle_t, zes_pci_stats_t* stats) {
      if (denied) return ZE_RESULT_ERROR_INSUFFICIENT_PERMISSIONS;
      stats->rxCounter = base + tick * 1024 * 1024;
      stats->txCounter = base;
      stats->timestamp = tick * 1000000;
      stats->speed = {4, 8, -1};
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceEnumEngineGroups, enumerate<zes_engine_handle_t, 10, 3>);
    ENTRY(zesEngineGetProperties, [](zes_engine_handle_t h, zes_engine_properties_t* p) {
      p->type = h == handle<zes_engine_handle_t>(10) ? ZES_ENGINE_GROUP_MEDIA_ALL : ZES_ENGINE_GROUP_COMPUTE_SINGLE;
      p->onSubdevice = true;
      p->subdeviceId = 2;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesEngineGetActivity, [](zes_engine_handle_t h, zes_engine_stats_t* s) {
      if (denied) return ZE_RESULT_ERROR_INSUFFICIENT_PERMISSIONS;
      s->activeTime = reset ? 1 : base + (h == handle<zes_engine_handle_t>(12) ? 75 : 0) * tick;
      s->timestamp = 100 * tick;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceEnumMemoryModules, enumerate<zes_mem_handle_t, 20, 2>);
    ENTRY(zesMemoryGetProperties, [](zes_mem_handle_t h, zes_mem_properties_t* p) {
      p->location = h == handle<zes_mem_handle_t>(20) ? ZES_MEM_LOC_DEVICE : ZES_MEM_LOC_SYSTEM;
      p->type = ZES_MEM_TYPE_HBM2;
      p->busWidth = 256;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesMemoryGetState, [](zes_mem_handle_t, zes_mem_state_t* p) {
      p->size = 4ULL << 30;
      p->free = 3ULL << 30;
      if (p->pNext && tick > 1) {
        auto* pages = static_cast<zes_mem_page_offline_state_exp_t*>(const_cast<void*>(p->pNext));
        pages->memoryPageOffline = 0;
      }
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesMemoryGetBandwidth, [](zes_mem_handle_t h, zes_mem_bandwidth_t* s) {
      if (denied) return ZE_RESULT_ERROR_INSUFFICIENT_PERMISSIONS;
      const bool second = h == handle<zes_mem_handle_t>(21);
      s->timestamp = (second ? 500 : 1000) * tick;
      s->readCounter = reset ? 1 : base + s->timestamp * (second ? 1 : 4);
      s->writeCounter = base;
      s->maxBandwidth = peak ? 10'000'000 : 0;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceEnumPowerDomains, enumerate<zes_pwr_handle_t, 30, 2>);
    ENTRY(zesPowerGetProperties, [](zes_pwr_handle_t, zes_power_properties_t* p) {
      if (p->pNext) static_cast<zes_power_ext_properties_t*>(p->pNext)->domain = ZES_POWER_DOMAIN_PACKAGE;
      p->maxLimit = 150000;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceGetCardPowerDomain, [](zes_device_handle_t, zes_pwr_handle_t* out) {
      *out = handle<zes_pwr_handle_t>(30);
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesPowerGetEnergyCounter, [](zes_pwr_handle_t h, zes_power_energy_counter_t* s) {
      s->timestamp = tick * 1000;
      s->energy = reset ? 1 : (h == handle<zes_pwr_handle_t>(30) ? 12345 : 7500) * tick;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesPowerGetLimitsExt, [](zes_pwr_handle_t, uint32_t* n, zes_power_limit_ext_desc_t* out) {
      *n = 2;
      if (out) {
        out[0].limit = 250000;
        out[0].limitUnit = ZES_LIMIT_UNIT_CURRENT;
        out[0].level = ZES_POWER_LEVEL_PEAK;
        out[0].enabled = true;
        out[1].limit = 125500;
        out[1].limitUnit = ZES_LIMIT_UNIT_POWER;
        out[1].level = ZES_POWER_LEVEL_SUSTAINED;
        out[1].enabled = true;
      }
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceEnumFrequencyDomains, enumerate<zes_freq_handle_t, 40, 2>);
    ENTRY(zesFrequencyGetProperties, [](zes_freq_handle_t h, zes_freq_properties_t* p) {
      p->type = h == handle<zes_freq_handle_t>(40) ? ZES_FREQ_DOMAIN_GPU : ZES_FREQ_DOMAIN_MEMORY;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesFrequencyGetState, [](zes_freq_handle_t h, zes_freq_state_t* p) {
      const bool gpu = h == handle<zes_freq_handle_t>(40);
      p->actual = gpu ? 1600 : -1;
      p->currentVoltage = gpu ? -1 : 1.125;
      p->throttleReasons = tick == 1 ? 0 : 9;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceEnumTemperatureSensors, enumerate<zes_temp_handle_t, 70, 3>);
    ENTRY(zesTemperatureGetProperties, [](zes_temp_handle_t h, zes_temp_properties_t* p) {
      p->type = h == handle<zes_temp_handle_t>(70) ? ZES_TEMP_SENSORS_MEMORY : ZES_TEMP_SENSORS_GPU;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesTemperatureGetState, [](zes_temp_handle_t h, double* c) {
      *c = h == handle<zes_temp_handle_t>(72) ? 68.5 : 50;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceEnumFans, enumerate<zes_fan_handle_t, 80, 1>);
    ENTRY(zesFanGetState, [](zes_fan_handle_t, zes_fan_speed_units_t unit, int32_t* speed) {
      *speed = unit == ZES_FAN_SPEED_UNITS_RPM ? 0 : -1;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceEnumRasErrorSets, enumerate<zes_ras_handle_t, 50, 2>);
    ENTRY(zesRasGetProperties, [](zes_ras_handle_t h, zes_ras_properties_t* p) {
      p->type = h == handle<zes_ras_handle_t>(50) ? ZES_RAS_ERROR_TYPE_CORRECTABLE : ZES_RAS_ERROR_TYPE_UNCORRECTABLE;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesRasGetStateExp, [](zes_ras_handle_t h, uint32_t* n, zes_ras_state_exp_t* out) {
      if (h == handle<zes_ras_handle_t>(51)) {
        *n = 1;
        if (out) out[0] = {ZES_RAS_ERROR_CATEGORY_EXP_CACHE_ERRORS, 3};
        return ZE_RESULT_SUCCESS;
      }
      *n = 2;
      if (out) {
        out[0] = {ZES_RAS_ERROR_CATEGORY_EXP_CACHE_ERRORS, base + 1};
        out[1] = {ZES_RAS_ERROR_CATEGORY_EXP_MEMORY_ERRORS, 0};
      }
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zesDeviceEnumFabricPorts, enumerate<zes_fabric_port_handle_t, 60, 1>);
    ENTRY(zesFabricPortGetThroughput, [](zes_fabric_port_handle_t, zes_fabric_port_throughput_t* s) {
      s->timestamp = 1000 * tick;
      s->rxCounter = base + 1250 * tick;
      s->txCounter = base + 3000 * tick;
      return ZE_RESULT_SUCCESS;
    });
#undef ENTRY
    return nullptr;
  }
};
}  // namespace

TEST_CASE("Sysman samples Intel devices by full PCI address and reports only supported fields") {
  IntelSysman api(std::make_unique<Loader>());
  IntelGpuSampler first, second;
  Loader::denied = Loader::reset = false;
  Loader::peak = true;
  Loader::tick = 1;
  const auto read = [&](IntelGpuSampler& sampler, const char* pci = "0001:ab:02.1") {
    LinuxGpuTelemetry t;
    api.read(pci, t, sampler);
    return t;
  };
  REQUIRE(read(first, "0001:ab:02.0").source.empty());
  const auto initial = read(first);
  REQUIRE(initial.source == "level-zero");
  REQUIRE(initial.name == "Intel test card");
  REQUIRE(initial.tempC == 68.5);
  REQUIRE(initial.memoryTempC == 50);
  REQUIRE(initial.fanRpm == 0);
  REQUIRE(!initial.fanPct);
  std::vector<std::string> specs;
  api.appendSpecs(specs, "0001:ab:02.1");
  REQUIRE(std::ranges::find(specs, " Execution units: 512") != specs.end());
  REQUIRE(std::ranges::find(specs, " Memory type: HBM2") != specs.end());
  REQUIRE(std::ranges::find(specs, " Power limit: 125.5 W") != specs.end());
  REQUIRE(initial.energyMilliJoules == 12);
  REQUIRE(initial.eccEnabled == false);
  REQUIRE(initial.deviceHealth == "warning");
  REQUIRE(!initial.offlineMemoryPages);
  REQUIRE(initial.powerLimitWatts == 125.5);
  REQUIRE(initial.powerMaxLimitWatts == 150);
  REQUIRE(!initial.powerPeakWatts);
  REQUIRE(!initial.watts);
  REQUIRE(!initial.utilPct);
  REQUIRE(!initial.memoryReadMBps);
  REQUIRE(initial.throttled == false);
  REQUIRE(initial.throttleReason == "none");
  REQUIRE(initial.gpuClockMHz == 1600);
  REQUIRE(!initial.voltageMv);
  REQUIRE(initial.memVoltageMv == 1125);
  REQUIRE(!initial.memClockMHz);
  REQUIRE(initial.eccCorrectable == 0);
  REQUIRE(!initial.eccUncorrectable);
  REQUIRE(initial.rasErrors.at("cache_correctable") == base + 1);
  REQUIRE(initial.rasErrors.at("cache_total") == base + 4);
  REQUIRE(!initial.rasErrors.contains("non_compute_total"));
  REQUIRE(initial.pcieReplayCount == 0);
  REQUIRE(initial.pcieLinkGen == 4);
  REQUIRE(initial.pcieLinkWidth == 8);
  ++Loader::tick;
  const auto other = read(second, "0000:ab:02.1");
  REQUIRE(!other.pcieReplayCount);
  REQUIRE(!other.computeUtilPct);
  REQUIRE(!other.watts);
  const auto next = read(first);
  REQUIRE(next.watts == 12.345);
  REQUIRE(next.throttleReason == "PL1+thermal");
  REQUIRE(next.computeUtilPct == 75);
  REQUIRE(next.utilPct == 75);
  REQUIRE(next.videoActivityPct == 0);
  REQUIRE(!next.encoderUtilPct);
  REQUIRE(next.engineUtilPct.at("tile_2_compute_1") == 0);
  REQUIRE(next.engineUtilPct.at("tile_2_compute_2") == 75);
  REQUIRE(next.memoryReadMBps == 5);
  REQUIRE(next.memoryWriteMBps == 0);
  REQUIRE(next.memoryBandwidthPct == 25);
  REQUIRE(!next.memActivityPct);
  REQUIRE(next.vramUsedGiB == 1);
  REQUIRE(next.vramTotalGiB == 4);
  REQUIRE(next.vramFreeGiB() == 3);
  REQUIRE(next.offlineMemoryPages == 0);
  REQUIRE(next.packagePowerWatts == 7.5);
  REQUIRE(next.packageEnergyMilliJoules == 15);
  REQUIRE(next.xeLinkRxMBps == 1.25);
  REQUIRE(next.xeLinkTxMBps == 3);
  REQUIRE(next.pcieRxMBps == 1);
  REQUIRE(next.pcieTxMBps == 0);
  REQUIRE(!read(first).utilPct);  // Same timestamp.
  Loader::denied = true;
  ++Loader::tick;
  const auto denied = read(first);
  REQUIRE(!denied.memoryReadMBps);
  REQUIRE(denied.pciePermissionDenied);
  REQUIRE(denied.gpuClockMHz == 1600);
  Loader::denied = false;
  Loader::peak = false;
  ++Loader::tick;
  const auto priming = read(first);
  REQUIRE(!priming.utilPct);
  REQUIRE(!priming.memoryReadMBps);
  REQUIRE(!priming.pcieTxMBps);
  ++Loader::tick;
  const auto resumed = read(first);
  REQUIRE(resumed.computeUtilPct == 75);
  REQUIRE(resumed.memoryReadMBps == 5);
  REQUIRE(!resumed.memoryBandwidthPct);
  Loader::reset = true;
  ++Loader::tick;
  const auto reset = read(first);
  REQUIRE(!reset.watts);
  REQUIRE(!reset.memoryWriteMBps);
  REQUIRE(!reset.computeUtilPct);
}
#endif

TEST_CASE("Intel xe and i915 sysfs retain independent partial and idle readings without Sysman") {
  namespace fs = std::filesystem;
  const auto path = fs::temp_directory_path() /
      ("ai-z-intel-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  REQUIRE(fs::create_directory(path));
  const auto write = [&](const char* name, const char* value) {
    fs::create_directories((path / name).parent_path());
    std::ofstream(path / name) << value;
  };
  aiz::LinuxGpuDevice d;
  d.driver = "xe";
  d.vendor = aiz::GpuVendor::Intel;
  d.sysfsDevicePath = path.string();
  write("tile0/gt0/freq0/act_freq", "0");
  fs::create_directories(path / "tile0/gt1/engines/vcs");
  write("tile0/gt1/freq0/act_freq", "850");
  write("tile0/gt0/freq0/throttle/status", "0");
  write("current_link_speed", "16.0 GT/s PCIe");
  write("current_link_width", "8");
  write("hwmon/hwmon0/temp1_label", "vram");
  write("hwmon/hwmon0/temp1_input", "44000");
  write("hwmon/hwmon0/energy1_label", "pkg");
  write("hwmon/hwmon0/energy1_input", "7654321");
  write("hwmon/hwmon0/energy2_label", "card");
  write("hwmon/hwmon0/energy2_input", "0");
  write("hwmon/hwmon0/fan1_input", "0");
  write("hwmon/hwmon0/in0_input", "-1");
  const auto t = aiz::readLinuxGpuTelemetry({d}, 0);
  REQUIRE(t);
  REQUIRE(t->gpuClockMHz == 0);
  REQUIRE(t->videoClockMHz == 850);
  REQUIRE(t->throttled == false);
  REQUIRE(t->throttleReason == "none");
  write("tile0/gt0/freq0/throttle/status", "1");
  write("tile0/gt0/freq0/throttle/reason_pl1", "1");
  write("tile0/gt0/freq0/throttle/reason_thermal", "1");
  const auto hot = aiz::readLinuxGpuTelemetry({d}, 0);
  REQUIRE(hot);
  REQUIRE(hot->throttled == true);
  REQUIRE(hot->throttleReason == "PL1+thermal");
  REQUIRE(t->pcieLinkGen == 4);
  REQUIRE(t->pcieLinkWidth == 8);
  REQUIRE(!t->tempC);
  REQUIRE(t->memoryTempC == 44);
  REQUIRE(t->packageEnergyMilliJoules == 7654);
  REQUIRE(t->energyMilliJoules == 0);
  REQUIRE(t->powerAverageWatts == 0);
  REQUIRE(t->fanRpm == 0);
  REQUIRE(!t->voltageMv);
  d.driver = "i915";
  d.drmCard = "card3";
  write("drm/card3/gt/gt0/rps_act_freq_mhz", "1750");
  write("gt_busy_percent", "0");
  write("drm/card3/gt/gt0/throttle_reason_status", "0");
  const auto i915 = aiz::readLinuxGpuTelemetry({d}, 0);
  REQUIRE(i915);
  REQUIRE(i915->gpuClockMHz == 1750);
  REQUIRE(i915->utilPct == 0);
  REQUIRE(i915->throttled == false);
  REQUIRE(i915->throttleReason == "none");
  write("drm/card3/gt/gt1/throttle_reason_status", "1");
  write("drm/card3/gt/gt1/throttle_reason_pl2", "1");
  write("drm/card3/gt/gt1/throttle_reason_prochot", "1");
  const auto limited = aiz::readLinuxGpuTelemetry({d}, 0);
  REQUIRE(limited);
  REQUIRE(limited->throttled == true);
  REQUIRE(limited->throttleReason == "PL2+prochot");
  fs::remove_all(path);
}

TEST_CASE("Intel DRM fallback matches PCI, deduplicates clients and normalizes engine capacity") {
  namespace fs = std::filesystem;
  using namespace std::chrono;
  const auto start = steady_clock::now();
  const auto proc = fs::temp_directory_path() / ("aiz-fdinfo-" + std::to_string(start.time_since_epoch().count()));
  REQUIRE(fs::create_directory(proc));
  auto client = [&](int pid, int id, int busy, int total, const char* slot = "0000:01:00.0") {
    const auto dir = proc / std::to_string(pid);
    fs::create_directories(dir / "fdinfo");
    if (fs::create_directories(dir / "fd")) fs::create_symlink("/dev/dri/renderD128", dir / "fd/3");
    std::ofstream(dir / "fdinfo/3") << "drm-driver: xe\ndrm-pdev: " << slot << "\ndrm-client-id: " << id
        << "\ndrm-cycles-vcs: " << busy << "\ndrm-total-cycles-vcs: " << total
        << "\ndrm-engine-capacity-vcs: 2\ndrm-cycles-bcs: 0\ndrm-total-cycles-bcs: " << total
        << "\ndrm-cycles-ccs: 42\n";
  };
  aiz::IntelGpuSampler::Drm sampler;
  const auto read = [&](int n) {
    aiz::GpuSensors t;
    sampler.read("0000:01:00.0", t, start + seconds(n), proc);
    return t;
  };
  client(11, 1, 100, 200);
  client(12, 1, 100, 200);
  client(13, 2, 0, 200);
  client(14, 3, 0, 200, "0001:01:00.0");
  REQUIRE(read(0).engineUtilPct.empty());
  client(11, 1, 125, 300);
  client(12, 1, 125, 300);
  client(13, 2, 50, 300);
  client(14, 3, 100, 300, "0001:01:00.0");
  const auto next = read(1);
  REQUIRE(next.videoActivityPct == 37.5);
  REQUIRE(next.copyUtilPct == 0);
  REQUIRE(next.clientBusyPct == 37.5);
  REQUIRE(!next.utilPct);
  REQUIRE(!next.computeUtilPct);
  REQUIRE(!next.encoderUtilPct);
  REQUIRE(!next.decoderUtilPct);
  client(11, 1, 10, 400);
  client(12, 1, 10, 400);
  client(13, 2, 50, 300);
  REQUIRE(!read(2).videoActivityPct);
  const auto render = [&](int ns) {
    std::ofstream(proc / "11/fdinfo/3") << "drm-driver: i915\ndrm-pdev: 0000:01:00.0\ndrm-client-id: 4\n"
        << "drm-engine-render: " << ns << " ns\n";
  };
  render(0);
  REQUIRE(!read(3).clientBusyPct);
  render(250000000);
  const auto active = read(4);
  REQUIRE(active.renderUtilPct == 25);
  REQUIRE(active.clientBusyPct == 25);
  REQUIRE(!active.utilPct);
  REQUIRE(read(5).clientBusyPct == 0);
  fs::remove_all(proc / "11");
  REQUIRE(!read(6).clientBusyPct);
  fs::remove_all(proc);
}
