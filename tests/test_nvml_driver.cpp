#include "test_framework.h"
#include <aiz/metrics/amd_rocm_smi.h>
#include <aiz/metrics/gpu_memory_util.h>
#include <aiz/metrics/gpu_usage.h>
#include "../src/aiz/metrics/gpu_reader.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <unistd.h>
#include <map>
#include <string_view>

using namespace aiz;

#if defined(AI_Z_ENABLE_NVML)
TEST_CASE("NVML device counters fail independently in one-shot and streaming reads") {
  const char* omitted = std::getenv("AI_Z_FIXTURE_OMIT");
  REQUIRE(omitted);
  // A persistent helper inherits its environment once. Change the fake
  // driver's state via a control file between consecutive reads.
  char path[] = "/tmp/ai-z-nvml-XXXXXX";
  const int fd = mkstemp(path);
  REQUIRE(fd >= 0);
  close(fd);
  setenv("AI_Z_FIXTURE_CONTROL", path, 1);
  struct Cleanup {
    const char* path;
    ~Cleanup() {
      unsetenv("AI_Z_FIXTURE_CONTROL");
      unlink(path);
    }
  } cleanup{path};
  std::ofstream(path) << "none";
  REQUIRE(nvmlGpuCount() == 1);
  metrics::GpuSamplingSession session(GpuInventory{detectNvmlAdapters(), {}});
  for (const char* fail : {"none", "util", "memory", "power", "temp", "zero", "rx", "tx", "gen", "width", "none"}) {
    std::ofstream(path) << fail;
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
      REQUIRE(gpu.pcieRxMBps == (missing("rx") ? std::nullopt : std::optional{1024.0}));
      REQUIRE(gpu.pcieTxMBps == (missing("tx") ? std::nullopt : std::optional{0.0}));
      REQUIRE(gpu.pcieLinkGen == (missing("gen") ? std::nullopt : std::optional{4u}));
      REQUIRE(gpu.pcieLinkWidth == (missing("width") ? std::nullopt : std::optional{8u}));
    };
    const auto once = sampleGpuTelemetry(0);
    REQUIRE(once);
    check(*once);
    check(session.sample().at(0));
    // Pair-only compatibility APIs must never substitute zero for a missing side.
    REQUIRE(readNvmlPcieThroughputForGpu(0).has_value() == !(missing("rx") || missing("tx")));
    REQUIRE(readNvmlPcieLinkForGpu(0).has_value() == !(missing("gen") || missing("width")));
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
  // A failed inventory refresh does not invalidate an existing device handle.
  std::ofstream(path) << "count";
  REQUIRE(!nvmlGpuCount());
  REQUIRE(session.sample().at(0).fanPct == 15);
  REQUIRE(!metrics::readNvmlGpuTelemetry(1, {}, true));
  for (const char* fail : {"init", "handle"}) {
    std::ofstream(path) << fail;
    REQUIRE(!metrics::readNvmlGpuTelemetry(0, {}, true));
    REQUIRE(!session.sample().at(0).utilPct);
  }
  if (std::string_view(omitted) == "none") {
    for (const char* failure : {"crash", "hang"}) {
      std::ofstream(path) << failure;
      const auto start = std::chrono::steady_clock::now();
      REQUIRE(!session.sample().at(0).utilPct);
      REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(3));
      std::ofstream(path) << "none";
      REQUIRE(session.sample().at(0).utilPct == 37);
    }
  }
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

TEST_CASE("ROCm probes resolve PCI identity and keep missing counters separate") {
  REQUIRE(rocmSmiGpuCount() == 2);
  const auto byIndex = readRocmSmiTelemetryForIndex(0);
  REQUIRE(byIndex);
  REQUIRE(byIndex->utilPct == 51);
  REQUIRE(!byIndex->vramUsedGiB);
  const auto byPci = readRocmSmiTelemetryForPciBusId("0000:03:00.0");
  REQUIRE(byPci);
  REQUIRE(byPci->utilPct == 0);
  REQUIRE(byPci->vramPercent() == 25);
  REQUIRE(!byPci->watts);
  REQUIRE(!readRocmSmiTelemetryForIndex(2));
  REQUIRE(!readRocmSmiTelemetryForPciBusId("0000:06:00.0"));
}
