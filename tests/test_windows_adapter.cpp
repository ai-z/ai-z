#include "test_framework.h"
#include "../src/aiz/metrics/windows_adapter.h"

using namespace aiz;
using namespace aiz::metrics;

TEST_CASE("PDH instance names preserve both LUID halves and reject truncated identities") {
  constexpr auto engine = L"pid_10160_luid_0x81234567_0x0000acd3_phys_0_eng_0_engtype_3D";
  REQUIRE(instancePid(engine) == 10160);
  REQUIRE(instanceLuid(engine) == 0x812345670000acd3ULL);
  REQUIRE(instanceLuid(L"luid_0x00000000_0x00000000_phys_0") == 0);
  REQUIRE(instanceLuid(L"luid_0_FF_phys_0") == 255);
  REQUIRE(!instanceLuid(L"luid_0x00000000_0x_nil"));
  REQUIRE(!instanceLuid(L"luid_0_100000000_phys_0"));
  REQUIRE(!instanceLuid(L"luid_0x1"));
  REQUIRE(!instanceLuid(L"otherluid_0_1"));
  REQUIRE(!instancePid(L"pid_0_luid_0_0"));
  REQUIRE(!instancePid(L"pid_1a_luid_0_1"));
  REQUIRE(!instancePid(L"pid_4294967297_luid_0_1"));
}

TEST_CASE("Windows process GPU memory keeps reported zeros and both segments separate") {
  WindowsProcessCounters process;
  REQUIRE(!process.memoryGiB());
  process.sharedGiB = 0;
  REQUIRE(process.memoryGiB() == 0);
  process.sharedGiB = 0.5;
  REQUIRE(process.memoryGiB() == 0.5);
  process.dedicatedGiB = 2;
  REQUIRE(process.memoryGiB() == 2.5);
  REQUIRE(process.dedicatedGiB == 2);
  process.sharedGiB.reset();
  REQUIRE(process.memoryGiB() == 2);
}

TEST_CASE("Windows adapter memory only uses matching device-wide dedicated counters") {
  WindowsAdapterMap counters;
  counters[1].sharedGiB = 4;
  counters[1].dedicatedGiB = 6;
  counters[2].dedicatedGiB = 32.0 / 1024;
  const WindowsAdapter adapter{1, 8ULL << 30};
  GpuTelemetrySnapshot gpu;
  applyAdapterCounters(gpu, adapter, counters);
  REQUIRE(gpu.vramUsedGiB == 6);
  REQUIRE(gpu.vramPercent() == 75);
  REQUIRE(!gpu.memActivityPct);
  REQUIRE(!gpu.memUtilPct);

  gpu = {};
  applyAdapterCounters(gpu, {3, adapter.dedicatedBytes}, counters);
  REQUIRE(!gpu.vramUsedGiB);
  REQUIRE(!gpu.vramPercent());
  gpu = {};
  applyAdapterCounters(gpu, {}, counters);
  REQUIRE(!gpu.vramUsedGiB);
  REQUIRE(!gpu.vramTotalGiB);
  gpu = {};
  counters[1].dedicatedGiB.reset();
  applyAdapterCounters(gpu, {1, 0}, counters);
  REQUIRE(!gpu.vramUsedGiB);
  REQUIRE(!gpu.vramTotalGiB);
}

TEST_CASE("Windows adapter fallbacks preserve vendor measurements and idle counters") {
  WindowsAdapterMap counters;
  counters[1].dedicatedGiB = 6;
  counters[1].busiestPct = 55;
  counters[1].computePct = 2;
  GpuTelemetrySnapshot gpu;
  gpu.utilPct = 0;
  gpu.vramUsedGiB = 0;
  gpu.vramTotalGiB = 16;
  const WindowsAdapter adapter{1, 8ULL << 30};
  applyAdapterCounters(gpu, adapter, counters);
  REQUIRE(gpu.utilPct == 0);
  REQUIRE(gpu.computeUtilPct == 2);
  REQUIRE(gpu.vramTotalGiB == 16);
  REQUIRE(gpu.vramPercent() == 0);

  gpu = {};
  counters[1].dedicatedGiB = 0;
  applyAdapterCounters(gpu, adapter, counters);
  REQUIRE(gpu.vramPercent() == 0);
  REQUIRE(gpu.utilPct == 55);
}
