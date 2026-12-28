#pragma once

#include "../bench/benchmark_metric.h"
#include <aiz/bench/report.h>
#include <nlohmann/json.hpp>

namespace aiz::winbridge {

inline nlohmann::json benchmarkJson(const BenchReport& report, std::int64_t generatedMs) {
  using json = nlohmann::json;
  json devices = json::array();
  for (const auto& row : report.rows) {
    if (row.isHeader) {
      devices.push_back({{"name", row.title}, {"tests", json::array()}});
      continue;
    }
    const auto& m = row.measurement.value();
    const auto metric = bench::describe(m.metric);
    json test = {{"metric", metric.name}, {"backend", m.backend}, {"version", m.version},
                 {"family", metric.memory() ? "MemoryTransfers" : "ComputeTests"}, {"unit", metric.unit()},
                 {"status", !m.available ? "unavailable" : m.outcome.ok ? "measured" : "failed"},
                 {"summary", row.result}, {"emulated", m.outcome.emulated}, {"workload", m.outcome.workload}};
    if (m.outcome.rate) test["rate"] = *m.outcome.rate;
    if (m.outcome.txGBps) test["tx"] = *m.outcome.txGBps;
    devices.back()["tests"].push_back(std::move(test));
  }
  return {{"schemaVersion", 1}, {"generatedMs", generatedMs}, {"devices", std::move(devices)}};
}

}  // namespace aiz::winbridge
