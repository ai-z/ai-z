#include "test_framework.h"
#include <aiz/metrics/gpu_memory_util.h>
#include <aiz/metrics/gpu_usage.h>
#include "../src/aiz/metrics/gpu_reader.h"

#include <cstdlib>
#include <map>
#include <string_view>

using namespace aiz;

#if defined(AI_Z_ENABLE_NVML)
TEST_CASE("NVML device counters fail independently in one-shot and streaming reads") {
  const char* omitted = std::getenv("AI_Z_FIXTURE_OMIT");
  REQUIRE(omitted);
  unsetenv("AI_Z_FIXTURE_FAIL");
  REQUIRE(nvmlGpuCount() == 1);
  metrics::GpuSamplingSession session(GpuInventory{1, {}});
  for (const char* fail : {"none", "util", "memory", "power", "temp", "zero", "none"}) {
    setenv("AI_Z_FIXTURE_FAIL", fail, 1);
    auto missing = [&](std::string_view field) { return field == fail || field == omitted; };
    auto check = [&](const GpuTelemetry& gpu) {
      REQUIRE(gpu.name == "AI-Z fixture");
      REQUIRE(gpu.utilPct == (missing("util") ? std::nullopt : std::optional{37.0}));
      REQUIRE(gpu.memActivityPct == (missing("util") ? std::nullopt : std::optional{8.0}));
      REQUIRE(gpu.vramUsedGiB == (missing("memory") ? std::nullopt : std::optional{2.0}));
      REQUIRE(gpu.vramTotalGiB == (missing("memory") ? std::nullopt : std::optional{8.0}));
      REQUIRE(gpu.tempC == (missing("temp") ? std::nullopt : std::optional{60.0}));
      REQUIRE(gpu.powerWatts == (missing("power") ? std::nullopt : std::optional{missing("zero") ? 0.0 : 75.0}));
      REQUIRE(gpu.fanPct == 15);
      REQUIRE(gpu.pcieRxMBps == 1024);
    };
    const auto once = sampleGpuTelemetry(0);
    REQUIRE(once);
    check(*once);
    check(session.sample().at(0));
    if (!missing("util")) {
      auto active = GpuUsageCollector{}.sample();
      auto memory = GpuMemoryUtilCollector{}.sample();
      REQUIRE(active);
      REQUIRE(memory);
      REQUIRE(active->value == 37);
      REQUIRE(memory->value == 8);
    }
    const bool complete = !(missing("util") || missing("memory") || missing("power") || missing("temp"));
    REQUIRE(readNvmlTelemetryForGpu(0).has_value() == complete);
    REQUIRE(readNvmlTelemetry().has_value() == complete);
  }
  for (const char* fail : {"init", "handle"}) {
    setenv("AI_Z_FIXTURE_FAIL", fail, 1);
    REQUIRE(!metrics::readNvmlGpuTelemetry(0, {}, true));
    REQUIRE(!session.sample().at(0).utilPct);
  }
  unsetenv("AI_Z_FIXTURE_FAIL");
}

TEST_CASE("NVML process lists use the driver ABI and merge by device and PID") {
  std::map<unsigned, NvmlProcessInfo> processes;
  const auto readings = readNvmlProcessInfo();
  REQUIRE(readings.size() == 4);
  for (auto& p : readings) {
    REQUIRE(p.gpuIndex == 0);
    processes.emplace(p.pid, p);
  }
  REQUIRE(processes.at(1111).vramUsedGiB == 2);
  REQUIRE(processes.at(2222).vramUsedGiB == 0);
  REQUIRE(processes.at(2222).vramReported);
  REQUIRE(processes.at(3333).vramUsedGiB == 3);
  REQUIRE(!processes.at(4444).vramReported);
}
#else
TEST_CASE("Disabled NVML ignores even an installed working library") {
  REQUIRE(!nvmlGpuCount());
  REQUIRE(!nvmlGpuCountNoFork());
  REQUIRE(!readNvmlGpuNameForGpu(0));
  REQUIRE(!readNvmlTelemetryForGpu(0));
  REQUIRE(!metrics::readNvmlGpuTelemetry(0, {}, true));
  REQUIRE(!makeNvmlSmSampler(0));
  REQUIRE(readNvmlProcessInfo().empty());
}
#endif
