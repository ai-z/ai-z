#include "../src/aiz/platform/linux/metrics/cpu_linux.h"
#include "test_framework.h"

#include <sstream>

TEST_CASE("CPU and process totals reject incomplete counters and never double count guests") {
  std::istringstream valid("cpu  10 2 8 60 10 2 3 5 7 1\n");
  const auto times = aiz::platform::parseCpuTimes(valid);
  REQUIRE(times.has_value());
  REQUIRE(times->idle == 70);
  REQUIRE(times->total == 100);
  for (const auto* text : {"cpu0 1 2 3 4 5 6 7 8", "cpu 1 2 3\n4 5 6 7 8", "cpu 1 2 3 4 5 6 7 8x",
                           "cpu 1 2 3 4 5 6 -1 8", "cpu 18446744073709551615 1 0 0 0 0 0 0",
                           "cpu 0 0 0 0 0 0 0 0"}) {
    std::istringstream invalid(text);
    REQUIRE(!aiz::platform::parseCpuTimes(invalid));
  }

  aiz::platform::ProcStatCoreSampler sampler;
  std::istringstream mixed("cpu0 1 2 3 4\ncpu1 1 2 3 4 5 6 7 8\n");
  const auto cores = sampler.sample(mixed);
  REQUIRE(cores.size() == 1);
  REQUIRE(cores.front().index == 1);
}

TEST_CASE("Per-CPU samples follow sparse IDs through reordering, resets and hotplug") {
  aiz::platform::ProcStatCoreSampler sampler;
  std::istringstream first(
      "cpu 30 0 0 170 0 0 0 0\n"
      "cpu8 10 0 0 90 0 0 0 0\n"
      "cpu2 20 0 0 80 0 0 0 0\n");
  const auto initial = sampler.sample(first);
  REQUIRE(initial.size() == 2);
  REQUIRE(initial[0].index == 2);
  REQUIRE(initial[1].index == 8);
  REQUIRE(!aiz::maxCpuCoreUsage(initial).has_value());

  std::istringstream second(
      "cpu2 40 0 0 80 0 0 0 0\n"
      "cpu8 10 0 0 100 10 0 0 0\n"
      "cpu11 1 0 0 100 0 0 0 0\n");
  const auto added = sampler.sample(second);
  REQUIRE(added.size() == 3);
  REQUIRE(added[0].index == 2);
  REQUIRE(added[0].busyPct == 100.0);
  REQUIRE(added[1].index == 8);
  REQUIRE(added[1].busyPct == 0.0);
  REQUIRE(added[2].index == 11);
  REQUIRE(!added[2].busyPct.has_value());
  const auto hottest = aiz::maxCpuCoreUsage(added);
  REQUIRE(hottest.has_value());
  REQUIRE(hottest->value == 100.0);

  std::istringstream third(
      "cpu8 1 0 0 1 0 0 0 0\n"
      "cpu11 11 0 0 100 0 0 0 0\n");
  const auto removed = sampler.sample(third);
  REQUIRE(removed.size() == 2);
  REQUIRE(removed[0].index == 8);
  REQUIRE(!removed[0].busyPct.has_value());
  REQUIRE(removed[1].busyPct == 100.0);

  std::istringstream fourth(
      "cpu2 50 0 0 100 0 0 0 0\n"
      "cpu8 2 0 0 2 0 0 0 0\n"
      "cpu11 11 0 0 100 0 0 0 0\n");
  const auto returned = sampler.sample(fourth);
  REQUIRE(returned.size() == 3);
  REQUIRE(!returned[0].busyPct.has_value());
  REQUIRE(returned[1].busyPct == 50.0);
  REQUIRE(!returned[2].busyPct.has_value());
}
