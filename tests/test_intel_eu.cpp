// SPDX-License-Identifier: MIT
#include "test_framework.h"
#include "../src/aiz/metrics/intel_gpu.h"

#if defined(AI_Z_HAS_LEVEL_ZERO_SYSMAN) && INTPTR_MAX == INT64_MAX
#include "../third_party/level_zero/zet_api.h"
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
using namespace aiz;

// Simulate two adapters in different PCI domains, with two profiling tiles on
// the second. Exercise the same function pointer signatures as the real loader.
struct Metrics : platform::DynamicLibrary {
  static inline bool legacy, denySecond, badUnit, noData, partial;
  static inline unsigned closed, deactivated, destroyed, reads;
  static inline std::string missing;

  Metrics() {
    legacy = denySecond = badUnit = noData = partial = false;
    closed = deactivated = destroyed = reads = 0;
    missing.clear();
  }

  template<class T>
  static T handle(uintptr_t id) { return reinterpret_cast<T>(id); }

  bool isValid() const override { return true; }
  void* getSymbol(const char* symbol) override {
    const std::string_view name(symbol);
    if (name == missing) return nullptr;
#define ENTRY(fn, ...) if (name == #fn) return reinterpret_cast<void*>(static_cast<decltype(&::fn)>(__VA_ARGS__))
    ENTRY(zeInit, [](ze_init_flags_t) { return ZE_RESULT_SUCCESS; });
    ENTRY(zeDriverGet, [](uint32_t* n, ze_driver_handle_t* out) {
      *n = 1;
      if (out) *out = handle<ze_driver_handle_t>(1);
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zeDeviceGet, [](ze_driver_handle_t, uint32_t* n, ze_device_handle_t* out) {
      *n = 2;
      if (out) {
        out[0] = handle<ze_device_handle_t>(1);
        out[1] = handle<ze_device_handle_t>(2);
      }
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zeDeviceGetProperties, [](ze_device_handle_t, ze_device_properties_t* p) {
      p->vendorId = 0x8086;
      p->type = ZE_DEVICE_TYPE_GPU;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zeDevicePciGetPropertiesExt, [](ze_device_handle_t h, ze_pci_ext_properties_t* p) {
      p->address = {h == handle<ze_device_handle_t>(1) ? 0u : 1u, 0xab, 2, 1};
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zeDeviceGetSubDevices, [](ze_device_handle_t h, uint32_t* n, ze_device_handle_t* out) {
      if (h != handle<ze_device_handle_t>(2)) return ZE_RESULT_ERROR_INSUFFICIENT_PERMISSIONS;
      *n = legacy ? 0 : 2;
      if (out) {
        out[0] = handle<ze_device_handle_t>(3);
        out[1] = handle<ze_device_handle_t>(4);
      }
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zeContextCreate, [](ze_driver_handle_t, const ze_context_desc_t*, ze_context_handle_t* out) {
      *out = handle<ze_context_handle_t>(1);
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zeContextDestroy, [](ze_context_handle_t) {
      ++destroyed;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetMetricGroupGet, [](ze_device_handle_t, uint32_t* n, zet_metric_group_handle_t* out) {
      *n = 2;
      if (out) {
        out[0] = handle<zet_metric_group_handle_t>(1);
        out[1] = handle<zet_metric_group_handle_t>(2);
      }
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetMetricGroupGetProperties, [](zet_metric_group_handle_t h, zet_metric_group_properties_t* p) {
      p->samplingType = h == handle<zet_metric_group_handle_t>(1) ? 1 : ZET_METRIC_GROUP_SAMPLING_TYPE_FLAG_TIME_BASED;
      p->metricCount = 4;
      std::strcpy(p->name, legacy ? "RenderBasic" : "ComputeBasic");
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetMetricGet, [](zet_metric_group_handle_t h, uint32_t* n, zet_metric_handle_t* out) {
      if (h != handle<zet_metric_group_handle_t>(2)) return ZE_RESULT_ERROR_INSUFFICIENT_PERMISSIONS;
      *n = 4;
      if (out) for (unsigned i = 0; i < *n; ++i) out[i] = handle<zet_metric_handle_t>(i + 1);
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetMetricGetProperties, [](zet_metric_handle_t h, zet_metric_properties_t* p) {
      const auto i = reinterpret_cast<uintptr_t>(h) - 1;
      const char* names[] = {"GpuTime", legacy ? "EuStall" : "XVE_STALL", legacy ? "EuIdle" : "XVE_STALL_OTHER",
                             legacy ? "EuActive" : "XVE_ACTIVE"};
      std::strcpy(p->name, names[i]);
      std::strcpy(p->resultUnits, i == 0 ? "ns" : badUnit ? "events" : legacy ? "%" : "percent");
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetContextActivateMetricGroups, [](ze_context_handle_t, ze_device_handle_t, uint32_t n,
                                            zet_metric_group_handle_t*) {
      if (!n) ++deactivated;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetMetricStreamerOpen, [](ze_context_handle_t, ze_device_handle_t h, zet_metric_group_handle_t,
                                   zet_metric_streamer_desc_t*, ze_event_handle_t, zet_metric_streamer_handle_t* out) {
      if (denySecond && h == handle<ze_device_handle_t>(4)) return ZE_RESULT_ERROR_INSUFFICIENT_PERMISSIONS;
      *out = reinterpret_cast<zet_metric_streamer_handle_t>(h);
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetMetricStreamerClose, [](zet_metric_streamer_handle_t) {
      ++closed;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetMetricStreamerReadData, [](zet_metric_streamer_handle_t h, uint32_t, size_t* size, uint8_t* data) {
      ++reads;
      *data = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(h));
      *size = noData && *data == 3 ? 0 : 1;
      return ZE_RESULT_SUCCESS;
    });
    ENTRY(zetMetricGroupCalculateMetricValues, [](zet_metric_group_handle_t, zet_metric_group_calculation_type_t,
                                                 size_t, const uint8_t* data, uint32_t* n, zet_typed_value_t* out) {
      *n = partial ? 5 : 12;
      if (out && !partial) {
        for (unsigned i = 0; i < 3; ++i) {
          out[4*i].type = ZET_VALUE_TYPE_UINT64;
          out[4*i].value.ui64 = i == 0 ? 100 : 300;
          out[4*i+1].type = ZET_VALUE_TYPE_FLOAT32;
          out[4*i+1].value.fp32 = 12.5f;
          out[4*i+2].type = ZET_VALUE_TYPE_FLOAT32;
          out[4*i+2].value.fp32 = 86.75f;
          out[4*i+3].type = ZET_VALUE_TYPE_FLOAT64;
          out[4*i+3].value.fp64 = i == 2 ? std::numeric_limits<double>::quiet_NaN()
              : legacy ? 0.5 : *data == 3 && i == 1 ? 80 : 0;
        }
      }
      return ZE_RESULT_SUCCESS;
    });
#undef ENTRY
    return nullptr;
  }
};
}  // namespace

TEST_CASE("Level Zero weights XVE reports by GPU time and reads every tile on the selected adapter") {
  auto loader = std::make_shared<Metrics>();
  REQUIRE(!openIntelEuStream(loader, "0001:ab:02.0"));
  auto stream = openIntelEuStream(loader, "00000001:AB:02.1");
  REQUIRE(stream);
  GpuSensors t;
  Metrics::noData = true;
  REQUIRE(!stream->read(t));
  REQUIRE(Metrics::reads == 2);
  REQUIRE(!t.euActivePct);
  Metrics::noData = false;
  Metrics::partial = true;
  REQUIRE(!stream->read(t));
  Metrics::partial = false;
  REQUIRE(stream->read(t));
  REQUIRE(t.euActivePct == 30);
  REQUIRE(t.euStallPct == 12.5);
  REQUIRE(t.euIdlePct == 57.5);
  stream.reset();
  REQUIRE(Metrics::closed == 2);
  REQUIRE(Metrics::deactivated == 2);
  REQUIRE(Metrics::destroyed == 1);
}

TEST_CASE("Level Zero accepts legacy EU percentages and a directly reported idle value") {
  auto loader = std::make_shared<Metrics>();
  Metrics::legacy = true;
  auto stream = openIntelEuStream(loader, "0001:ab:02.1");
  REQUIRE(stream);
  GpuSensors t;
  REQUIRE(stream->read(t));
  REQUIRE(t.euActivePct == 0.5);
  REQUIRE(t.euStallPct == 12.5);
  REQUIRE(t.euIdlePct == 86.75);
}

TEST_CASE("Level Zero EU stream cleans up incomplete activation, unavailable symbols and incompatible groups") {
  auto loader = std::make_shared<Metrics>();
  Metrics::missing = "zetMetricStreamerReadData";
  REQUIRE(!openIntelEuStream(loader, "0001:ab:02.1"));
  REQUIRE(Metrics::destroyed == 0);
  Metrics::missing.clear();
  Metrics::badUnit = true;
  REQUIRE(!openIntelEuStream(loader, "0001:ab:02.1"));
  REQUIRE(Metrics::destroyed == 1);
  Metrics::badUnit = false;
  Metrics::denySecond = true;
  REQUIRE(!openIntelEuStream(loader, "0001:ab:02.1"));
  REQUIRE(Metrics::closed == 1);
  REQUIRE(Metrics::deactivated == 2);
  REQUIRE(Metrics::destroyed == 2);
}

TEST_CASE("Intel reader primes once and releases the EU streams when deselected") {
  struct MetricsEnv {
    std::string previous;
    static void set(const std::string& value) {
#if defined(AI_Z_PLATFORM_WINDOWS)
      _putenv_s("ZET_ENABLE_METRICS", value.c_str());
#else
      if (value.empty()) unsetenv("ZET_ENABLE_METRICS");
      else setenv("ZET_ENABLE_METRICS", value.c_str(), 1);
#endif
    }
    MetricsEnv() {
      if (auto* old = std::getenv("ZET_ENABLE_METRICS")) previous = old;
      set("0");
    }
    ~MetricsEnv() { set(previous); }
  } env;
  IntelSysman api(std::make_unique<Metrics>());
  IntelGpuSampler sampler;
  const auto read = [&](bool eu) {
    LinuxGpuTelemetry t;
    api.read("0001:ab:02.1", t, sampler, {.eu = eu});
    return t;
  };
  configureIntelEuProfiling(true);  // An explicit 0 wins over the config.
  REQUIRE(!read(true).euActivePct);
  REQUIRE(!sampler.primed());
  env.set("");
  configureIntelEuProfiling(false);
  REQUIRE(!std::getenv("ZET_ENABLE_METRICS"));
  configureIntelEuProfiling(true);
  REQUIRE(std::getenv("ZET_ENABLE_METRICS"));
  configureIntelEuProfiling(false);  // Preserve an explicit 1, too.
  REQUIRE(!read(false).euActivePct);
  REQUIRE(!sampler.primed());
  REQUIRE(!read(true).euActivePct);
  REQUIRE(sampler.primed());
  REQUIRE(read(true).euActivePct == 30);
  REQUIRE(read(true).euIdlePct == 57.5);
  REQUIRE(!read(false).euStallPct);
  REQUIRE(!sampler.primed());
  REQUIRE(Metrics::reads == 4);
  REQUIRE(Metrics::closed == 2);
  REQUIRE(Metrics::destroyed == 1);
}
#endif
