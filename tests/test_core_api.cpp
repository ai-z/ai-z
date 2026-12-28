#include "test_framework.h"
#include "../src/aiz/metrics/npu_windows.h"

#include <aiz/bench/factory.h>
#include <aiz/dyn/cuda.h>
#include <aiz/dyn/onnxruntime.h>
#include <aiz/hw/hardware_info.h>
#include <aiz/metrics/cpu_random.h>

TEST_CASE("The public random CPU collector links from the core library") {
  aiz::RandomCpuUsageCollector collector;
  for (int i = 0; i < 20; ++i) {
    const auto result = collector.sample();
    REQUIRE(result.has_value());
    REQUIRE(result->unit == "%");
    REQUIRE(result->value >= 0);
    REQUIRE(result->value <= 100);
  }
}

TEST_CASE("Unsupported benchmark factories never report a successful measurement") {
  for (const auto factory : {aiz::makeIntelNpuMatMulBenchmark, aiz::makeAmdNpuMatMulBenchmark,
                             aiz::makeTorchMatmulBenchmark}) {
    const auto test = factory();
    REQUIRE(!test->isAvailable());
    REQUIRE(!test->unavailableReason().empty());
    REQUIRE(!test->run().ok);
  }
#if !defined(AI_Z_HAS_ONNXRUNTIME_C_API)
  REQUIRE(!aiz::dyn::onnxruntime::api());
  REQUIRE(!aiz::makeOrtCpuMatMulBenchmark()->isAvailable());
#endif
  REQUIRE(aiz::makeOrtCpuMemoryBandwidthBenchmark()->isAvailable());
}

#if !defined(AI_Z_ENABLE_CUDA) && !defined(AI_Z_ENABLE_NVML) && !defined(AI_Z_ENABLE_OPENCL) && !defined(AI_Z_ENABLE_VULKAN)
TEST_CASE("Minimal builds keep disabled drivers out of hardware reports") {
  std::string reason;
  REQUIRE(!aiz::dyn::cuda::api(&reason));
  REQUIRE(reason.find("disabled") != std::string::npos);
  const auto info = aiz::HardwareInfo::probe();
  REQUIRE(info.cudaVersion == "--");
  REQUIRE(info.nvmlVersion == "--");
  REQUIRE(info.openclVersion == "--");
  REQUIRE(info.vulkanVersion == "--");
}
#endif

TEST_CASE("Windows NPU names and capability hints stay scoped to the PCI vendor") {
  using namespace aiz;
  REQUIRE(detail::pciId("PCI\\VEN_8086&DEV_7D1D", "DEV_") == 0x7D1D);
  REQUIRE(detail::pciId("DEV_7D1Z", "DEV_") == 0);
  NpuDeviceInfo gpu;
  gpu.vendorId = 0x1002;
  gpu.deviceId = 0x7D1D;
  gpu.name = "Display Adapter";
  REQUIRE(!detail::identifyWindowsNpu(gpu, false));
  NpuDeviceInfo intel;
  intel.vendorId = 0x8086;
  intel.deviceId = 0x7D1D;
  intel.name = "Driver name";
  REQUIRE(detail::identifyWindowsNpu(intel, false));
  detail::describeNpu(intel);
  REQUIRE(intel.name == "Driver name");
  REQUIRE(intel.peakTops == 10);
  NpuDeviceInfo amd;
  amd.vendorId = 0x1022;
  amd.deviceId = 0x17F0;
  REQUIRE(detail::identifyWindowsNpu(amd, false));
  detail::describeNpu(amd);
  REQUIRE(amd.name.find("Strix Point") != std::string::npos);
  REQUIRE(amd.peakTops == 50);
  NpuDeviceInfo unknown;
  unknown.vendorId = 0x8086;
  unknown.deviceId = 0x17F0;
  REQUIRE(!detail::identifyWindowsNpu(unknown, false));
  REQUIRE(detail::identifyWindowsNpu(unknown, true));
  detail::describeNpu(unknown);
  REQUIRE(unknown.name == "Intel Neural Processing Unit");
  REQUIRE(!unknown.peakTops);
}
