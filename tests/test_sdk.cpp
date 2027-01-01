#include "test_framework.h"
#include "../src/aiz/bench/benchmark_metric.h"

#include <aiz/aiz.h>
#include <nlohmann/json.hpp>

#include <future>
#include <limits>
#include <set>
#include <stdexcept>
#include <thread>

TEST_CASE("Numeric SDK export preserves counter precision and missing values") {
  aiz::MetricsSample sample;
  sample.cpuPct = 0;
  auto& gpu = sample.gpus.emplace_back();
  gpu.vendor = aiz::GpuVendor::Amd;
  gpu.energyMilliJoules = (1ULL << 60) + 3;
  gpu.tempC = std::numeric_limits<double>::infinity();
  gpu.throttled = false;
  gpu.engineUtilPct["copy"] = 0;
  const auto json = nlohmann::json::parse(aiz::toJson(sample));
  REQUIRE(json.size() == 8);
  REQUIRE(json.at("cpu_pct") == 0);
  REQUIRE(json.at("ram").is_null());
  const auto& row = json.at("gpus").at(0);
  REQUIRE(row.at("vendor") == "Amd");
  REQUIRE(row.at("energy_mj").get<std::uint64_t>() == *gpu.energyMilliJoules);
  REQUIRE(row.at("throttled") == false);
  REQUIRE(row.at("temp_c").is_null());
  REQUIRE(row.at("engine_util_pct").at("copy") == 0);
  REQUIRE(row.at("engine_source") == "device");
}

TEST_CASE("Process JSON preserves Linux filesystem bytes and escapes control characters") {
  aiz::UserProcess row;
  row.cpu.name = "caf\xc3\xa9\xff";
  row.cpu.cmdline = "arg\n\"\\";
  const auto text = aiz::toJson(row);
  REQUIRE(text.find(R"("name":"café\udcff")") != std::string::npos);
  REQUIRE(text.find(R"("cmdline":"arg\n\"\\")") != std::string::npos);
}

TEST_CASE("Aggregate and individual rate calls retain their thread baselines") {
  const auto sample = [] {
    using namespace std::chrono_literals;
    aiz::Metrics first, second;
    if (aiz::sampleCpu()) return false;
    first.prime();
    std::this_thread::sleep_for(100ms);
    const auto row = second.sample();
    return row.cpuPct.has_value() && !aiz::sampleDiskRead() && !aiz::sampleNetworkRx();
  };
  auto a = std::async(std::launch::async, sample);
  auto b = std::async(std::launch::async, sample);
  REQUIRE(a.get());
  REQUIRE(b.get());
}

TEST_CASE("A rejected inference scrape retains the replay baseline") {
  aiz::InferenceSampler server;
  const auto first = server.sample("vllm:generation_tokens_total 4", {}, 10);
  REQUIRE(first && !first->generation);
  bool rejected = false;
  try {
    server.sample("vllm:generation_tokens_total 300", "[]", 11);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  REQUIRE(rejected);
  const auto next = server.sample("vllm:generation_tokens_total 12", {}, 12);
  REQUIRE(next && next->generation == 4);
}

TEST_CASE("SDK filters and cancellation take effect before measurement") {
  aiz::BenchmarkFilter filter;
  filter.backend = "cpu";
  filter.metrics = {{"FP32"}};
  REQUIRE(aiz::listBenchmarks(filter).empty());
  filter.metrics = {{"memory"}};
  struct Cancel {};
  std::size_t count = 0;
  try {
    aiz::benchmark(filter, [&](auto current, auto total, const auto& device, const auto& metric, const auto&) {
      REQUIRE(current == 1);
      REQUIRE(total == 1);
      REQUIRE(device == "CPU");
      REQUIRE(metric == "memory");
      ++count;
      throw Cancel{};
    });
  } catch (const Cancel&) {
    REQUIRE(count == 1);
    return;
  }
  REQUIRE(false);
}

TEST_CASE("Every CLI metric has a unique filter key accepted by the SDK") {
  std::set<std::string> keys;
  for (int i = 0; i < static_cast<int>(aiz::BenchMetric::Count); ++i) {
    const auto metric = aiz::bench::describe(static_cast<aiz::BenchMetric>(i));
    const std::string key = metric.key;
    REQUIRE(!key.empty());
    REQUIRE(key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos);
    REQUIRE(keys.insert(key).second);
  }
  aiz::BenchmarkFilter filter;
  filter.device = "cpu";
  filter.metrics.emplace(keys.begin(), keys.end());
  for (const auto category : aiz::bench::categories) {
    filter.category = aiz::bench::categoryKey(category);
    const auto entries = aiz::listBenchmarks(filter);
    for (const auto& entry : entries) {
      REQUIRE(entry.category == filter.category);
      REQUIRE(keys.count(entry.metric) == 1);
    }
    if (category == aiz::BenchCategory::Basic) REQUIRE(entries.size() == 2);
    if (category == aiz::BenchCategory::Inference) REQUIRE(entries.size() == 4);
    if (category == aiz::BenchCategory::Memory) REQUIRE(entries.size() == 3);
    if (aiz::bench::advanced(category)) REQUIRE(entries.empty());
  }
}

TEST_CASE("SDK category selection preserves basic defaults and filters before running") {
  aiz::BenchmarkFilter filter;
  filter.device = "cpu";
  auto entries = aiz::listBenchmarks(filter);
  REQUIRE(entries.size() == 2);
  REQUIRE(entries.front().category == "basic");
  filter.category = "INFERENCE";
  filter.metrics = {{"decode_projection", "DECODE_PROJECTION", "gemv_int4"}};
  entries = aiz::listBenchmarks(filter);
  REQUIRE(entries.size() == 1);
  REQUIRE(entries.front().category == "inference");
  REQUIRE(entries.front().metric == "decode_projection");
  filter.category = "memory";
  REQUIRE(aiz::listBenchmarks(filter).empty());
  filter.metrics = {{"COPY_32KIB"}};
  unsigned calls = 0;
  const auto results = aiz::benchmark(filter, [&](auto current, auto total, const auto&, const auto& metric, const auto&) {
    REQUIRE(current == 1);
    REQUIRE(total == 1);
    REQUIRE(metric == "copy_32kib");
    ++calls;
  });
  REQUIRE(calls == 1);
  REQUIRE(results.size() == 1);
  REQUIRE(results.front().category == "memory");
  REQUIRE(results.front().success);
  REQUIRE(results.front().value.value() > 0);
  for (const auto category : {"", "unknown"}) {
    filter.category = category;
    bool rejected = false;
    try { aiz::benchmark(filter, [&](auto&&...) { ++calls; }); }
    catch (const std::invalid_argument&) { rejected = true; }
    REQUIRE(rejected);
    REQUIRE(calls == 1);
  }
}
