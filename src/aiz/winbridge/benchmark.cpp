#include "bridge.h"
#include "../bench/benchmark_runner.h"
#include "../bench/benchmark_metric.h"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {
using json = nlohmann::json;
using aiz::BenchMetric;

void saveMeasurements(const aiz::BenchReport& report) {
  json devices = json::array();
  for (const auto& row : report.rows) {
    if (row.isHeader) {
      devices.push_back({{"name", row.title}, {"tests", json::array()}});
      continue;
    }
    const auto& m = row.measurement.value();
    const bool memory = m.metric == BenchMetric::Memory || m.metric == BenchMetric::Pcie ||
        m.metric == BenchMetric::VramCopy || m.metric == BenchMetric::VramWrite || m.metric == BenchMetric::VramRead;
    const bool integer = aiz::bench::integer(m.metric) || m.metric == BenchMetric::GemmInt8;
    json test = {{"metric", aiz::bench::metricName(m.metric)}, {"backend", m.backend}, {"version", m.version},
                 {"family", memory ? "MemoryTransfers" : "ComputeTests"}, {"unit", memory ? "GB/s" : integer ? "GOPS" : "GFLOPS"},
                 {"status", !m.available ? "unavailable" : m.outcome.ok ? "measured" : "failed"},
                 {"summary", row.result}, {"emulated", m.outcome.emulated}, {"workload", m.outcome.workload}};
    if (m.outcome.rate) test["rate"] = *m.outcome.rate;
    if (m.outcome.txGBps) test["tx"] = *m.outcome.txGBps;
    devices.back()["tests"].push_back(std::move(test));
  }
  using namespace std::chrono;
  json data = {{"schemaVersion", 1}, {"generatedMs", duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count()},
               {"devices", std::move(devices)}};
  auto path = std::filesystem::path(report.path).replace_extension(".json");
  auto pending = path;
  pending += ".tmp";
  std::ofstream file;
  file.exceptions(std::ios::badbit | std::ios::failbit);
  file.open(pending, std::ios::binary);
  file << data.dump(-1, ' ', false, json::error_handler_t::replace);
  file.close();
  std::filesystem::rename(pending, path);
}
}  // namespace

int aiz_run_benchmarks() {
  try {
    const auto progress = [](std::size_t index, std::size_t total, const std::string& device, const std::string& test) {
      const json update = {{"index", index}, {"total", total}, {"device", device}, {"test", test}};
      const auto line = update.dump(-1, ' ', false, json::error_handler_t::replace);
      std::fprintf(stdout, "AI-Z-BENCH %s\n", line.c_str());
      std::fflush(stdout);
    };
    const auto report = aiz::bench::runReportIn(".", progress);
    if (!report) return 1;
    saveMeasurements(*report);
    return 0;
  } catch (...) { return 1; }
}
