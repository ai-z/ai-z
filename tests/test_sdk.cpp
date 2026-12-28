#include "test_framework.h"

#include <aiz/aiz.h>
#include <nlohmann/json.hpp>

#include <future>
#include <limits>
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
