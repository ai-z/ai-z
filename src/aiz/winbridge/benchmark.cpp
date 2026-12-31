#include "bridge.h"
#include "../bench/benchmark_runner.h"
#include "benchmark_json.h"
#include "../platform/atomic_file.h"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

namespace {
using json = nlohmann::json;

void saveMeasurements(const aiz::BenchReport& report) {
  using namespace std::chrono;
  const auto data = aiz::winbridge::benchmarkJson(report, duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
  auto path = std::filesystem::path(report.path).replace_extension(".json");
  if (!aiz::platform::writeFileAtomically(path, data.dump(-1, ' ', false, json::error_handler_t::replace)))
    throw std::runtime_error("Could not save benchmark measurements");
}
}  // namespace

int aiz_run_benchmarks() {
  return aiz_run_benchmark_category("basic");
}

int aiz_run_benchmark_category(const char* key) {
  try {
    const auto category = aiz::bench::parseCategory(key ? key : "");
    if (!category) return 1;
    const auto progress = [](std::size_t index, std::size_t total, const std::string& device, const std::string& test) {
      const json update = {{"index", index}, {"total", total}, {"device", device}, {"test", test}};
      const auto line = update.dump(-1, ' ', false, json::error_handler_t::replace);
      std::fprintf(stdout, "AI-Z-BENCH %s\n", line.c_str());
      std::fflush(stdout);
    };
    const auto report = aiz::bench::runReportIn(".", progress, *category);
    if (!report) return 1;
    saveMeasurements(*report);
    return 0;
  } catch (...) { return 1; }
}
