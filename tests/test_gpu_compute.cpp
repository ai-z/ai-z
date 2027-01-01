#include "test_framework.h"

#include "../src/aiz/bench/gpu_benchmarks.h"
#include "../src/aiz/bench/gpu_devices.h"
#include "../src/aiz/bench/gpu_memory.h"
#include "../src/aiz/bench/gpu_identity.h"
#include "../src/aiz/bench/gpu_matrix.h"
#include "../src/aiz/bench/matmul_workload.h"
#include "../src/aiz/bench/native_inference.h"
#include "../src/aiz/bench/transfer_check.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace {
using namespace aiz;

TEST_CASE("VRAM occupancy distinguishes empty and full memory from inconsistent readings") {
  GpuSensors gpu;
  gpu.vramTotalGiB = 8;
  REQUIRE(!gpu.vramPercent());
  gpu.vramUsedGiB = 0;
  REQUIRE(gpu.vramPercent() == 0);
  gpu.vramUsedGiB = 8;
  REQUIRE(gpu.vramPercent() == 100);
  gpu.vramUsedGiB = 9;
  REQUIRE(!gpu.vramPercent());
  gpu.vramUsedGiB = -1;
  REQUIRE(!gpu.vramPercent());
  gpu.vramTotalGiB = std::numeric_limits<double>::infinity();
  gpu.vramUsedGiB = 1;
  REQUIRE(!gpu.vramPercent());
}

TEST_CASE("OpenCL device version excludes compiler and driver versions") {
  using bench::openClApiVersion;
  REQUIRE(openClApiVersion("OpenCL 2.0 AMD-APP (3686.0)") == "2.0");
  REQUIRE(openClApiVersion("OpenCL 3.0") == "3.0");
  REQUIRE(openClApiVersion("OpenCL C 1.2").empty());
  REQUIRE(openClApiVersion("OpenCL 2.").empty());
  REQUIRE(openClApiVersion("OpenCL 2.0.1").empty());
  REQUIRE(openClApiVersion("unknown").empty());
}

TEST_CASE("GPU matching uses PCI addresses across runtime permutations and visibility filters") {
  using namespace bench;
  const GpuIdentity nvidia{GpuVendor::Nvidia, parsePciAddress("00000000:0A:00.0")};
  const GpuIdentity amd{GpuVendor::Amd, parsePciAddress("0000:04:00.0")};
  const GpuIdentity second{GpuVendor::Nvidia, parsePciAddress("0000:02:00.0")};
  REQUIRE(nvidia.pci);
  REQUIRE(pciSlotName("00000000:0A:00.0") == "0000:0a:00.0");
  REQUIRE(pciSlotName("00010000:0A:1F.7") == "10000:0a:1f.7");
  REQUIRE(pciSlotName("invalid").empty());
  REQUIRE(nvidia.pci == parsePciAddress("0000:0a:00.0"));
  REQUIRE(!parsePciAddress("0000:0a:00"));
  REQUIRE(!parsePciAddress("0000:0a:00.8"));
  REQUIRE(matchGpu(nvidia, {amd, second, nvidia}, false) == 2);
  REQUIRE(matchGpu(amd, {amd}, false) == 0);
  REQUIRE(matchGpu(nvidia, {second}, false) == noGpu);
  REQUIRE(matchGpu(nvidia, {amd}, true) == noGpu);
  REQUIRE(matchGpu(nvidia, {second}, true) == noGpu);
  REQUIRE(matchGpu(nvidia, {nvidia, nvidia}, false) == noGpu);
  const GpuIdentity noAddress{GpuVendor::Nvidia, std::nullopt};
  REQUIRE(matchGpu(nvidia, {noAddress}, false) == noGpu);
  REQUIRE(matchGpu(nvidia, {noAddress}, true) == 0);
  REQUIRE(matchGpu(amd, {noAddress}, true) == noGpu);
}

TEST_CASE("Partial NVML visibility preserves distinct OS adapters in their original order") {
  const NvmlAdapter first{.name = "NVML card", .pciSlotName = "00000000:0A:00.0"};
  LinuxGpuDevice visible, hidden, amd;
  visible.vendor = hidden.vendor = GpuVendor::Nvidia;
  visible.pciSlotName = "0000:0a:00.0";
  hidden.pciSlotName = "0001:0a:00.0";
  amd.vendor = GpuVendor::Amd;
  const GpuInventory partial({first}, {amd, visible, hidden});
  REQUIRE(partial.size() == 3);
  REQUIRE(!partial.device(0));
  REQUIRE(partial.device(1)->vendor == GpuVendor::Amd);
  REQUIRE(partial.device(2)->pciSlotName == hidden.pciSlotName);

  // A missing identity could belong to the second card.
  const GpuInventory uncertain({first, NvmlAdapter{}}, {visible, hidden});
  REQUIRE(uncertain.drm.empty());
  hidden.pciSlotName.clear();
  const GpuInventory missing({first}, {hidden});
  REQUIRE(missing.drm.empty());

  visible.luid = 17;
  hidden.luid = 23;
  const GpuInventory windows({NvmlAdapter{.luid = 17}}, {visible, hidden});
  REQUIRE(windows.size() == 2);
  REQUIRE(windows.device(1)->luid == 23);
}

#ifdef AI_Z_ENABLE_CUDA
TEST_CASE("WDDM CUDA ordinals match DXGI adapters by LUID without NVML or PCI addresses") {
  dyn::cuda::Api api;
  api.cuDeviceGetCount = [](int* count) { *count = 2; return 0; };
  api.cuDeviceGet = [](int* device, int index) { *device = 1 - index; return 0; };
  api.cuDeviceGetLuid = [](char* data, unsigned* nodes, int device) {
    const std::uint64_t luid = 0x123400000000ULL + device;
    std::memcpy(data, &luid, sizeof(luid));
    *nodes = 1;
    return 0;
  };
  const bench::GpuIdentity dxgi{GpuVendor::Nvidia, {}, true, 0x123400000000ULL};
  REQUIRE(bench::matchGpu(dxgi, bench::enumerateCudaDevices(api), false) == 1);
  api.cuDeviceGetLuid = nullptr;
  REQUIRE(bench::matchGpu(dxgi, bench::enumerateCudaDevices(api), false) == bench::noGpu);
}
#endif

TEST_CASE("AMD OpenCL topology must be unique across PCI domains and visible devices") {
  using namespace bench;
  const LinuxGpuDevice first{.pciSlotName = "0001:89:00.0", .vendor = GpuVendor::Amd};
  const LinuxGpuDevice other{.pciSlotName = "0000:33:00.0", .vendor = GpuVendor::Amd};
  const LinuxGpuDevice collision{.pciSlotName = "0000:89:00.0", .vendor = GpuVendor::Amd};
  const LinuxGpuDevice missing{.vendor = GpuVendor::Amd};
  const GpuIdentity target{GpuVendor::Amd, parsePciAddress(first.pciSlotName)};
  const GpuIdentity partial{GpuVendor::Amd, PciAddress{0, 0x89, 0, 0}, false};
  const GpuIdentity second{GpuVendor::Amd, parsePciAddress(other.pciSlotName)};
  REQUIRE(matchGpu(target, {second, partial}, false, {first, other}) == 1);
  REQUIRE(matchGpu(second, {partial}, false, {first, other}) == noGpu);
  REQUIRE(matchGpu(target, {partial, partial}, false, {first, other}) == noGpu);
  REQUIRE(matchGpu(target, {partial}, false, {first, collision}) == noGpu);
  REQUIRE(matchGpu(target, {partial}, false, {first, missing}) == noGpu);
  REQUIRE(matchGpu(target, {target}, false, {first, collision}) == 0);
}

#ifdef AI_Z_ENABLE_VULKAN
TEST_CASE("Vulkan prefers a transfer-only queue over compute and graphics queues") {
  const VkQueueFamilyProperties graphics{VK_QUEUE_GRAPHICS_BIT, 1, 0, {}};
  const VkQueueFamilyProperties compute{VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT, 1, 0, {}};
  const VkQueueFamilyProperties copy{VK_QUEUE_TRANSFER_BIT, 1, 0, {}};
  const VkQueueFamilyProperties empty{VK_QUEUE_TRANSFER_BIT, 0, 0, {}};
  REQUIRE(bench::transferQueueFamily({graphics, compute, copy}) == 2);
  REQUIRE(bench::transferQueueFamily({copy, compute, graphics}) == 0);
  REQUIRE(bench::transferQueueFamily({empty, graphics, compute}) == 2);
  REQUIRE(bench::transferQueueFamily({empty, graphics}) == 1);
  REQUIRE(bench::transferQueueFamily({empty}) == bench::noGpu);
}
#endif

TEST_CASE("Intel benchmark rows exclude unrelated vendor backends") {
  const LinuxGpuDevice intel{.pciSlotName = "0000:01:00.0", .vendor = GpuVendor::Intel};
  const auto tests = makeGpuBenchmarks(0, {0, {intel}});
  unsigned native = 0, matrices = 0;
  for (const auto& test : tests) {
    REQUIRE(test.benchmark);
    if (test.backend == "oneAPI") {
      ++native;
      REQUIRE(test.title().find("Level Zero") != std::string::npos);
      if (bench::matrix::isGemm(test.metric)) ++matrices;
    } else {
      REQUIRE((test.backend == "Vulkan" || test.backend == "OpenCL"));
    }
  }
  REQUIRE(tests.size() == 18 + native);
#ifdef AI_Z_HAS_LEVEL_ZERO_BENCH
  REQUIRE(native == 12);
  REQUIRE(matrices == 3);
#else
  REQUIRE(native == 0);
#endif
}

TEST_CASE("Intel runtime identity requires an unambiguous adapter LUID") {
  using namespace bench;
  const GpuIdentity first{GpuVendor::Intel, std::nullopt, true, 0x123400000001ULL};
  const GpuIdentity other{GpuVendor::Intel, std::nullopt, true, 0x432100000001ULL};
  REQUIRE(matchGpu(first, {other, first}, false) == 1);
  REQUIRE(matchGpu(first, {other}, true) == noGpu);
  REQUIRE(matchGpu(first, {first, first}, false) == noGpu);
  REQUIRE(matchGpu(first, {{GpuVendor::Amd, std::nullopt, true, first.luid}}, true) == noGpu);
}

TEST_CASE("NVIDIA matrix rows belong to CUDA alone") {
  const LinuxGpuDevice nvidia{.pciSlotName = "ffff:fe:00.0", .vendor = GpuVendor::Nvidia};
  unsigned matrices = 0;
  for (const auto& test : makeGpuBenchmarks(0, {0, {nvidia}})) {
    if (!bench::matrix::isGemm(test.metric)) continue;
    ++matrices;
    REQUIRE(test.backend == "CUDA");
    REQUIRE(test.title().find("GEMM") != std::string::npos);
  }
  REQUIRE(matrices == 3);
}

TEST_CASE("Half precision probe distinguishes wider arithmetic from binary16 rounding") {
  auto bits = [](float value) {
    std::uint32_t word;
    std::memcpy(&word, &value, sizeof(word));
    return word;
  };
  REQUIRE(bench::halfProbeVerified(bits(16.0f + 1.0f / 256)));
  REQUIRE(bench::halfProbeVerified(bits(16.0f)));
  REQUIRE(!bench::halfProbeVerified(bits(10.0f + 6.0f * bench::halfProbeFactor)));
  REQUIRE(!bench::halfProbeVerified(0));
}

TEST_CASE("GEMM packing, output and rates cover BLAS and both Intel subgroup widths") {
  using namespace bench::matrix;
  for (const auto metric : {BenchMetric::GemmFp16, BenchMetric::GemmBf16, BenchMetric::GemmInt8}) {
    for (const auto width : {0u, 8u, 16u}) {
      const Plan plan{metric, width};
      REQUIRE(plan.steps() * plan.depth() == plan.n);
      if (width) {
        REQUIRE(plan.left(7, plan.depth() - 1) == 8 * plan.depth() - 1);
        REQUIRE(plan.right(plan.depth(), 1) == (plan.n + 1) * plan.depth());
        REQUIRE(plan.output(8, 1) == plan.n * 8 + 8);
      } else {
        REQUIRE(plan.left(7, 3) == plan.n * 3 + 7);
        REQUIRE(plan.right(3, 7) == plan.n * 7 + 3);
        REQUIRE(plan.output(8, 1) == plan.n + 8);
      }
      REQUIRE(plan.left(plan.n - 1, plan.n - 1) == plan.n * plan.n - 1);
      auto read = [&](unsigned offset) {
        const int value = width ? plan.expected(offset / (8 * plan.n) * 8 + offset % 8, offset / 8 % plan.n)
                                : plan.expected(offset % plan.n, offset / plan.n);
        if (plan.integer()) return static_cast<std::uint32_t>(value);
        const float f = static_cast<float>(value);
        std::uint32_t bits;
        std::memcpy(&bits, &f, sizeof(f));
        return bits;
      };
      const auto result = plan.result({0.01}, read);
      REQUIRE(result.ok);
      REQUIRE(std::abs(result.rate.value() - 17179.869184) < 1e-6);
      REQUIRE(!plan.result({0.01}, [&](unsigned i) { return read(i) ^ 1u; }).ok);
      REQUIRE(!plan.result({0}, read).ok);
      if (!plan.integer()) {
        REQUIRE(plan.expected(0, 0) == 4097);
        REQUIRE(!plan.result({0.01}, [&](unsigned i) { return i ? read(i) : 0x45800000u; }).ok); // 4096.0f
      }
    }
  }
}

TEST_CASE("cuBLAS TN packs the transpose of logical A and preserves logical B") {
  using namespace bench::matrix;
  const Plan tn{BenchMetric::GemmInt8, 0, true};
  const auto a = tn.input(true);
  const auto b = tn.input(false);
  for (auto row : {0u, 341u, 2047u}) {
    for (auto col : {1u, 32u, 1772u}) {
      int sum = 0;
      for (unsigned k = 0; k < tn.n; ++k)
        sum += static_cast<std::int8_t>(a[row * tn.n + k]) * static_cast<std::int8_t>(b[col * tn.n + k]);
      REQUIRE(sum == tn.expected(row, col));
    }
  }
}

TEST_CASE("Kernel timing excludes warmup, rejects bad samples and uses the median batch") {
  std::vector<int> calls;
  const std::array<double, 7> samples{0.040, 0.080, 0.006, 0.008, 0.005, 0.100, 0.007};
  const auto ignoreReset = [] {};
  std::size_t resetAfter = 0;
  const auto timing = bench::measureKernels([&](int count) {
    calls.push_back(count);
    return samples.at(calls.size() - 1);
  }, [&] { resetAfter = calls.size(); });
  REQUIRE(resetAfter == samples.size() - 1);
  REQUIRE((calls == std::vector<int>{2, 4, 10, 10, 10, 10, 10}));
  REQUIRE(timing.seconds == 0.007);
  REQUIRE(timing.dispatches == 10);
  REQUIRE(std::abs(timing.spreadPct - 100 * 0.095 / 0.007) < 1e-8);
  REQUIRE(!bench::measureKernels([](int) { return 0.0; }, ignoreReset).valid());
  REQUIRE(!bench::measureKernels([](int count) {
    return count == bench::minDispatches ? std::numeric_limits<double>::quiet_NaN() : 0.1;
  }, ignoreReset).valid());
  int total = 0;
  const auto fast = bench::measureKernels([&](int count) {
    total += count;
    return 1e-8;
  }, ignoreReset);
  REQUIRE(fast.dispatches == 256);
  REQUIRE(total == 2046 + 5 * 256);
}

TEST_CASE("A dropped final dispatch cannot reuse verified warmup output") {
  bench::Sample output{};
  bool finalBatch = false;
  const auto timing = bench::measureKernels([&](int) {
    if (!finalBatch) {
      for (unsigned i = 0; i < output.size(); ++i)
        output[i] = static_cast<uint32_t>(bench::expectedDot(bench::sampleId(i), 8));
    }
    return 0.1;
  }, [&] {
    REQUIRE(bench::verified(BenchMetric::Int8, output));
    output.front() = bench::unwritten;
    finalBatch = true;
  });
  REQUIRE(timing.valid());
  REQUIRE(!bench::computeResult(BenchMetric::Int8, timing, output, false).ok);
}

TEST_CASE("Each GPU compute backend has one entry per measurement, including disabled builds") {
  const auto tests = makeGpuBenchmarks(0, {0, {}});
  for (const auto* backend : {"CUDA", "OpenCL", "Vulkan"}) {
    for (auto metric : {BenchMetric::Pcie, BenchMetric::VramRead, BenchMetric::VramWrite, BenchMetric::VramCopy,
                        BenchMetric::Fp16, BenchMetric::Fp32, BenchMetric::Fp64, BenchMetric::Int8, BenchMetric::Int4}) {
      const auto count = std::count_if(tests.begin(), tests.end(), [&](const auto& test) {
        return test.metric == metric && test.backend == backend && test.benchmark != nullptr;
      });
      REQUIRE(count == 1);
    }
  }
  REQUIRE(makeOrtCpuMemoryBandwidthBenchmark()->isAvailable());
}

TEST_CASE("Compute rates count only timed operations and require a matching checksum") {
  // The four sampled IDs retain the original floating-point seeds, 0..3.
  REQUIRE(bench::sampleId(0) == 0);
  REQUIRE(bench::sampleId(1) == 87381);
  REQUIRE(bench::sampleId(2) == 174762);
  REQUIRE(bench::sampleId(3) == bench::workItems - 1);
  const bench::Sample fp16{0x45206000, 0x4560a000, 0x45907000, 0x45b09000};
  const bench::Sample fp32{0x450deba0, 0x4546c436, 0x457f9ccb, 0x459c3ab0};
  const bench::Sample fp64{0xb7e52bd8, 0xb7a669da, 0xb899e9f7, 0xb6a39778};
  const bench::Sample int4{1552, 323, 376, 450};
  const bench::Sample int8{13113, std::uint32_t(-70686), 273641, 103050};
  REQUIRE(bench::verified(BenchMetric::Fp16, fp16));
  REQUIRE(bench::verified(BenchMetric::Fp64, fp64));
  REQUIRE(!bench::verified(BenchMetric::Fp64, fp32));
  REQUIRE(!bench::verified(BenchMetric::Fp32, fp64));
  REQUIRE(!bench::verified(BenchMetric::Fp64, {}));
  const auto f = bench::computeResult(BenchMetric::Fp32, {0.01}, fp32, false);
  const auto b = bench::computeResult(BenchMetric::Int8, {0.01}, int8, false);
  const auto n = bench::computeResult(BenchMetric::Int4, {0.01}, int4, true);
  REQUIRE(f.ok);
  REQUIRE(b.ok);
  REQUIRE(n.ok);
  REQUIRE(std::abs(f.rate.value() - 536.870912) < 1e-6);
  REQUIRE(f.rate == b.rate);
  const auto twice = bench::computeResult(BenchMetric::Fp32, {0.01, 20, 3.5}, fp32, false);
  REQUIRE(twice.rate.value() == 2 * f.rate.value());
  REQUIRE(twice.summary.find("median of 5 x 20, 3.5% timing spread") != std::string::npos);
  REQUIRE(n.rate.value() == 2 * b.rate.value());
  REQUIRE(n.emulated);
  REQUIRE(n.summary.find("GOPS (emulated)") != std::string::npos);
  REQUIRE(f.summary.find("GFLOPS") != std::string::npos);
  REQUIRE(!bench::computeResult(BenchMetric::Fp32, {0}, fp32, false).ok);
  REQUIRE(!bench::computeResult(BenchMetric::Fp32, {std::numeric_limits<double>::infinity()}, fp32, false).ok);
  REQUIRE(!bench::computeResult(BenchMetric::Int4, {0.01}, int8, true).ok);
  auto corrupt = fp32;
  corrupt[3] = 0x7fc00000;
  REQUIRE(!bench::computeResult(BenchMetric::Fp32, {0.01}, corrupt, false).ok);
}

TEST_CASE("VRAM bandwidth verifies the entire read loop and counts both sides of a copy") {
  namespace vram = bench::vram;
  const vram::Plan read(BenchMetric::VramRead), write(BenchMetric::VramWrite), copy(BenchMetric::VramCopy);
  REQUIRE(read.bytes() == (256u << 20));
  REQUIRE(read.scratchBytes() == (4u << 20));
  REQUIRE(copy.scratchBytes() == copy.bytes());
  REQUIRE(write.sampleOffset(2) == write.bytes() - 16);
  REQUIRE(read.sampleOffset(2) == read.scratchBytes() - 16);
  // Independent reference samples at the beginning, middle and end. Each
  // read checksum incorporates all 64 vectors assigned to that work item.
  vram::Samples sums{{
      {0x47800040, 0xa48000c0, 0x81800140, 0x488001c0},
      {0x20000040, 0xe00000c0, 0xa0000140, 0xe00001c0},
      {0x6aa19400, 0xa08d6300, 0x11d47200, 0x82453600},
  }};
  vram::Samples data{{
      {1, 3, 5, 7},
      {0xd8800001, 0x3b800003, 0x1e800005, 0x97800007},
      {0x12c88650, 0xf114358c, 0x7a4d51c8, 0x072b14d8},
  }};
  const auto r = vram::result(read, {0.01}, sums);
  const auto w = vram::result(write, {0.01}, data);
  const auto c = vram::result(copy, {0.01}, data);
  REQUIRE(r.ok);
  REQUIRE(w.ok);
  REQUIRE(c.ok);
  REQUIRE(std::abs(r.rate.value() - 268.435456) < 1e-6);
  REQUIRE(w.rate == r.rate);
  REQUIRE(vram::result(read, {0.01, 20}, sums).rate.value() == 2 * r.rate.value());
  REQUIRE(c.rate.value() == 2 * w.rate.value());
  REQUIRE(c.summary.find("GB/s (256 MiB, read + write)") != std::string::npos);
  REQUIRE(!vram::result(copy, {0}, data).ok);
  REQUIRE(!vram::result(read, {std::numeric_limits<double>::infinity()}, sums).ok);
  sums[1][2] ^= 1;
  data[2][3] ^= 1;
  REQUIRE(!vram::result(read, {0.01}, sums).ok);
  REQUIRE(!vram::result(write, {0.01}, data).ok);
  REQUIRE(!vram::result(copy, {0.01}, data).ok);
}

TEST_CASE("VRAM plans respect allocation limits and reject undersized buffers") {
  namespace vram = bench::vram;
  const vram::Plan capped(BenchMetric::VramCopy, (128u << 20) + 4096);
  REQUIRE(capped.bytes() == (128u << 20));
  REQUIRE(capped.scratchBytes() == capped.bytes());
  const vram::Plan tooSmall(BenchMetric::VramRead, 64u << 20);
  REQUIRE(!vram::result(tooSmall, {0.01}, {}).ok);
}

TEST_CASE("VRAM copy releases a partial allocation before retrying the smaller pair") {
  namespace vram = bench::vram;
  std::size_t used = 0, data = 0, scratch = 0;
  const auto plan = vram::allocateBuffers(BenchMetric::VramCopy, data, scratch,
      [&](std::size_t& handle, std::size_t bytes) {
        if (used + bytes > vram::targetBytes) return false;
        used += bytes;
        handle = bytes;
        return true;
      }, [&](std::size_t handle) { used -= handle; });
  REQUIRE(plan.bytes() == vram::minimumBytes);
  REQUIRE(data == plan.bytes());
  REQUIRE(scratch == plan.bytes());
  REQUIRE(used == data + scratch);
}

TEST_CASE("PCIe checks detect missing pages and incomplete transfers") {
  std::array<unsigned char, 8192> data{};
  REQUIRE(!bench::verifyTransfer(data.data(), data.size()));
  bench::prepareTransfer(data.data(), data.size());
  REQUIRE(bench::verifyTransfer(data.data(), data.size()));
  data[4096] = data[0];
  REQUIRE(!bench::verifyTransfer(data.data(), data.size()));
  bench::prepareTransfer(data.data(), data.size());
  data[256] ^= 1;
  REQUIRE(!bench::verifyTransfer(data.data(), data.size()));
  bench::prepareTransfer(data.data(), data.size());
  data.back() = 0;
  REQUIRE(!bench::verifyTransfer(data.data(), data.size()));
  REQUIRE(!bench::verifyTransfer(nullptr, 0));
  std::vector<unsigned char> large((257 * bench::transferPage) + 2);
  bench::prepareTransfer(large.data(), large.size());
  REQUIRE(bench::verifyTransfer(large.data(), large.size()));
  std::copy_n(large.begin(), bench::transferPage, large.begin() + 256 * bench::transferPage);
  REQUIRE(!bench::verifyTransfer(large.data(), large.size()));
}

TEST_CASE("Inference lists native implementations next to their portable baseline") {
  using namespace bench;
  for (auto vendor : {GpuVendor::Amd, GpuVendor::Intel, GpuVendor::Nvidia}) {
    const LinuxGpuDevice device{.pciSlotName = "0000:ab:00.0", .vendor = vendor};
    const auto tests = makeGpuBenchmarks(0, {0, {device}}, BenchCategory::Inference);
    std::string native;
#ifdef AI_Z_HAS_LEVEL_ZERO_BENCH
    if (vendor == GpuVendor::Intel) native = "oneAPI";
#endif
#if defined(AI_Z_PLATFORM_LINUX) && defined(AI_Z_ENABLE_HIP)
    if (vendor == GpuVendor::Amd) native = "ROCm";
#endif
    REQUIRE(tests.size() == (native.empty() ? 24u : 51u));
    unsigned index = 0;
    for (auto metric : inferenceMetrics) {
      REQUIRE(describe(metric).category == BenchCategory::Inference);
      if (!native.empty()) {
        REQUIRE(tests[index].metric == metric);
        REQUIRE(tests[index].benchmark);
        REQUIRE(tests[index].backend == native);
        ++index;
      }
      if (!fp16Prefill(metric)) {
        REQUIRE(tests[index].metric == metric);
        REQUIRE(tests[index].benchmark);
        REQUIRE(tests[index].backend == "OpenCL");
        ++index;
      }
    }
    REQUIRE(index == tests.size());
  }
}

TEST_CASE("FP16 prefill packs all eight tiles for rocBLAS and both XMX widths") {
  using namespace bench;
  for (auto metric : {BenchMetric::Fp16Prefill, BenchMetric::StreamedFp16Prefill, BenchMetric::OverlapFp16Prefill}) {
    auto p = matMulPlan(metric);
    REQUIRE(p.fp16);
    REQUIRE(p.steps() == 8);
    REQUIRE(p.stepBytes() == (4u << 20));
    REQUIRE(p.deviceWeightBytes() == ((p.overlap ? 8u : p.uploads ? 4u : 32u) << 20));
    REQUIRE(inferenceMemoryUnavailable(metric, true, SIZE_MAX).empty() == (p.uploads == 0));
    REQUIRE(!inferenceMemoryUnavailable(metric, false, p.deviceWeightBytes() - 1).empty());
    p.rows = p.depth = 32;
    p.cols = 256;
    const MatMulWorkload work(p, true);
    for (unsigned sg : {0u, 8u, 16u}) {
      const ProjectionLayout layout{p, sg};
      std::vector<std::uint16_t> a, b;
      layout.pack(work, a, b);
      constexpr std::uint16_t half[]{0xc000, 0xbc00, 0, 0x3c00};
      std::vector<float> out(p.outputSize());
      std::vector<std::uint8_t> device(p.deviceWeightBytes()), host(p.weightBytes());
      InferenceBuffers buf{a.data(), device.data(), out.data(), nullptr, host.data()};
      for (unsigned i = 0; i < p.steps(); ++i) {
        const ProjectionStep step(buf, p, i, sg != 0);
        REQUIRE(step.a == a.data());
        REQUIRE(step.b == device.data() + (p.overlap ? i % 2 : p.uploads ? 0 : i) * p.stepBytes());
        REQUIRE(step.upload == (p.uploads ? host.data() + i * p.stepBytes() : nullptr));
        REQUIRE(step.out == out.data() + i * p.tileCols() * (sg ? p.rows : 1));
        const matrix::Plan reference{BenchMetric::GemmFp16, sg};
        for (unsigned k = 0; k < p.depth; ++k) {
          for (unsigned row = 0; row < p.rows; ++row) {
            const auto offset = !sg ? row * p.depth + k :
                reference.left(row, k) - row / 8 * 8 * (reference.n - p.depth);
            REQUIRE(a[offset] == half[matrix::element(row, k) + 2]);
          }
          for (unsigned col = 0; col < p.tileCols(); ++col) {
            const auto offset = !sg ? col * p.depth + k :
                reference.right(k, col) - k / 16 * 16 * (reference.n - p.tileCols());
            REQUIRE(b[i * p.tileCols() * p.depth + offset] == half[p.weight(0, k, i * p.tileCols() + col) + 2]);
          }
        }
      }
      if (sg) {
        unsigned offset = 0;
        for (unsigned i = 0; i < p.tiles; ++i)
          for (unsigned row = 0; row < p.rows; row += 8)
            for (unsigned col = 0; col < p.tileCols(); ++col)
              for (unsigned r = 0; r < 8; ++r)
                REQUIRE(layout.output(row + r, i * p.tileCols() + col) == offset++);
      }
    }
    const auto result = work.result({0.001, 1}, "test", true);
    REQUIRE(result.workload.find("FP16 inputs, FP32 accumulation") != std::string::npos);
    REQUIRE((result.workload.find("pinned") != std::string::npos) == (p.uploads > 0));
  }
}

TEST_CASE("Inference pairs use identical GPU work with a bounded streaming buffer") {
  using namespace bench;
  const LinuxGpuDevice device{.pciSlotName = "0000:ab:00.0", .vendor = GpuVendor::Nvidia, .name = "Test GPU"};
  const auto devices = catalog({0, {device}}, "Test CPU", BenchCategory::Inference);
  REQUIRE(devices.size() == 2);
  REQUIRE(devices[0].tests.size() == 24);
  REQUIRE(devices[1].tests.size() == 4);
  for (const auto& entry : devices) {
    for (const auto& test : entry.tests) {
      REQUIRE(describe(test.metric).category == BenchCategory::Inference);
      REQUIRE(test.benchmark);
      if (entry.kind == DevicePlan::Kind::Cpu) {
        const auto plan = matMulPlan(test.metric);
        REQUIRE(!plan.uploads);
        REQUIRE(plan.layers == 1);
      } else REQUIRE(test.backend == "OpenCL");
    }
  }

  for (auto [local, streamed] : {std::pair{BenchMetric::LargeDecode, BenchMetric::StreamedDecode},
                                 std::pair{BenchMetric::LargePrefill, BenchMetric::StreamedPrefill},
                                 std::pair{BenchMetric::ResidentLayers, BenchMetric::StreamedLayers}}) {
    const auto resident = matMulPlan(local);
    const auto stream = matMulPlan(streamed);
    REQUIRE(stream.depth == 4096);
    REQUIRE(stream.cols == 4096);
    REQUIRE(stream.rows == (local == BenchMetric::LargePrefill ? 128u : 1u));
    REQUIRE(stream.layers == (local == BenchMetric::ResidentLayers ? 3u : 1u));
    REQUIRE(stream.deviceWeightBytes() == (stream.layers == 1 ? 8u : 64u) * 1024 * 1024);
    REQUIRE(resident.deviceWeightBytes() == stream.weightBytes());
    REQUIRE(stream.deviceWeightBytes() * stream.steps() == stream.weightBytes());
    REQUIRE(resident.steps() == stream.steps());
    REQUIRE(resident.outputSize() == stream.outputSize());
    for (unsigned step = 0; step < stream.steps(); ++step) {
      const auto src = resident.offsets(step);
      const auto dst = stream.offsets(step);
      REQUIRE(dst.hostWeight == step * stream.deviceWeightBytes() / sizeof(float));
      REQUIRE(src.deviceWeight == dst.hostWeight);
      REQUIRE(dst.deviceWeight == 0);
      REQUIRE(src.input == dst.input);
      REQUIRE(src.output == dst.output);
      if (stream.layers == 1) {
        REQUIRE(dst.input == 0);
        REQUIRE(dst.output == stream.rows * stream.depth + step * 512);
      } else {
        REQUIRE(dst.input == step * stream.depth);
        REQUIRE(dst.output == dst.input + stream.depth);
      }
    }
  }
}

TEST_CASE("Projection verification detects missing tiles, stale layers and invalid timings") {
  // Exercise the same offsets and transposed packing on small CPU fixtures.
  for (const auto plan : {bench::MatMulPlan{4, 64, 128, 1, 4, 4}, bench::MatMulPlan{1, 64, 64, 3, 1, 3}}) {
    const bench::MatMulWorkload work(plan, true);
    std::vector<float> data(work.a.size() + plan.outputSize());
    std::copy(work.a.begin(), work.a.end(), data.begin());
    for (unsigned step = 0; step < plan.steps(); ++step) {
      const auto offsets = plan.offsets(step);
      for (unsigned row = 0; row < plan.rows; ++row)
        for (unsigned col = 0; col < plan.tileCols(); ++col)
          for (unsigned k = 0; k < plan.depth; ++k)
            data[offsets.output + row * plan.cols + col] += data[offsets.input + row * plan.depth + k] *
                work.b[offsets.hostWeight + col * plan.depth + k];
    }
    const auto* output = data.data() + work.a.size();
    REQUIRE(work.verified(output));
    for (unsigned step = 0; step < plan.steps(); ++step) {
      auto& value = data[plan.offsets(step).output + plan.tileCols() - 1];
      const auto saved = value;
      value = std::numeric_limits<float>::quiet_NaN();
      REQUIRE(!work.verified(output));
      value = saved;
    }
    const auto result = work.result({0.001, 1}, "test");
    REQUIRE(result.ok);
    REQUIRE(result.rate == 2.0 * plan.rows * plan.depth * plan.cols * plan.layers / 0.001 / 1e9);
    REQUIRE(result.summary.find(plan.layers > 1 ? "us/chain" : "us/projection") != std::string::npos);
    REQUIRE(result.workload.find("uploads") != std::string::npos);
    REQUIRE(!work.result({0, 1}, "test").ok);
    REQUIRE(!work.result({0.001, 0}, "test").ok);
  }
}

TEST_CASE("Partial offload retains the requested prefix and reuses only staging slots") {
  using M = BenchMetric;
  for (const auto sweep : {std::array{M::LargeDecode, M::Decode75, M::Decode50, M::Decode25, M::StreamedDecode},
                           std::array{M::LargePrefill, M::Prefill75, M::Prefill50, M::Prefill25, M::StreamedPrefill}}) {
    for (unsigned i = 0; i < sweep.size(); ++i) {
      const auto plan = bench::matMulPlan(sweep[i]);
      REQUIRE(plan.rows == (sweep.front() == M::LargeDecode ? 1u : 128u));
      REQUIRE(plan.steps() == 8);
      REQUIRE(plan.uploads == 2 * i);
      REQUIRE(plan.residentBytes() == (64u - i * 16u) << 20);
      REQUIRE(plan.deviceWeightBytes() == plan.residentBytes() + (i ? 8u << 20 : 0));
      for (unsigned step = 0; step < plan.steps(); ++step) {
        const auto offsets = plan.offsets(step);
        REQUIRE(plan.upload(step) == (step >= 8 - i * 2));
        REQUIRE(offsets.deviceWeight * sizeof(float) == std::min(plan.residentBytes(), step * plan.stepBytes()));
      }
    }
  }
  for (auto metric : {M::OverlapDecode, M::OverlapPrefill}) {
    const auto plan = bench::matMulPlan(metric);
    REQUIRE(plan.overlap);
    REQUIRE(plan.deviceWeightBytes() == (16u << 20));
    for (unsigned step = 0; step < plan.steps(); ++step) {
      REQUIRE(plan.upload(step));
      REQUIRE(plan.offsets(step).deviceWeight * sizeof(float) == step % 2 * plan.stepBytes());
      REQUIRE(plan.offsets(step).hostWeight * sizeof(float) == step * plan.stepBytes());
    }
  }
}

TEST_CASE("CPU layer prefixes feed the resident GPU suffix at the correct activation") {
  for (auto metric : {BenchMetric::CpuOneLayer, BenchMetric::CpuTwoLayers}) {
    auto plan = bench::matMulPlan(metric);
    REQUIRE(plan.cpuLayers == (metric == BenchMetric::CpuOneLayer ? 1u : 2u));
    REQUIRE(plan.deviceWeightBytes() == (3 - plan.cpuLayers) * (64u << 20));
    plan.depth = plan.cols = 64;
    const bench::MatMulWorkload work(plan, true);
    std::vector<float> data(plan.outputSize());
    work.runCpuLayers(data.data());
    const auto boundary = plan.offsets(plan.firstGpuStep());
    REQUIRE(boundary.input == plan.cpuLayers * plan.cols);
    REQUIRE(boundary.deviceWeight == 0);
    REQUIRE(boundary.hostWeight == plan.cpuLayers * plan.cols * plan.depth);
    std::vector<float> input(plan.depth), weights(plan.deviceWeightBytes() / sizeof(float));
    bench::InferenceBuffers buf{input.data(), weights.data(), data.data()};
    for (unsigned i = plan.cpuLayers; i < plan.layers; ++i) {
      const bench::ProjectionStep step(buf, plan, i);
      REQUIRE(step.a == (i == plan.cpuLayers ? input.data() : data.data() + (i - 1) * plan.cols));
      REQUIRE(step.b == weights.data() + (i - plan.cpuLayers) * plan.cols * plan.depth);
      REQUIRE(step.out == data.data() + i * plan.cols);
      REQUIRE(!step.upload);
    }
    REQUIRE(std::equal(data.begin(), data.begin() + boundary.input, work.layerReference.begin()));
    REQUIRE(!work.verified(data.data()));
    std::copy(work.layerReference.begin() + boundary.input, work.layerReference.end(), data.begin() + boundary.input);
    REQUIRE(work.verified(data.data()));
    ++data[boundary.input - 1];
    REQUIRE(!work.verified(data.data()));
  }
}

TEST_CASE("Packed GEMV represents both signed extremes and uses a scale per group") {
  for (auto metric : {BenchMetric::GemvInt4, BenchMetric::GemvInt8}) {
    const auto bits = bench::gemvBits(metric);
    const bench::QuantizedGemv work(bits);
    REQUIRE(work.packed.size() == (bits == 4 ? 8u : 16u) * 1024 * 1024);
    REQUIRE(work.scales.size() == work.width * work.width / 32);
    const int sign = 1 << (bits - 1);
    bool minimum = false, maximum = false;
    for (auto col : {0u, 127u, work.width - 1}) {
      float sum = 0;
      for (unsigned k = 0; k < work.width; ++k) {
        const auto i = col * work.width + k;
        const int byte = work.packed[i * bits / 8];
        const int code = bits == 8 ? byte : k % 2 ? byte >> 4 : byte & 15;
        const int q = code >= sign ? code - sign * 2 : code;
        minimum |= q == -sign;
        maximum |= q == sign - 1;
        const auto h = work.activations[k];
        const float input = std::ldexp(float(1024 + (h & 1023)), int((h >> 10) & 31) - 25);
        sum += (h >> 15 ? -input : input) * q * work.scales[i / 32];
      }
      REQUIRE(sum == work.expected[col]);
    }
    REQUIRE(minimum);
    REQUIRE(maximum);
  }
}

TEST_CASE("KV attention counts the full cache and checks every feature") {
  using namespace bench;
  unsigned index = 0;
  const unsigned lengths[]{4096, 16384, 32768, 131072};
  for (auto m : {BenchMetric::Attention4K, BenchMetric::Attention16K, BenchMetric::Attention32K, BenchMetric::Attention128K}) {
    REQUIRE(attentionTokens(m) == lengths[index]);
    REQUIRE(Attention::cacheBytes(attentionTokens(m)) == lengths[index] * 512);
    REQUIRE(std::string_view(describe(m).unit()) == "GB/s");
    ++index;
  }
  const Attention work(64);
  std::array<float, Attention::width> output{};
  REQUIRE(!work.verified(output.data()));
  std::copy(work.expected.begin(), work.expected.end(), output.begin());
  REQUIRE(work.verified(output.data()));
  output.back() += 0.001f;
  REQUIRE(!work.verified(output.data()));
  output.back() = std::numeric_limits<float>::quiet_NaN();
  REQUIRE(!work.verified(output.data()));
}

TEST_CASE("Opt-in GPU arithmetic, VRAM, PCIe and inference checks") {
  // AI_Z_TEST_GPU_BACKEND=CUDA, ROCm, oneAPI, Vulkan or OpenCL. Required metrics include
  // packed fallbacks. FP64 can be unsupported on a real device.
  const char* backend = std::getenv("AI_Z_TEST_GPU_BACKEND");
  if (!backend || !*backend) return;
  unsigned ran = 0;
  const auto inventory = detectBenchmarkGpus();
  unsigned index = 0;
  if (const char* slot = std::getenv("AI_Z_TEST_GPU_PCI"); slot && *slot) {
    const auto pci = bench::parsePciAddress(slot);
    REQUIRE(pci);
    index = bench::noGpu;
    for (unsigned i = 0; i < inventory.size(); ++i) {
      const auto* dev = inventory.device(i);
      const auto address = dev ? dev->pciSlotName : inventory.nvml[i].pciSlotName;
      if (bench::parsePciAddress(address) != pci) continue;
      REQUIRE(index == bench::noGpu);
      index = i;
    }
    REQUIRE(index != bench::noGpu);
  }
  const std::string_view requested = std::string_view(backend) == "HIP" ? "ROCm" : backend;
  unsigned matrices = 0;
  bool nativeInt8 = false;
  for (const auto& test : makeGpuBenchmarks(index, inventory)) {
    if (test.backend != requested) continue;
    if (bench::matrix::isGemm(test.metric) && !test.benchmark->isAvailable()) continue;
    if ((test.metric == BenchMetric::Fp64 || test.metric == BenchMetric::Pcie) &&
        !test.benchmark->isAvailable()) continue;
    REQUIRE(test.benchmark->isAvailable());
    if (test.backend == "Vulkan" || test.backend == "OpenCL" || test.backend == "oneAPI") {
      REQUIRE(!test.version.empty());
      REQUIRE(test.title().starts_with(test.backend + " " + test.version + " "));
    }
    const auto result = test.benchmark->run();
    REQUIRE(result.ok);
    REQUIRE(result.rate.value() > 0);
    REQUIRE(std::isfinite(result.rate.value()));
    if (test.metric == BenchMetric::Int8) nativeInt8 = !result.emulated;
    if (test.metric == BenchMetric::Pcie) {
      REQUIRE(result.txGBps.value() > 0);
      REQUIRE(std::isfinite(result.txGBps.value()));
    } else if (bench::matrix::isGemm(test.metric)) {
      REQUIRE(!result.emulated);
      ++matrices;
    } else {
      ++ran;
    }
  }
  REQUIRE(ran >= 7);
  if (requested == "OpenCL" || requested == "ROCm" || requested == "oneAPI") {
    unsigned measurements = 0;
    for (const auto& test : makeGpuBenchmarks(index, inventory, BenchCategory::Inference)) {
      if (test.backend != requested || !test.benchmark->isAvailable()) continue;
      ++measurements;
      const auto result = test.benchmark->run();
      REQUIRE(result.ok);
      REQUIRE(result.rate.value() > 0);
      REQUIRE(std::isfinite(result.rate.value()));
      const auto timer = test.metric == BenchMetric::DecodeProjection || test.metric == BenchMetric::PrefillProjection
                         ? "device-timed" : "host elapsed";
      REQUIRE(result.workload.find(timer) != std::string::npos);
      if (bench::fp16Prefill(test.metric))
        REQUIRE(result.workload.find(requested == "oneAPI" ? "XMX DPAS" : "rocBLAS") != std::string::npos);
      if (!bench::gemvBits(test.metric) && !bench::attentionTokens(test.metric) && bench::matMulPlan(test.metric).uploads)
        REQUIRE(result.workload.find(requested == "OpenCL" ? "pageable" : "pinned") != std::string::npos);
    }
    if (const auto* required = std::getenv("AI_Z_TEST_GPU_INFERENCE"); required && std::string_view(required) == "1")
      REQUIRE(measurements == (requested == "OpenCL" ? 24u : 27u));
  }
  if (const auto* required = std::getenv("AI_Z_TEST_GPU_LLM"); required && std::string_view(required) == "1") {
    unsigned count = 0;
    for (auto category : {BenchCategory::Projections, BenchCategory::Streaming, BenchCategory::Attention,
                          BenchCategory::Blocks}) {
      for (const auto& test : makeGpuBenchmarks(index, inventory, category)) {
        if (test.backend != requested) continue;
        REQUIRE(test.benchmark->isAvailable());
        const auto result = test.benchmark->run();
        REQUIRE(result.ok);
        REQUIRE(result.rate.value() > 0);
        REQUIRE(std::isfinite(result.rate.value()));
        REQUIRE(result.workload.find("host elapsed") != std::string::npos);
        REQUIRE(result.summary.find("spread") != std::string::npos);
        if (category == BenchCategory::Projections) {
          REQUIRE(result.summary.find("M=512") != std::string::npos);
          REQUIRE(result.summary.find("p95") != std::string::npos);
        }
        if (category == BenchCategory::Blocks) REQUIRE(result.summary.find("ms/block") != std::string::npos);
        ++count;
      }
    }
    REQUIRE(count == 41);
  }
  if (const char* requireMatrix = std::getenv("AI_Z_TEST_GPU_MATRIX");
      requireMatrix && std::string_view(requireMatrix) == "1") REQUIRE(matrices == 3);
  if (const char* requireDot = std::getenv("AI_Z_TEST_GPU_NATIVE_INT8");
      requireDot && std::string_view(requireDot) == "1") REQUIRE(nativeInt8);
}
}  // namespace

TEST_CASE("The benchmark catalog uses typed adapter identities and a single CPU suite") {
  aiz::LinuxGpuDevice device;
  device.vendor = aiz::GpuVendor::Intel;
  device.name = "GPU4: Example (A:B) - Model";
  device.pciSlotName = "0000:ab:00.0";
  const auto catalog = aiz::bench::catalog({0, {device}}, "CPU0: Example");
  REQUIRE(catalog.size() == 2);
  REQUIRE(catalog[0].kind == aiz::bench::DevicePlan::Kind::Gpu);
  REQUIRE(catalog[0].index == 0);
  REQUIRE(catalog[0].name == device.name);
  REQUIRE(!catalog[0].tests.empty());
  REQUIRE(catalog[1].kind == aiz::bench::DevicePlan::Kind::Cpu);
  REQUIRE(catalog[1].name == "CPU0: Example");
  REQUIRE(catalog[1].tests.size() == 2);
  REQUIRE(catalog[1].tests[0].metric == aiz::BenchMetric::MatMul);
  REQUIRE(catalog[1].tests[1].metric == aiz::BenchMetric::Memory);
  REQUIRE(aiz::bench::catalog({0, {}}, "").size() == 1);
}

#if defined(AI_Z_ENABLE_OPENCL)
#include "../src/aiz/bench/opencl_helpers.h"

namespace {
cl_ulong eventStart = 0, eventEnd = 0;
cl_event firstEvent = reinterpret_cast<cl_event>(&eventStart), lastEvent = reinterpret_cast<cl_event>(&eventEnd);
cl_int CL_API_CALL profilingStub(cl_event event, cl_profiling_info key, size_t, void* output, size_t*) {
  if (!eventStart || event != (key == CL_PROFILING_COMMAND_START ? firstEvent : lastEvent))
    return CL_PROFILING_INFO_NOT_AVAILABLE;
  *static_cast<cl_ulong*>(output) = key == CL_PROFILING_COMMAND_START ? eventStart : eventEnd;
  return CL_SUCCESS;
}
}  // namespace

TEST_CASE("OpenCL timing rejects unreadable, reversed and empty event intervals") {
  aiz::dyn::opencl::Api cl;
  cl.clGetEventProfilingInfo = profilingStub;
  std::string error;
  eventStart = 0;
  REQUIRE(!aiz::bench::eventSeconds(cl, firstEvent, lastEvent, error));
  REQUIRE(error.find("CL_PROFILING_INFO_NOT_AVAILABLE") != std::string::npos);
  eventStart = 2000;
  eventEnd = 1999;
  REQUIRE(!aiz::bench::eventSeconds(cl, firstEvent, lastEvent, error));
  eventEnd = 2000;
  REQUIRE(!aiz::bench::eventSeconds(cl, firstEvent, lastEvent, error));
  eventEnd += 1000000000;
  REQUIRE(aiz::bench::eventSeconds(cl, firstEvent, lastEvent, error) == 1.0);
}
#endif

#if defined(AI_Z_ENABLE_VULKAN)
#include "../src/aiz/bench/vulkan_helpers.h"

TEST_CASE("Vulkan benchmark failures identify the driver result") {
  REQUIRE(aiz::bench::vkErrToString(VK_ERROR_DEVICE_LOST) == "VK_ERROR_DEVICE_LOST");
  REQUIRE(aiz::bench::vkErrToString(static_cast<VkResult>(-13)) == "VK_ERROR(-13)");
}
#endif
