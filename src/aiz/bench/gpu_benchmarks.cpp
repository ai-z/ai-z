#include "gpu_benchmarks.h"
#include "benchmark_metric.h"
#include "gpu_devices.h"

#include <aiz/metrics/gpu_sampler.h>
#include <algorithm>

namespace aiz {
#ifdef AI_Z_HAS_LEVEL_ZERO_BENCH
GpuBenchmarks makeLevelZeroBenchmarks(const bench::GpuIdentity& target, bool singleGpu, BenchCategory category);
#endif
#if defined(AI_Z_HAS_HIP)
GpuBenchmarks makeHipBenchmarks(const std::string& pciSlot, BenchCategory category);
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
  const bool useCuda = target.vendor == GpuVendor::Nvidia || target.vendor == GpuVendor::Unknown;
  unsigned cuda = bench::noGpu, vk = bench::noGpu, cl = bench::noGpu;
  std::string vkVersion, clVersion;
#ifdef AI_Z_ENABLE_OPENCL
  cl = bench::matchGpu(target, bench::openClDevices().identities, inventory.size() <= 1, inventory.drm);
  clVersion = bench::openClDevices().deviceVersion(cl);
#endif
  if (category == BenchCategory::Memory) {
    for (auto metric : {BenchMetric::Transfer4KiB, BenchMetric::Transfer1MiB, BenchMetric::Transfer64MiB})
      tests.push_back({metric, "OpenCL", bench::openClTransfer(cl, metric), clVersion});
    return tests;
  }
#ifdef AI_Z_HAS_LEVEL_ZERO_BENCH
  if (target.vendor == GpuVendor::Intel) tests = makeLevelZeroBenchmarks(target, inventory.size() <= 1, category);
#endif
#if defined(AI_Z_HAS_HIP)
  if (device && target.vendor == GpuVendor::Amd) tests = makeHipBenchmarks(device->pciSlotName, category);
#endif
  if (bench::advanced(category)) {
    for (auto metric : bench::nativeMetrics(category))
      tests.push_back({metric, "OpenCL", makeOpenClCompute(cl, metric), clVersion});
    std::stable_sort(tests.begin(), tests.end(), [](const auto& a, const auto& b) { return a.metric < b.metric; });
    return tests;
  }
  if (category == BenchCategory::Inference) {
    // Keep implementations of each metric adjacent for the table renderer.
    GpuBenchmarks paired;
    auto native = tests.begin();
    for (auto metric : bench::inferenceMetrics) {
      if (native != tests.end() && native->metric == metric) paired.push_back(std::move(*native++));
      if (!bench::fp16Prefill(metric))
        paired.push_back({metric, "OpenCL", makeOpenClCompute(cl, metric), clVersion});
    }
    return paired;
  }
#ifdef AI_Z_ENABLE_CUDA
  if (useCuda) cuda = bench::matchGpu(target, bench::cudaDevices(), inventory.size() <= 1);
#endif
#ifdef AI_Z_ENABLE_VULKAN
  vk = bench::matchGpu(target, bench::vulkanDevices().identities, inventory.size() <= 1);
  vkVersion = bench::vulkanDevices().deviceVersion(vk);
#endif
  if (useCuda) {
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
  if (advanced(category)) return devices;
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
