#include <aiz/metrics/intel_level_zero.h>

#include "test_framework.h"

TEST_CASE("Intel PCIe rates are sampled independently per device and direction") {
  aiz::IntelLevelZeroPcieRateSampler first;
  aiz::IntelLevelZeroPcieRateSampler second;
  constexpr std::uint64_t mib = 1024 * 1024;
  constexpr std::uint64_t base = 1ULL << 58;
  REQUIRE(!first.sample(aiz::IntelLevelZeroPcieCounters{base, base, 1'000'000}));
  REQUIRE(!second.sample(aiz::IntelLevelZeroPcieCounters{5, 6, 1'000'000}));

  const auto busy = first.sample(aiz::IntelLevelZeroPcieCounters{base + 2 * mib, base + mib, 1'500'000});
  REQUIRE(busy);
  REQUIRE(busy->rxMBps == 4.0);
  REQUIRE(busy->txMBps == 2.0);
  const auto idle = second.sample(aiz::IntelLevelZeroPcieCounters{5, 6, 1'500'000});
  REQUIRE(idle);
  REQUIRE(idle->rxMBps == 0.0);
  REQUIRE(idle->txMBps == 0.0);
}

TEST_CASE("Intel PCIe rate sampling re-primes after missing data or reset counters") {
  aiz::IntelLevelZeroPcieRateSampler sampler;
  constexpr std::uint64_t mib = 1024 * 1024;
  REQUIRE(!sampler.sample(aiz::IntelLevelZeroPcieCounters{10, 20, 1'000'000}));
  REQUIRE(!sampler.sample(std::nullopt));
  REQUIRE(!sampler.sample(aiz::IntelLevelZeroPcieCounters{100, 200, 2'000'000}));
  REQUIRE(!sampler.sample(aiz::IntelLevelZeroPcieCounters{10, 210, 3'000'000}));
  REQUIRE(!sampler.sample(aiz::IntelLevelZeroPcieCounters{11, 211, 3'000'000}));

  const auto recovered = sampler.sample(aiz::IntelLevelZeroPcieCounters{11 + mib, 211, 4'000'000});
  REQUIRE(recovered);
  REQUIRE(recovered->rxMBps == 1.0);
  REQUIRE(recovered->txMBps == 0.0);
}
