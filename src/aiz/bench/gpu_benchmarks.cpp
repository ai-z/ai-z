#include "gpu_benchmarks.h"
#include "gpu_devices.h"

namespace aiz {
#if defined(AI_Z_HAS_HIP)
GpuBenchmarks makeHipBenchmarks(const std::string& pciSlot);
#endif

GpuBenchmarks makeGpuBenchmarks(unsigned index, const GpuInventory& inventory, unsigned gpuCount) {
  GpuBenchmarks tests;
  const auto* device = inventory.device(index);
  bench::GpuIdentity target;
  if (device) {
    target = {device->vendor, bench::parsePciAddress(device->pciSlotName)};
  } else if (index < inventory.nvmlCount) {
    target.vendor = GpuVendor::Nvidia;
    if (auto slot = readNvmlPciBusIdForGpu(index)) target.pci = bench::parsePciAddress(*slot);
  }
  const bool amd = target.vendor == GpuVendor::Amd;
  unsigned cuda = bench::noGpu, vk = bench::noGpu, cl = bench::noGpu;
  std::string vkVersion, clVersion;
#ifdef AI_Z_ENABLE_CUDA
  if (!amd) cuda = bench::matchGpu(target, bench::cudaDevices(), gpuCount == 1);
#endif
#ifdef AI_Z_ENABLE_VULKAN
  vk = bench::matchGpu(target, bench::vulkanDevices().identities, gpuCount == 1);
  vkVersion = bench::vulkanDevices().deviceVersion(vk);
#endif
#ifdef AI_Z_ENABLE_OPENCL
  cl = bench::matchGpu(target, bench::openClDevices().identities, gpuCount == 1, inventory.drm);
  clVersion = bench::openClDevices().deviceVersion(cl);
#endif
  if (amd) {
#if defined(AI_Z_HAS_HIP)
    tests = makeHipBenchmarks(device->pciSlotName);
#endif
  } else {
    tests.push_back({BenchMetric::Pcie, "CUDA", makeGpuCudaPcieBandwidthBenchmark(cuda)});
  }
  tests.push_back({BenchMetric::Pcie, "Vulkan", makeGpuVulkanPcieBandwidthBenchmark(vk), vkVersion});
  tests.push_back({BenchMetric::Pcie, "OpenCL", makeGpuOpenclPcieBandwidthBenchmark(cl), clVersion});
  for (auto metric : {BenchMetric::VramRead, BenchMetric::VramWrite, BenchMetric::VramCopy,
                      BenchMetric::Fp16, BenchMetric::Fp32, BenchMetric::Fp64, BenchMetric::Int8, BenchMetric::Int4}) {
    if (!amd) tests.push_back({metric, "CUDA", makeCudaCompute(cuda, metric)});
    tests.push_back({metric, "Vulkan", makeVulkanCompute(vk, metric), vkVersion});
    tests.push_back({metric, "OpenCL", makeOpenClCompute(cl, metric), clVersion});
  }
  return tests;
}

}  // namespace aiz
