#include "test_framework.h"
#include "../src/aiz/hw/nvidia_specs.h"
#include "../src/aiz/metrics/nvidia_gpm.h"
#include <aiz/metrics/nvidia_nvml.h>

#include <algorithm>
#include <cstdlib>
#include <thread>

namespace {

using aiz::hw::NvidiaSpecs;

std::string specsText(const NvidiaSpecs& specs) {
  std::vector<std::string> lines;
  aiz::hw::appendNvidiaSpecs(lines, 2, specs);
  std::string result;
  for (const auto& line : lines) result += line + "\n";
  return result;
}

#if defined(AI_Z_PLATFORM_LINUX)
TEST_CASE("NVIDIA hardware probes retain GPU details while the dashboard starts SM sampling") {
  const char* run = std::getenv("AI_Z_TEST_NVML");
  if (!run || std::string_view(run) != "1") return;
  const auto count = aiz::nvmlGpuCount();
  REQUIRE(count.value_or(0) > 0);
  const auto name = aiz::readNvmlGpuNameForGpuNoFork(0);
  REQUIRE(name.has_value());
  const auto baseline = aiz::hw::readNvmlSpecs(0);
  REQUIRE(baseline.has_value());

  // Exercise the short-lived in-process NVML sessions that overlap the
  // isolated inventory and spec calls at startup, even on GPUs without GPM.
  std::jthread sampler([](std::stop_token stop) {
    while (!stop.stop_requested()) {
      auto sm = aiz::makeNvmlSmSampler(0);
      if (sm) sm();
      aiz::readNvmlGpuNameForGpuNoFork(0);
    }
  });
  for (int i = 0; i < 5; ++i) {
    REQUIRE(aiz::nvmlGpuCount() == count);
    const auto specs = aiz::hw::readNvmlSpecs(0);
    REQUIRE(specs.has_value());
    REQUIRE(specs->name == *name);
    REQUIRE(specs->architecture == baseline->architecture);
    REQUIRE(specs->cores == baseline->cores);
    REQUIRE(specs->memoryBytes == baseline->memoryBytes);
  }
}
#endif

TEST_CASE("NVML performance modes report peak transfer rates across all memory states") {
  using aiz::hw::maxTransferRateMTs;
  REQUIRE(maxTransferRateMTs("perf=0, memclock=405, memTransferRate=810, memTransferRatemax=810 ; "
                             "perf=4, memTransferRate=17502, memTransferRatemax=18002, memTransferRateeditable=1 ; "
                             "perf=1, memTransferRatemax=1620") == 18002);
  REQUIRE(maxTransferRateMTs("memtransferrate=5000, memtransferratemax=12000") == 12000);
  REQUIRE(maxTransferRateMTs("memTransferRate=21000") == 21000);
  REQUIRE(maxTransferRateMTs("memTransferRatemin=1000, memTransferRate=-1, memTransferRate=99999999999, "
                             "memTransferRatemax=123xyz, memclockmax=9001") == 0);
  REQUIRE(maxTransferRateMTs("") == 0);
}

TEST_CASE("NVIDIA specifications use reported core counts and peak rates independently of live clocks") {
  NvidiaSpecs gpu{"NVIDIA GeForce RTX 4060 Ti", "00000000:01:00.0", "TEST.01"};
  gpu.architecture = 8;
  gpu.major = 8;
  gpu.minor = 9;
  gpu.memoryBytes = 16ull << 30;
  gpu.busBits = 128;
  gpu.l2Bytes = 32u << 20;
  gpu.graphicsMaxMHz = 3105;
  gpu.memoryMaxMHz = 9001;
  gpu.cores = 4352;
  gpu.minPowerMw = 100000;
  gpu.maxPowerMw = 165000;
  gpu.powerLimitMw = 150000;
  const auto text = specsText(gpu);
  REQUIRE(text.find("GPU2: NVIDIA GeForce RTX 4060 Ti") == 0);
  REQUIRE(text.find("Memory: 16 GiB GDDR6") != text.npos);
  REQUIRE(text.find("Architecture: Ada Lovelace") != text.npos);
  REQUIRE(text.find("CUDA Cores: 4352") != text.npos);
  REQUIRE(text.find("Memory bus: 128-bit") != text.npos);
  REQUIRE(text.find("L2 cache: 32 MiB") != text.npos);
  REQUIRE(text.find("Max Graphics Clock: 3105 MHz") != text.npos);
  REQUIRE(text.find("Max Memory Clock: 9001 MHz") != text.npos);
  REQUIRE(text.find("Max Memory Bandwidth (est.): 288.0 GB/s") != text.npos);
  REQUIRE(text.find("Power range: 100-165 W") != text.npos);
  REQUIRE(text.find("Power limit: 150 W") != text.npos);
  REQUIRE(text.find("PCI address: 00000000:01:00.0") != text.npos);
  REQUIRE(text.find("VBIOS: TEST.01") != text.npos);
  REQUIRE(text.find("Tensor cores: Gen 4") != text.npos);
  REQUIRE(text.find("RT cores: Gen 3") != text.npos);
  REQUIRE(text.find("AV1: Encode + decode") != text.npos);
  REQUIRE(text.find("Native tensor inputs: TF32 FP16 BF16 FP8 INT8 INT4") != text.npos);
  gpu.transferMaxMTs = 17500;
  REQUIRE(specsText(gpu).find("280.0 GB/s") != text.npos);
  REQUIRE(specsText(gpu).find("Max Memory Data Rate: 17.5 Gb/s") != text.npos);
  gpu.cores = 0;
  gpu.sms = 34;
  REQUIRE(specsText(gpu).find("CUDA Cores: 4352") != text.npos);
  REQUIRE(specsText(gpu).find("SM count: 34") != text.npos);
}

TEST_CASE("NVIDIA model lookups avoid ambiguous memory types and unknown variants") {
  for (const std::string name : {"NVIDIA GeForce RTX 4070", "NVIDIA GeForce RTX 3060 Ti",
                                 "NVIDIA GeForce RTX 4060 Laptop GPU", "Unknown GPU"}) {
    NvidiaSpecs gpu;
    std::copy(name.begin(), name.end(), gpu.name);
    gpu.memoryBytes = 8ull << 30;
    const auto text = specsText(gpu);
    REQUIRE(text.find("8 GiB") != text.npos);
    REQUIRE(text.find("GDDR") == text.npos);
    REQUIRE(text.find("Bandwidth") == text.npos);
    REQUIRE(text.find("Clock") == text.npos);
    REQUIRE(text.find("Native tensor inputs") == text.npos);
  }
  NvidiaSpecs conflict{"NVIDIA GeForce RTX 4060 Ti"};
  conflict.architecture = 7;
  REQUIRE(specsText(conflict).find("Tensor cores") == std::string::npos);
  REQUIRE(specsText(conflict).find("Architecture: Ampere") != std::string::npos);
}

TEST_CASE("Tensor formats follow compute capability without assuming monotonic INT4 support") {
  NvidiaSpecs gpu{"NVIDIA GeForce GTX 1660"};
  gpu.major = 7;
  gpu.minor = 5;
  REQUIRE(specsText(gpu).find("Native tensor") == std::string::npos);
  gpu = NvidiaSpecs{"NVIDIA GeForce RTX 3060"};
  gpu.major = 8;
  gpu.minor = 6;
  REQUIRE(specsText(gpu).find("TF32 FP16 BF16 INT8 INT4") != std::string::npos);
  REQUIRE(specsText(gpu).find("FP64") == std::string::npos);
  REQUIRE(specsText(gpu).find("FP8") == std::string::npos);
  gpu = NvidiaSpecs{"NVIDIA H100"};
  gpu.major = 9;
  REQUIRE(specsText(gpu).find("FP64 TF32 FP16 BF16 FP8 INT8") != std::string::npos);
  REQUIRE(specsText(gpu).find("INT4") == std::string::npos);
  gpu.major = 99;
  REQUIRE(specsText(gpu).find("Native tensor") == std::string::npos);
}

}  // namespace
