#include "test_framework.h"
#include "../src/aiz/bench/gpu_benchmarks.h"
#include "../src/aiz/bench/llm_measure.h"
#include "../src/aiz/bench/llm_weights.h"

#include <bit>
#include <set>

namespace {
using namespace aiz;
using namespace aiz::bench;
using namespace aiz::bench::llm;
using M = BenchMetric;

TEST_CASE("LLM categories isolate their GPU metrics and retain backend order") {
  std::set<M> metrics;
  for (auto key : {"projections", "streaming", "attention", "blocks"}) {
    const auto category = parseCategory(key);
    REQUIRE(category);
    REQUIRE(advanced(*category));
    REQUIRE(categoryKey(*category) == key);
    REQUIRE(catalog({0, {}}, "CPU", *category).empty());
    for (auto metric : nativeMetrics(*category)) {
      REQUIRE(metrics.insert(metric).second);
      REQUIRE(describe(metric).category == *category);
      REQUIRE(describe(metric).memory() == (*category == BenchCategory::Attention));
    }
    for (auto vendor : {GpuVendor::Amd, GpuVendor::Intel, GpuVendor::Nvidia}) {
      const LinuxGpuDevice device{.pciSlotName = "0000:ab:00.0", .vendor = vendor};
      const auto tests = makeGpuBenchmarks(0, {0, {device}}, *category);
      std::string native;
#ifdef AI_Z_HAS_LEVEL_ZERO_BENCH
      if (vendor == GpuVendor::Intel) native = "oneAPI";
#endif
#if defined(AI_Z_PLATFORM_LINUX) && defined(AI_Z_ENABLE_HIP)
      if (vendor == GpuVendor::Amd) native = "ROCm";
#endif
      REQUIRE(tests.size() == nativeMetrics(*category).size() * (native.empty() ? 1 : 2));
      unsigned index = 0;
      for (auto m : nativeMetrics(*category)) {
        if (!native.empty()) {
          REQUIRE(tests[index].metric == m);
          REQUIRE(tests[index].backend == native);
          ++index;
        }
        REQUIRE(tests[index].metric == m);
        REQUIRE(tests[index].backend == "OpenCL");
        ++index;
      }
    }
  }
  REQUIRE(metrics.size() == 41);
}

TEST_CASE("Projection shapes and compact storage account for block metadata") {
  REQUIRE(projection(M::FfnUpHalf).depth == 4096);
  REQUIRE(projection(M::FfnUpHalf).cols == 11008);
  REQUIRE(projection(M::FfnDownQ4).depth == 11008);
  REQUIRE(projection(M::FfnDownQ4).cols == 4096);
  REQUIRE(projection(M::QueryHalf).bytes() == 4096u * 4096 * 2);
  REQUIRE(projection(M::KeyValueBfloat).bytes() == 4096u * 2048 * 2);
  REQUIRE(projection(M::FfnUpQ8).bytes() == 4096u * 11008 / 32 * 34);
  REQUIRE(projection(M::FfnDownQ4).bytes() == 4096u * 11008 / 256 * 144);
  for (auto format : {Format::Half, Format::Bfloat}) {
    const auto bytes = packWeights({256, 1, format}, 123);
    for (unsigned i = 0; i < 256; ++i) {
      const unsigned bits = bytes[2*i] + 256u * bytes[2*i+1];
      const float value = format == Format::Bfloat ? std::bit_cast<float>(bits << 16)
          : std::ldexp(bits & 0x8000 ? -1.0f : 1.0f, int((bits >> 10) & 31) - 15);
      REQUIRE(value == weightValue(format, i, 123));
    }
  }
}

TEST_CASE("Q8_0 and Q4_K packed blocks decode independently of GPU kernels") {
  const auto q8bytes = packWeights({256, 2, Format::Q8});
  const auto q4bytes = packWeights({256, 2, Format::Q4});
  for (unsigned i = 0; i < 512; ++i) {
    const auto* q = &q8bytes[i / 32 * 34];
    REQUIRE(q[0] == 0);
    REQUIRE((q[1] == 0x20 || q[1] == 0x24));
    const int code = q[2 + i % 32];
    REQUIRE((code < 128 ? code : code - 256) / (q[1] == 0x20 ? 128.f : 64.f) == weightValue(Format::Q8, i));
    const auto* b = &q4bytes[i / 256 * 144];
    REQUIRE(b[0] + b[1] * 256 == 0x1800);
    REQUIRE(b[2] + b[3] * 256 == 0x2400);
    const auto g = i / 32 % 4;
    const auto scales = b[4 + g], minima = b[8 + g], low = b[12 + g];
    int d = scales % 64, m = minima % 64;
    if (i % 256 >= 128) {
      d = low % 16 + 16 * (scales / 64);
      m = low / 16 + 16 * (minima / 64);
    }
    const auto pair = b[16 + 32 * (i % 256 / 64) + i % 32];
    const int nibble = i % 64 < 32 ? pair % 16 : pair / 16;
    REQUIRE((d * nibble - 8 * m) / 512.0f == weightValue(Format::Q4, i));
  }
  bool rejected = false;
  try { packWeights({128, 2, Format::Q4}); } catch (const std::invalid_argument&) { rejected = true; }
  REQUIRE(rejected);
}

TEST_CASE("Cache sizing and placement limit the buffer needed for host KV") {
  REQUIRE(cache(M::Mha).heads == 32);
  REQUIRE(cache(M::Mqa).heads == 1);
  REQUIRE(cache(M::Gqa).bytes() == 16u << 20);
  REQUIRE(cache(M::Gqa128).bytes() == 512u << 20);
  REQUIRE(cache(M::GqaBatch).bytes() == 4 * cache(M::Gqa).bytes());
  REQUIRE(cache(M::GqaPaged).paged);
  REQUIRE(cache(M::GqaCausal512).rows == 512);
  REQUIRE(cache(M::GqaCausal).vectors() == 32 * 128);
  REQUIRE(unavailable(M::GqaOffload, true, 2u << 20, false).empty());
  REQUIRE(!unavailable(M::Gqa, true, 2u << 20, false).empty());
  REQUIRE(!unavailable(M::GqaOffload, false, 512u << 20, true).empty());
  REQUIRE(!unavailable(M::TuneDecodePinned, true, 128u << 20, false).empty());
  REQUIRE(unavailable(M::TuneDecode, true, 128u << 20, false).empty());
  REQUIRE(!needsTransfer(M::SmallLocal));
  REQUIRE(needsTransfer(M::MediumFfn));
  REQUIRE(needsTransfer(M::SmallStream));
}

TEST_CASE("Sweep summaries use the median, full spread and nearest-rank decode p95") {
  auto sample = summarize({5, 2, 6, 4, 1});
  REQUIRE(sample.seconds == 4);
  REQUIRE(sample.spread == 125);
  REQUIRE(sample.p95 == 0);
  std::vector<double> timings;
  for (int i = 101; i > 0; --i) timings.push_back(i);
  sample = summarize(timings);
  REQUIRE(sample.seconds == 51);
  REQUIRE(sample.p95 == 96);
  for (auto invalid : {0., -1., std::numeric_limits<double>::quiet_NaN()}) {
    bool rejected = false;
    try { summarize({1, invalid, 2}); } catch (const std::runtime_error&) { rejected = true; }
    REQUIRE(rejected);
  }
}
}  // namespace
