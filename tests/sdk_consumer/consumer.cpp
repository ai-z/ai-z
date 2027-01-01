#include <aiz/aiz.h>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}
}

int main() {
  using namespace std::chrono_literals;
  const auto hw = aiz::HardwareInfo::probe();
  require(!hw.toLines().empty(), "empty hardware report");
  aiz::GpuSampler gpu;
  aiz::Metrics metrics(gpu);
  metrics.prime();
  require(!aiz::toJson(metrics.sample()).empty(), "empty JSON");
  aiz::DmonStream stream(1ms, 2);
  require(stream.next().has_value() && stream.next().has_value() && !stream.next(), "stream count");
#if defined(AI_Z_PLATFORM_LINUX)
  aiz::UserProcessSampler processes;
  require(processes.sample(0).empty(), "process limit");
#endif
  aiz::InferenceSampler server;
  const auto first = server.sample("vllm:generation_tokens_total 5", {}, 1);
  const auto second = server.sample("vllm:generation_tokens_total 15", {}, 3);
  require(first && !first->generation && second && second->generation == 5, "replay rate");

  aiz::BenchmarkFilter filter;
  filter.device = "cpu";
  filter.metrics = {{"MEMORY"}};
  const auto catalog = aiz::listBenchmarks(filter);
  require(catalog.size() == 1 && catalog[0].available, "CPU memory benchmark unavailable");
  const auto path = std::filesystem::current_path() / "consumer-report.html";
  const auto results = aiz::benchmark(filter, {}, path);
  require(results.size() == 1 && results[0].success && std::filesystem::file_size(path) > 0, "benchmark report");
  try {
    aiz::benchmark(filter, {}, path);
    throw std::runtime_error("report overwritten");
  } catch (const std::filesystem::filesystem_error& error) {
    require(error.code() == std::errc::file_exists, "unexpected report error");
  }
  std::filesystem::remove(path);
  require(results.front().category == "basic", "default benchmark category");
  filter.category = "memory";
  filter.metrics = {{"copy_32kib"}};
  const auto copy = aiz::benchmark(filter);
  require(copy.size() == 1 && copy.front().category == "memory" && copy.front().success,
          "memory category benchmark");
}
