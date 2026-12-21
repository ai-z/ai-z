#pragma once

#include <optional>
#include <string>
#include <vector>

namespace aiz {

struct BenchReportRow {
  std::string title;
  bool isHeader = false;
  std::string result;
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
