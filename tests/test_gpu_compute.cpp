#include "test_framework.h"

#include "../src/aiz/bench/gpu_benchmarks.h"
#include "../src/aiz/bench/gpu_devices.h"
#include "../src/aiz/bench/gpu_memory.h"
#include "../src/aiz/bench/gpu_identity.h"
#include "../src/aiz/bench/transfer_check.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace {
using namespace aiz;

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

TEST_CASE("Kernel timing excludes warmup, rejects bad samples and uses the median batch") {
  std::vector<int> calls;
  const std::array<double, 7> samples{0.040, 0.080, 0.006, 0.008, 0.005, 0.100, 0.007};
  const auto timing = bench::measureKernels([&](int count) {
    calls.push_back(count);
    return samples.at(calls.size() - 1);
  });
  REQUIRE((calls == std::vector<int>{2, 4, 10, 10, 10, 10, 10}));
  REQUIRE(timing.seconds == 0.007);
  REQUIRE(timing.dispatches == 10);
  REQUIRE(std::abs(timing.spreadPct - 100 * 0.095 / 0.007) < 1e-8);
  REQUIRE(!bench::measureKernels([](int) { return 0.0; }).valid());
  REQUIRE(!bench::measureKernels([](int count) {
    return count == bench::minDispatches ? std::numeric_limits<double>::quiet_NaN() : 0.1;
  }).valid());
  int total = 0;
  const auto fast = bench::measureKernels([&](int count) {
    total += count;
    return 1e-8;
  });
  REQUIRE(fast.dispatches == 256);
  REQUIRE(total == 2046 + 5 * 256);
}

TEST_CASE("Each GPU compute backend has one entry per measurement, including disabled builds") {
  const auto tests = makeGpuBenchmarks(0, {0, {}}, 1);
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

TEST_CASE("Opt-in GPU arithmetic, VRAM and PCIe bandwidth checks") {
  // AI_Z_TEST_GPU_BACKEND=CUDA, ROCm, Vulkan or OpenCL. Required metrics include
  // packed fallbacks. FP64 can be unsupported on a real device.
  const char* backend = std::getenv("AI_Z_TEST_GPU_BACKEND");
  if (!backend || !*backend) return;
  unsigned ran = 0;
  const auto inventory = detectGpus();
  for (const auto& test : makeGpuBenchmarks(0, inventory, std::max(1u, inventory.size()))) {
    const auto requested = std::string_view(backend) == "HIP" ? "ROCm" : backend;
    if (test.backend != requested) continue;
    if ((test.metric == BenchMetric::Fp64 || test.metric == BenchMetric::Pcie) &&
        !test.benchmark->isAvailable()) continue;
    REQUIRE(test.benchmark->isAvailable());
    if (test.backend == "Vulkan" || test.backend == "OpenCL") {
      REQUIRE(!test.version.empty());
      REQUIRE(test.title().starts_with(test.backend + " " + test.version + " "));
    }
    const auto result = test.benchmark->run();
    REQUIRE(result.ok);
    REQUIRE(result.rate.value() > 0);
    REQUIRE(std::isfinite(result.rate.value()));
    if (test.metric == BenchMetric::Pcie) {
      REQUIRE(result.txGBps.value() > 0);
      REQUIRE(std::isfinite(result.txGBps.value()));
    } else {
      ++ran;
    }
  }
  REQUIRE(ran >= 7);
}
}  // namespace
