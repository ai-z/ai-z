#include "test_framework.h"
#include "../src/aiz/metrics/nvidia_counters.h"

namespace {
using namespace aiz::nvml;

TEST_CASE("NVML process utilization uses the newest reading for each PID and preserves idle time") {
  const ProcessUtilizationSample samples[] = {
      {11, 3, 0, 0, 0, 0}, {12, 1, 30, 0, 0, 0}, {11, 2, 80, 0, 0, 0},
      {12, 2, 75, 0, 0, 0}, {13, 3, ~0u, 0, 0, 0}, {13, 1, 35, 0, 0, 0},
  };
  const auto readings = latestProcessUtilization(samples);
  REQUIRE(readings.size() == 2);
  REQUIRE(readings.at(11) == 0);
  REQUIRE(readings.at(12) == 75);
}

TEST_CASE("NVML reads a mixed field batch without losing zeros or 64-bit counter precision") {
  CounterApi api;
  api.fields = [](Device, int count, FieldValue* fields) {
    for (int i = 0; i < count; ++i) {
      auto& f = fields[i];
      REQUIRE(f.scopeId == 0);
      f.valueType = 3;  // NVML_VALUE_TYPE_UNSIGNED_LONG_LONG
      switch (f.fieldId) {
        case 74: f.value.ull = 103948119200ULL; break;
        case 75: f.value.ull = 0; break;
        case 83: f.value.ull = 9007199254740993ULL; break;
        case 94: f.valueType = 1; f.value.ui = 0; break;
        case 185: f.valueType = 1; f.value.ui = 34133; break;
        case 186: f.status = 3; break;  // NVML_ERROR_NOT_SUPPORTED
        case 190: f.valueType = 1; f.value.ui = 165000; break;
        case 269: f.value.ull = 73; break;
        case 270: f.value.ull = 5; break;
        case 271: f.valueType = 99; break;
        default: f.status = 3;
      }
    }
    return 0;
  };
  // A measured zero must suppress the older direct query.
  api.pcieReplays = [](Device, unsigned* out) { *out = 42; return 0; };
  const auto values = readCounters(nullptr, api);
  REQUIRE(values.powerCapNs == 103948119200ULL);
  REQUIRE(values.thermalThrottleNs == 0);
  REQUIRE(values.swThermalSlowdownNs == 73);
  REQUIRE(values.hwThermalSlowdownNs == 5);
  REQUIRE(!values.hwPowerBrakeNs);
  REQUIRE(values.energyMilliJoules == 9007199254740993ULL);
  REQUIRE(values.pcieReplayCount == 0);
  REQUIRE(values.powerAverageWatts == 34.133);
  REQUIRE(!values.powerInstantWatts);
  REQUIRE(values.powerLimitWatts == 165.0);
  REQUIRE(!values.fanPct);
  REQUIRE(!values.throttled);
}

TEST_CASE("NVML keeps individual device queries when the field API fails or is missing") {
  CounterApi api;
  api.powerLimit = [](Device, unsigned* v) { *v = 125500; return 0; };
  api.energy = [](Device, unsigned long long* v) { *v = 0; return 0; };
  api.pcieReplays = [](Device, unsigned* v) { *v = 2122; return 0; };
  api.jpeg = [](Device, unsigned* v, unsigned*) { *v = 0; return 0; };
  api.ofa = [](Device, unsigned* v, unsigned*) { *v = 7; return 0; };
  api.clock = [](Device, unsigned domain, unsigned* v) { *v = 2115; return domain == 3 ? 0 : 3; };
  api.fanSpeed = [](Device, unsigned* v) { *v = 40; return 0; };
  api.fanRpm = [](Device, FanSpeed* fan) {
    REQUIRE(fan->version == (12u | (1u << 24)));
    REQUIRE(fan->fan == 0);
    fan->rpm = 1500;
    return 0;
  };
  api.bar1 = [](Device, Bar1Memory* bar) { *bar = {8192, 6144, 2048}; return 0; };
  for (int pass = 0; pass < 2; ++pass) {
    const auto values = readCounters(nullptr, api);
    REQUIRE(values.powerLimitWatts == 125.5);
    REQUIRE(!values.powerAverageWatts);
    REQUIRE(!values.powerCapNs);
    REQUIRE(values.energyMilliJoules == 0);
    REQUIRE(values.pcieReplayCount == 2122);
    REQUIRE(values.jpegUtilPct == 0);
    REQUIRE(values.ofaUtilPct == 7);
    REQUIRE(values.videoClockMHz == 2115);
    REQUIRE(values.fanPct == 40);
    REQUIRE(values.fanRpm == 1500);
    REQUIRE(values.bar1UsedBytes == 2048);
    REQUIRE(values.bar1TotalBytes == 8192);
    api.fields = [](Device, int, FieldValue*) { return 3; };
  }
}

TEST_CASE("NVML skips unselected probes and requests only the selected fields") {
  CounterApi api;
  api.fields = [](Device, int count, FieldValue* fields) {
    REQUIRE(count == 1);
    REQUIRE(fields[0].fieldId == 94);
    fields[0].valueType = 1;
    fields[0].value.ui = 7;
    return 0;
  };
  api.fanSpeed = [](Device, unsigned* v) { *v = 20; return 0; };
  api.powerLimit = [](Device, unsigned* v) { *v = 165000; return 0; };
  api.jpeg = [](Device, unsigned* v, unsigned*) { *v = 1; return 0; };
  api.clockEvents = [](Device, unsigned long long* v) { *v = 4; return 0; };
  CounterSelection selected{.power = false, .durations = false, .pcieLink = false,
                            .media = false, .fan = false, .throttling = false};
  const auto empty = readCounters(nullptr, api, selected);
  REQUIRE(!empty.fanPct);
  REQUIRE(!empty.powerLimitWatts);
  REQUIRE(!empty.jpegUtilPct);
  REQUIRE(!empty.throttled);
  REQUIRE(!empty.pcieReplayCount);
  selected.pcieLink = true;
  REQUIRE(readCounters(nullptr, api, selected).pcieReplayCount == 7);
}

TEST_CASE("NVML separates clock limits from idle and rejects failed readings") {
  CounterApi api;
  api.clockEvents = [](Device, unsigned long long* v) { *v = 0x01 | 0x02 | 0x10; return 0; };
  REQUIRE(readCounters(nullptr, api).throttled == false);
  api.clockEvents = [](Device, unsigned long long* v) { *v = 0x04; return 0; };
  REQUIRE(readCounters(nullptr, api).throttled == true);
  api.clockEvents = [](Device, unsigned long long* v) { *v = 0x40; return 0; };
  REQUIRE(readCounters(nullptr, api).throttled == true);
  api.clockEvents = [](Device, unsigned long long*) { return 3; };
  REQUIRE(!readCounters(nullptr, api).throttled);
}
}  // namespace
