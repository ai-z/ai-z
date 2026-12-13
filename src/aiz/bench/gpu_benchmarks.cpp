#include "gpu_benchmarks.h"

namespace aiz {
#if defined(AI_Z_HAS_HIP)
GpuBenchmarks makeHipBenchmarks(const std::string& pciSlot);
#endif

GpuBenchmarks makeGpuBenchmarks(unsigned int index, const LinuxGpuDevice* device) {
  GpuBenchmarks tests;
  const bool amd = device && device->vendor == GpuVendor::Amd;
  if (amd) {
#if defined(AI_Z_HAS_HIP)
    tests = makeHipBenchmarks(device->pciSlotName);
#endif
  } else {
    tests.push_back(makeGpuCudaPcieBandwidthBenchmark(index));
  }
  tests.push_back(makeGpuVulkanPcieBandwidthBenchmark(index));
  tests.push_back(makeGpuOpenclPcieBandwidthBenchmark(index));
  tests.push_back(makeGpuFp32BenchmarkVulkan(index));
  tests.push_back(makeGpuFp32BenchmarkOpencl(index));
  if (!amd) {
    tests.push_back(makeGpuFp16Benchmark(index));
    tests.push_back(makeGpuFp32Benchmark(index));
    tests.push_back(makeGpuFp64Benchmark(index));
    tests.push_back(makeGpuInt4Benchmark(index));
    tests.push_back(makeGpuInt8Benchmark(index));
  }
  return tests;
}

}  // namespace aiz
