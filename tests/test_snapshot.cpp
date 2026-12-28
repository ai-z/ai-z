// SPDX-License-Identifier: MIT
// Unit tests for snapshot JSON output

#include "../src/aiz/metrics/polling.h"
#include <aiz/metrics/bandwidth.h>
#include "test_framework.h"
#include <aiz/snapshot/json_writer.h>
#include "../src/aiz/snapshot/gpu_snapshot.h"

TEST_CASE("JSON escape handles special characters") {
  REQUIRE(aiz::json::escape("hello") == "hello");
  REQUIRE(aiz::json::escape("say \"hi\"") == "say \\\"hi\\\"");
  REQUIRE(aiz::json::escape("back\\slash") == "back\\\\slash");
  REQUIRE(aiz::json::escape("line\nbreak") == "line\\nbreak");
  REQUIRE(aiz::json::escape("tab\there") == "tab\\there");
}

TEST_CASE("ObjectBuilder produces valid JSON") {
  aiz::json::ObjectBuilder obj;
  obj.addString("name", "test");
  obj.addString("value", "123");
  
  std::string result = obj.build();
  REQUIRE(result.front() == '{');
  REQUIRE(result.back() == '}');
  REQUIRE(result.find("\"name\": \"test\"") != std::string::npos);
  REQUIRE(result.find("\"value\": \"123\"") != std::string::npos);
}

TEST_CASE("ObjectBuilder omits nullopt values") {
  aiz::json::ObjectBuilder obj;
  obj.addString("present", "yes");
  obj.addOptionalString("missing", std::nullopt);
  obj.addOptionalString("also_present", std::make_optional<std::string>("value"));
  
  std::string result = obj.build();
  REQUIRE(result.find("\"present\"") != std::string::npos);
  REQUIRE(result.find("\"missing\"") == std::string::npos);
  REQUIRE(result.find("\"also_present\"") != std::string::npos);
}

TEST_CASE("ArrayBuilder produces valid JSON array") {
  aiz::json::ArrayBuilder arr;
  arr.addRaw("{\"a\": 1}");
  arr.addRaw("{\"b\": 2}");
  
  std::string result = arr.build();
  REQUIRE(result.front() == '[');
  REQUIRE(result.back() == ']');
  REQUIRE(result.find("{\"a\": 1}") != std::string::npos);
  REQUIRE(result.find("{\"b\": 2}") != std::string::npos);
}

TEST_CASE("Device snapshot JSON serialization") {
  // Test building a device-like JSON object manually
  aiz::json::ObjectBuilder obj;
  obj.addString("device_type", "gpu");
  obj.addString("device_name", "Test GPU");
  obj.addOptionalString("gpu_util", std::make_optional<std::string>("50%"));
  obj.addOptionalString("temp", std::make_optional<std::string>("65C"));
  obj.addOptionalString("fan_speed", std::nullopt);  // Should be omitted
  
  std::string json = obj.build();
  REQUIRE(json.find("\"device_type\": \"gpu\"") != std::string::npos);
  REQUIRE(json.find("\"device_name\": \"Test GPU\"") != std::string::npos);
  REQUIRE(json.find("\"gpu_util\": \"50%\"") != std::string::npos);
  REQUIRE(json.find("\"temp\": \"65C\"") != std::string::npos);
  REQUIRE(json.find("fan_speed") == std::string::npos);  // Omitted
}

TEST_CASE("Snapshot-like JSON structure") {
  // Build a snapshot structure manually
  aiz::json::ArrayBuilder devicesArray;
  
  {
    aiz::json::ObjectBuilder dev;
    dev.addString("device_type", "cpu");
    dev.addString("device_name", "Test CPU");
    dev.addOptionalString("cpu_util", std::make_optional<std::string>("45%"));
    devicesArray.addRaw(dev.build());
  }
  
  {
    aiz::json::ObjectBuilder dev;
    dev.addString("device_type", "ram");
    dev.addString("device_name", "System Memory");
    dev.addOptionalString("ram_util", std::make_optional<std::string>("60%"));
    devicesArray.addRaw(dev.build());
  }
  
  std::string timestamp = "2026-02-01T12:00:00Z";
  std::string json = "{\"timestamp\": \"" + timestamp + "\", \"devices\": " + devicesArray.build() + "}";
  
  REQUIRE(json.find("\"timestamp\"") != std::string::npos);
  REQUIRE(json.find("2026-02-01T12:00:00Z") != std::string::npos);
  REQUIRE(json.find("\"devices\"") != std::string::npos);
  REQUIRE(json.find("\"device_type\": \"cpu\"") != std::string::npos);
  REQUIRE(json.find("\"device_type\": \"ram\"") != std::string::npos);
}

TEST_CASE("GPU snapshots preserve idle activity, units and absent fields") {
  aiz::GpuTelemetry gpu;
  gpu.name = "Test GPU";
  gpu.source = "amd-smi";
  gpu.pciSlotName = "0000:04:00.0";
  gpu.vramUsedGiB = 24;
  gpu.vramTotalGiB = 32;
  gpu.memActivityPct = 0;
  gpu.hotspotC = 66;
  gpu.fanRpm = 0;
  gpu.throttled = false;
  gpu.gttUsedGiB = 1.5;
  gpu.visibleVramUsedGiB = 0;
  gpu.visibleVramTotalGiB = 8;
  gpu.socVoltageMv = 814;
  gpu.memVoltageMv = 1267;
  gpu.socClockMHz = 417;
  gpu.fabricClockMHz = 582;
  gpu.dclkMHz = 25;
  gpu.vrGfxTempC = 52;
  gpu.vrSocTempC = 45;
  gpu.vrMemTempC = 53;
  gpu.sampleCycles = 9007199254740993ULL;
  gpu.pptCycles = 0;
  gpu.eccUncorrectable = 0;
  gpu.pcieLinkGen = 4;
  gpu.pcieLinkWidth = 16;
  gpu.pcieTrafficNote = "No traffic counters";
  const auto dev = aiz::gpuSnapshot(gpu);
  REQUIRE(dev.vram_util == "75%");
  REQUIRE(dev.vram_free == "8.0GiB");
  REQUIRE(dev.mem_util == dev.vram_util);
  REQUIRE(dev.memory_activity == "0%");
  REQUIRE(dev.pcie_capacity == "31.5 GB/s");
  REQUIRE(dev.gtt_used == "1.5GiB");
  const auto json = aiz::snapshotToJson({"test", {dev}});
  REQUIRE(json.find(R"("throttled": "no")") != std::string::npos);
  REQUIRE(json.find(R"("ecc_uncorrectable": "0")") != std::string::npos);
  REQUIRE(json.find(R"("fan_rpm": "0 RPM")") != std::string::npos);
  REQUIRE(json.find(R"("hotspot_temp": "66C")") != std::string::npos);
  REQUIRE(json.find("memory_temp") == std::string::npos);
  REQUIRE(json.find("pcie_rx") == std::string::npos);
  REQUIRE(json.find("pcie_total") == std::string::npos);
  REQUIRE(json.find(R"("visible_vram_used": "0.0GiB")") != json.npos);
  REQUIRE(json.find(R"("visible_vram_total": "8.0GiB")") != json.npos);
  REQUIRE(json.find(R"("soc_voltage": "814 mV")") != json.npos);
  REQUIRE(json.find(R"("mem_voltage": "1267 mV")") != json.npos);
  REQUIRE(json.find(R"("soc_clock": "417MHz")") != json.npos);
  REQUIRE(json.find(R"("fabric_clock": "582MHz")") != json.npos);
  REQUIRE(json.find(R"("dclk": "25MHz")") != json.npos);
  REQUIRE(json.find(R"("vr_gfx_temp": "52C")") != json.npos);
  REQUIRE(json.find(R"("vr_soc_temp": "45C")") != json.npos);
  REQUIRE(json.find(R"("vr_mem_temp": "53C")") != json.npos);
  REQUIRE(json.find(R"("sample_cycles": "9007199254740993")") != json.npos);
  REQUIRE(json.find(R"("ppt_cycles": "0")") != json.npos);
  REQUIRE(json.find("power_cap_time") == json.npos);
  REQUIRE(json.find("bar1_used") == json.npos);
}

TEST_CASE("GPU snapshots retain full counter precision and distinguish unavailable from idle") {
  aiz::GpuTelemetry gpu;
  gpu.energyMilliJoules = 9007199254740993ULL;
  gpu.powerCapNs = 103948119200ULL;
  gpu.hwThermalSlowdownNs = 0;
  gpu.powerAverageWatts = 30.125;
  gpu.powerInstantWatts = 42.75;
  gpu.pcieReplayCount = 0;
  gpu.bar1UsedBytes = 67108864;
  gpu.jpegUtilPct = 0;
  gpu.videoClockMHz = 2115;
  const auto dev = aiz::gpuSnapshot(gpu);
  const auto json = aiz::snapshotToJson({"test", {dev}});
  REQUIRE(json.find(R"("energy": "9007199254740993 mJ")") != json.npos);
  REQUIRE(json.find(R"("power_cap_time": "103948119200 ns")") != json.npos);
  REQUIRE(json.find(R"("hw_thermal_slowdown_time": "0 ns")") != json.npos);
  REQUIRE(json.find(R"("power_average": "30.125W")") != json.npos);
  REQUIRE(json.find(R"("power_instant": "42.750W")") != json.npos);
  REQUIRE(json.find(R"("pcie_replay_count": "0")") != json.npos);
  REQUIRE(json.find(R"("bar1_used": "67108864 B")") != json.npos);
  REQUIRE(json.find(R"("jpeg_util": "0%")") != json.npos);
  REQUIRE(json.find(R"("video_clock": "2115MHz")") != json.npos);
  REQUIRE(json.find("sw_thermal_slowdown_time") == json.npos);
  REQUIRE(json.find("ofa_util") == json.npos);
}

TEST_CASE("Intel snapshots expose measured EU, engines, fabric and RAS without filling absent sensors") {
  aiz::GpuTelemetry gpu;
  gpu.memoryReadMBps = 123.5;
  gpu.memoryBandwidthPct = 25;
  gpu.computeUtilPct = 84;
  gpu.euStallPct = 0;
  gpu.powerMaxLimitWatts = 275;
  gpu.throttleReason = "none";
  gpu.packageEnergyMilliJoules = 0;
  gpu.engineUtilPct["tile_0_compute_1"] = 0;
  gpu.xeLinkMBps["port_0_tx"] = 1.5;
  gpu.rasErrors["driver_uncorrectable"] = 9007199254740993ULL;
  const auto json = aiz::snapshotToJson({"test", {aiz::gpuSnapshot(gpu)}});
  REQUIRE(json.find(R"("memory_read": "123.5 MB/s")") != json.npos);
  REQUIRE(json.find(R"("memory_bandwidth_util": "25%")") != json.npos);
  REQUIRE(json.find(R"("compute_util": "84%")") != json.npos);
  REQUIRE(json.find(R"("eu_stall": "0%")") != json.npos);
  REQUIRE(json.find(R"("throttle_reason": "none")") != json.npos);
  REQUIRE(json.find(R"("package_energy": "0 mJ")") != json.npos);
  REQUIRE(json.find(R"("engine_tile_0_compute_1": "0%")") != json.npos);
  REQUIRE(json.find(R"("xe_link_port_0_tx": "1.5 MB/s")") != json.npos);
  REQUIRE(json.find(R"("ras_driver_uncorrectable": "9007199254740993")") != json.npos);
  REQUIRE(json.find("memory_write") == json.npos);
  REQUIRE(json.find("memory_activity") == json.npos);
  REQUIRE(json.find("vram_util") == json.npos);
  REQUIRE(json.find("vram_free") == json.npos);
  REQUIRE(json.find(R"("power_max_limit": "275.000W")") != json.npos);
  REQUIRE(json.find("eu_active") == json.npos);
}

TEST_CASE("Polling deadlines include acquisition time without accumulating lag") {
  using namespace std::chrono;
  using aiz::metrics::nextPoll;
  const steady_clock::time_point start{};
  auto next = nextPoll(start, 100ms, start + 30ms);
  REQUIRE(next == start + 100ms);
  next = nextPoll(next, 100ms, next + 65ms);
  REQUIRE(next == start + 200ms);
  next = nextPoll(next, 100ms, next + 220ms);
  REQUIRE(next == start + 420ms);
}

TEST_CASE("Interleaved I/O baselines stay independent across idle intervals and failed reads") {
  using namespace std::chrono_literals;
  using Tracker = aiz::detail::BandwidthTracker;
  const Tracker::Clock::time_point start{};
  Tracker first, second;
  constexpr std::uint64_t bytes = 1 << 20;
  REQUIRE(!first.update({{"a", {0, 0}}}, "", start).input);
  REQUIRE(!second.update({{"a", {bytes, 0}}}, "", start + 1s).input);
  const auto busy = first.update({{"a", {bytes, 0}}}, "", start + 2s);
  REQUIRE(busy.input);
  REQUIRE(busy.input->value == 0.5);
  REQUIRE(!first.update({}, "", start + 3s).input);
  const auto idle = second.update({{"a", {bytes, 0}}}, "", start + 4s);
  REQUIRE(idle.input);
  REQUIRE(idle.input->value == 0);
  REQUIRE(!first.update({{"a", {2 * bytes, 0}}}, "", start + 5s).input);
}
