#include "test_framework.h"
#include "../src/aiz/metrics/windows_adapter.h"

using namespace aiz;
using namespace aiz::metrics;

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
