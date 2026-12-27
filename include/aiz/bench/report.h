#pragma once

#include <aiz/bench/bench.h>
#include <optional>
#include <string>
#include <vector>

namespace aiz {

struct BenchMeasurement {
  BenchMetric metric;
  std::string backend, version;
  bool available;
  BenchResult outcome;

  std::string displayText() const {
    if (!available) return outcome.summary.empty() ? "n/a" : "n/a (" + outcome.summary + ")";
    return outcome.ok ? outcome.summary : "FAIL: " + outcome.summary;
  }
};

struct BenchReportRow {
  std::string title;
  bool isHeader = false;
  std::string result;
  std::optional<BenchMeasurement> measurement{};
};

struct BenchReport {
  std::string path;
  std::vector<BenchReportRow> rows;
  std::vector<std::string> hardwareLines;
};

// Writes only the supplied results, without starting any benchmarks.
std::optional<std::string> writeBenchmarkReport(const std::vector<BenchReportRow>& rows,
                                                const std::vector<std::string>& hwLines);

// Runs all benchmarks and writes an HTML report to ~/ai-z-bench-<timestamp>.html.
// Returns the report path and the rendered rows on success.
std::optional<BenchReport> runBenchmarksAndGenerateHtmlReport();

}  // namespace aiz
