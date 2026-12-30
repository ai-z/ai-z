#include <aiz/bench/report.h>

#include <aiz/bench/bench.h>
#include "benchmark_metric.h"
#include "benchmark_runner.h"
#include "measurement_fields.h"
#include "gpu_benchmarks.h"
#include "../metrics/gpu_inventory.h"
#include <aiz/hw/hardware_info.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <limits>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace aiz {
namespace {
std::string escapeHtml(std::string_view in) {
  std::string out;
  out.reserve(in.size());
  for (char ch : in) {
    switch (ch) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out.push_back(ch); break;
    }
  }
  return out;
}

std::string formatTimestamp(std::time_t t, const char* fmt) {
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  std::ostringstream oss;
  oss << std::put_time(&tm, fmt);
  return oss.str();
}

std::string htmlFromResult(const std::string& text) {
  std::string esc = escapeHtml(text);
  std::string out;
  out.reserve(esc.size());
  for (char ch : esc) {
    if (ch == '\n') {
      out += "<br/>";
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

}  // namespace

static std::string reportDirectory() {
  const char* home = std::getenv("HOME");
  return home && *home ? home : ".";
}

std::string bench::renderReport(const std::vector<BenchReportRow>& rows,
                                const std::vector<std::string>& hwLines, std::time_t generated) {
  const std::string stampHuman = formatTimestamp(generated, "%Y-%m-%d %H:%M:%S");

  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::boolalpha << std::setprecision(std::numeric_limits<double>::max_digits10);
  out << "<!doctype html>\n";
  out << "<html lang=\"en\">\n<head>\n";
  out << "<meta charset=\"utf-8\"/>\n";
  out << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"/>\n";
  out << "<title>AI-Z Benchmark Report</title>\n";
  out << "<style>";
  out << "body{font-family:system-ui,-apple-system,Segoe UI,Roboto,Ubuntu,\"Helvetica Neue\",Arial,sans-serif;margin:24px;color:#111}";
  out << "h1{margin:0 0 8px 0}h2{margin-top:28px}";
  out << "table{border-collapse:collapse;width:100%}th,td{padding:8px 10px;border-bottom:1px solid #ddd;vertical-align:top}";
  out << "th{background:#f3f4f6;text-align:left}tr.section th{background:#e5e7eb}td.result{white-space:pre-wrap;font-family:ui-monospace,SFMono-Regular,Menlo,Monaco,Consolas,\"Liberation Mono\",\"Courier New\",monospace}";
  out << "small{color:#555}";
  out << "</style>\n</head>\n<body>\n";
  out << "<h1>AI-Z Benchmark Report</h1>\n";
  out << "<small>Generated: " << escapeHtml(stampHuman) << "</small>\n";

  out << "<h2>Benchmarks</h2>\n";
  out << "<table>\n";
  out << "<tr><th>Benchmark</th><th>Result</th></tr>\n";

  for (const auto& row : rows) {
    if (row.isHeader) {
      out << "<tr class=\"section\"><th colspan=\"2\">" << escapeHtml(row.title) << "</th></tr>\n";
      continue;
    }

    std::string result = row.result;
    if (result.empty()) {
      result = "--";
      if (row.measurement) result += std::string(" ") + bench::describe(row.measurement->metric).unit();
    }
    out << "<tr";
    if (row.measurement) {
      bench::measurementFields(*row.measurement, [&](const char* key, const auto& value) {
        out << " data-" << key << "=\"";
        if constexpr (std::is_arithmetic_v<std::decay_t<decltype(value)>>) out << value;
        else out << escapeHtml(value);
        out << '"';
      });
    }
    out << "><td>" << escapeHtml(row.title) << "</td><td class=\"result\">" << htmlFromResult(result)
        << "</td></tr>\n";
  }

  out << "</table>\n";

  out << "<h2>Hardware</h2>\n";
  if (hwLines.empty()) {
    out << "<p><em>No hardware information available.</em></p>\n";
  } else {
    out << "<pre>";
    for (const auto& line : hwLines) {
      out << escapeHtml(line) << "\n";
    }
    out << "</pre>\n";
  }

  out << "</body>\n</html>\n";
  return out ? out.str() : std::string{};
}

static std::optional<std::string> writeReportIn(const std::string& directory,
                                               const std::vector<BenchReportRow>& rows,
                                               const std::vector<std::string>& hwLines) {
  const auto now = std::time(nullptr);
  auto contents = bench::renderReport(rows, hwLines, now);
  if (contents.empty()) return std::nullopt;
  const auto stamp = formatTimestamp(now, "%Y%m%d-%H%M%S");
  return bench::saveReport(directory + "/ai-z-bench-" + stamp, contents);
}

std::optional<std::string> writeBenchmarkReport(const std::vector<BenchReportRow>& rows,
                                                const std::vector<std::string>& hwLines) {
  return writeReportIn(reportDirectory(), rows, hwLines);
}

void bench::writeNewReport(const std::filesystem::path& path, const std::string& contents) {
#if defined(_WIN32)
  auto* file = _wfopen(path.c_str(), L"wbx");
#else
  auto* file = std::fopen(path.c_str(), "wbx");
#endif
  if (!file) throw std::filesystem::filesystem_error("create report", path, {errno, std::generic_category()});
  const auto written = std::fwrite(contents.data(), 1, contents.size(), file);
  if (std::fclose(file) || written != contents.size()) {
    const auto error = std::error_code(errno ? errno : EIO, std::generic_category());
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    throw std::filesystem::filesystem_error("write report", path, error);
  }
}

std::optional<std::string> bench::saveReport(const std::string& prefix, const std::string& contents) {
  for (unsigned suffix = 0; ; ++suffix) {
    const auto path = prefix + (suffix ? "-" + std::to_string(suffix) : "") + ".html";
    try {
      writeNewReport(path, contents);
      return path;
    } catch (const std::filesystem::filesystem_error& error) {
      if (error.code() != std::errc::file_exists) return {};
    }
  }
}

std::optional<BenchReport> bench::runReportIn(const std::string& directory, ProgressCallback progress, BenchCategory category) {
  const HardwareInfo hw = HardwareInfo::probe();
  const auto inventory = detectBenchmarkGpus();
  const auto devices = catalog(inventory, hw.cpuName, category);
  std::size_t total = 0;
  for (const auto& device : devices) total += device.tests.size();
  std::size_t current = 0;
  BenchReport report;
  report.hardwareLines = hw.toLines();
  if (!inventory.size()) report.rows.push_back({"GPU0 - (no GPU detected)", true, {}});
  for (const auto& device : devices) {
    const auto kind = device.kind == DevicePlan::Kind::Gpu ? "GPU" : "CPU";
    const auto heading = kind + std::to_string(device.index) + " - " + device.name;
    report.rows.push_back({heading, true, {}});
    for (const auto& test : device.tests) {
      auto title = test.title();
      ++current;
      if (progress) progress(current, total, heading, title);
      auto measurement = measure(test);
      report.rows.push_back({std::move(title), false, measurement.displayText(), std::move(measurement)});
    }
  }

  const auto path = writeReportIn(directory, report.rows, report.hardwareLines);
  if (!path) return std::nullopt;
  report.path = *path;
  return report;
}

std::optional<BenchReport> runBenchmarksAndGenerateHtmlReport() {
  return bench::runReportIn(reportDirectory());
}

}  // namespace aiz
