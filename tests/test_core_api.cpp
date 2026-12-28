#include "test_framework.h"

#include <aiz/bench/factory.h>
#include <aiz/dyn/onnxruntime.h>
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
