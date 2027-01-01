#include "gpu_benchmarks.h"
#include "gpu_devices.h"

#include <aiz/metrics/gpu_sampler.h>

namespace aiz {
#ifdef AI_Z_HAS_LEVEL_ZERO_BENCH
GpuBenchmarks makeLevelZeroBenchmarks(const bench::GpuIdentity& target, bool singleGpu);
#endif
#if defined(AI_Z_HAS_HIP)
GpuBenchmarks makeHipBenchmarks(const std::string& pciSlot);
#endif

GpuBenchmarks makeGpuBenchmarks(unsigned index, const GpuInventory& inventory, BenchCategory category) {
  GpuBenchmarks tests;
  const auto* device = inventory.device(index);
  bench::GpuIdentity target;
  if (device) {
    target = bench::gpuIdentity(*device);
  } else if (index < inventory.nvmlCount()) {
    target.vendor = GpuVendor::Nvidia;
    target.pci = bench::parsePciAddress(inventory.nvml[index].pciSlotName);
    target.luid = inventory.nvml[index].luid;
  }
  const bool amd = target.vendor == GpuVendor::Amd;
  const bool useCuda = target.vendor == GpuVendor::Nvidia || target.vendor == GpuVendor::Unknown;
  unsigned cuda = bench::noGpu, vk = bench::noGpu, cl = bench::noGpu;
  std::string vkVersion, clVersion;
#ifdef AI_Z_ENABLE_OPENCL
  cl = bench::matchGpu(target, bench::openClDevices().identities, inventory.size() <= 1, inventory.drm);
  clVersion = bench::openClDevices().deviceVersion(cl);
#endif
  if (category == BenchCategory::Inference) {
    for (auto metric : {BenchMetric::DecodeProjection, BenchMetric::PrefillProjection,
                        BenchMetric::LargeDecode, BenchMetric::Decode75, BenchMetric::Decode50,
                        BenchMetric::Decode25, BenchMetric::StreamedDecode, BenchMetric::OverlapDecode,
                        BenchMetric::LargePrefill, BenchMetric::Prefill75, BenchMetric::Prefill50,
                        BenchMetric::Prefill25, BenchMetric::StreamedPrefill, BenchMetric::OverlapPrefill,
                        BenchMetric::ResidentLayers, BenchMetric::StreamedLayers, BenchMetric::CpuOneLayer,
                        BenchMetric::CpuTwoLayers, BenchMetric::GemvInt4, BenchMetric::GemvInt8,
                        BenchMetric::Attention4K, BenchMetric::Attention16K, BenchMetric::Attention32K,
                        BenchMetric::Attention128K})
      tests.push_back({metric, "OpenCL", makeOpenClCompute(cl, metric), clVersion});
    return tests;
  }
  if (category == BenchCategory::Memory) {
    for (auto metric : {BenchMetric::Transfer4KiB, BenchMetric::Transfer1MiB, BenchMetric::Transfer64MiB})
      tests.push_back({metric, "OpenCL", bench::openClTransfer(cl, metric), clVersion});
    return tests;
  }
#ifdef AI_Z_ENABLE_CUDA
  if (useCuda) cuda = bench::matchGpu(target, bench::cudaDevices(), inventory.size() <= 1);
#endif
#ifdef AI_Z_ENABLE_VULKAN
  vk = bench::matchGpu(target, bench::vulkanDevices().identities, inventory.size() <= 1);
  vkVersion = bench::vulkanDevices().deviceVersion(vk);
#endif
#ifdef AI_Z_HAS_LEVEL_ZERO_BENCH
  if (target.vendor == GpuVendor::Intel) tests = makeLevelZeroBenchmarks(target, inventory.size() <= 1);
#endif
  if (amd) {
#if defined(AI_Z_HAS_HIP)
    tests = makeHipBenchmarks(device->pciSlotName);
#endif
  } else if (useCuda) {
    tests.push_back({BenchMetric::Pcie, "CUDA", makeGpuCudaPcieBandwidthBenchmark(cuda)});
  }
  tests.push_back({BenchMetric::Pcie, "Vulkan", makeGpuVulkanPcieBandwidthBenchmark(vk), vkVersion});
  tests.push_back({BenchMetric::Pcie, "OpenCL", makeGpuOpenclPcieBandwidthBenchmark(cl), clVersion});
  for (auto metric : {BenchMetric::VramRead, BenchMetric::VramWrite, BenchMetric::VramCopy,
                      BenchMetric::Fp16, BenchMetric::Fp32, BenchMetric::Fp64, BenchMetric::Int8, BenchMetric::Int4}) {
    if (useCuda) tests.push_back({metric, "CUDA", makeCudaCompute(cuda, metric)});
    tests.push_back({metric, "Vulkan", makeVulkanCompute(vk, metric), vkVersion});
    tests.push_back({metric, "OpenCL", makeOpenClCompute(cl, metric), clVersion});
  }
  if (target.vendor == GpuVendor::Nvidia) {
    for (auto metric : {BenchMetric::GemmFp16, BenchMetric::GemmBf16, BenchMetric::GemmInt8})
      tests.push_back({metric, "CUDA", makeCudaCompute(cuda, metric)});
  }
  return tests;
}

std::vector<bench::DevicePlan> bench::catalog(const GpuInventory& inventory, std::string cpuName, BenchCategory category) {
  std::vector<DevicePlan> devices;
  for (unsigned i = 0; i < inventory.size(); ++i) {
    auto gpu = gpuMetadata(inventory, i);
#if defined(AI_Z_PLATFORM_LINUX)
    if (const auto* device = inventory.device(i); device && device->name.empty()) {
      auto details = readDrmGpuDetails(inventory, i);
      if (!details.name.empty()) gpu.name = std::move(details.name);
    }
#endif
    devices.push_back({DevicePlan::Kind::Gpu, i, std::move(gpu.name),
                       makeGpuBenchmarks(i, inventory, category)});
  }
  if (cpuName.empty()) cpuName = "unknown";
  auto& cpu = devices.emplace_back(DevicePlan{DevicePlan::Kind::Cpu, 0, std::move(cpuName), {}});
  if (category == BenchCategory::Basic) {
    cpu.tests.push_back({BenchMetric::MatMul, "CPU", makeOrtCpuMatMulBenchmark()});
    cpu.tests.push_back({BenchMetric::Memory, "CPU", makeOrtCpuMemoryBandwidthBenchmark()});
  } else if (category == BenchCategory::Inference) {
    for (auto metric : {BenchMetric::DecodeProjection, BenchMetric::PrefillProjection,
                        BenchMetric::LargeDecode, BenchMetric::LargePrefill})
      cpu.tests.push_back({metric, "CPU", cpuMatMul(metric)});
  } else {
    for (auto metric : {BenchMetric::Copy32KiB, BenchMetric::Copy1MiB, BenchMetric::Copy32MiB})
      cpu.tests.push_back({metric, "CPU", cpuMemoryCopy(metric)});
  }
  return devices;
}

}  // namespace aiz
