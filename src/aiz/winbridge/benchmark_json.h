#pragma once

#include "../bench/measurement_fields.h"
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
    json test = {{"summary", row.result}};
    bench::measurementFields(row.measurement.value(), [&](const char* key, const auto& value) { test[key] = value; });
    devices.back()["tests"].push_back(std::move(test));
  }
  return {{"schemaVersion", 1}, {"generatedMs", generatedMs}, {"devices", std::move(devices)}};
}

}  // namespace aiz::winbridge
