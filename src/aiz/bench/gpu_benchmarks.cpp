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

static GpuBenchmarks testsFor(unsigned index, const GpuInventory& inventory, unsigned gpuCount,
                              std::string_view nvmlPci) {
  GpuBenchmarks tests;
  const auto* device = inventory.device(index);
  bench::GpuIdentity target;
  if (device) {
    target = {device->vendor, bench::parsePciAddress(device->pciSlotName)};
    target.luid = device->luid;
  } else if (index < inventory.nvmlCount) {
    target.vendor = GpuVendor::Nvidia;
    target.pci = bench::parsePciAddress(nvmlPci);
  }
  const bool amd = target.vendor == GpuVendor::Amd;
  const bool useCuda = target.vendor == GpuVendor::Nvidia || target.vendor == GpuVendor::Unknown;
  unsigned cuda = bench::noGpu, vk = bench::noGpu, cl = bench::noGpu;
  std::string vkVersion, clVersion;
#ifdef AI_Z_ENABLE_CUDA
  if (useCuda) cuda = bench::matchGpu(target, bench::cudaDevices(), gpuCount == 1);
#endif
#ifdef AI_Z_ENABLE_VULKAN
  vk = bench::matchGpu(target, bench::vulkanDevices().identities, gpuCount == 1);
  vkVersion = bench::vulkanDevices().deviceVersion(vk);
#endif
#ifdef AI_Z_ENABLE_OPENCL
  cl = bench::matchGpu(target, bench::openClDevices().identities, gpuCount == 1, inventory.drm);
  clVersion = bench::openClDevices().deviceVersion(cl);
#endif
#ifdef AI_Z_HAS_LEVEL_ZERO_BENCH
  if (target.vendor == GpuVendor::Intel) tests = makeLevelZeroBenchmarks(target, gpuCount == 1);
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

GpuBenchmarks makeGpuBenchmarks(unsigned index, const GpuInventory& inventory, unsigned gpuCount) {
  const auto pci = index < inventory.nvmlCount ? readNvmlPciBusIdForGpu(index) : std::nullopt;
  return testsFor(index, inventory, gpuCount, pci.value_or(""));
}

std::vector<bench::DevicePlan> bench::catalog(const GpuInventory& inventory, std::string cpuName) {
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
                       testsFor(i, inventory, inventory.size(), gpu.pciSlotName)});
  }
  if (cpuName.empty()) cpuName = "unknown";
  auto& cpu = devices.emplace_back(DevicePlan{DevicePlan::Kind::Cpu, 0, std::move(cpuName), {}});
  cpu.tests.push_back({BenchMetric::MatMul, "CPU", makeOrtCpuMatMulBenchmark()});
  cpu.tests.push_back({BenchMetric::Memory, "CPU", makeOrtCpuMemoryBandwidthBenchmark()});
  return devices;
}

}  // namespace aiz
