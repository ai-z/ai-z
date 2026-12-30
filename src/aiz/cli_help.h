#pragma once

#include <string_view>

namespace aiz::cli {

// F1 and --help share the same syntax. A short hint keeps each flag on one terminal row.
struct Param {
  std::string_view syntax;
  std::string_view hint;
  std::string_view description;
};

inline constexpr Param params[] = {
    {"--debug", "Simulate activity", "Simulate timelines, processes and inference"},
    {"--view FILE", "Open JSON dashboard", "Open a JSON dashboard without changing the saved selection"},
    {"--check-view FILE", "Validate dashboard", "Validate a dashboard and exit without opening the UI"},
    {"--lang TAG", "UI language en/zh-CN", "UI language (en, zh-CN). Also reads AI_Z_LANG / LANG"},
    {"--agent guide|prompt|paths|schema|defaults", "Assistant resources", "Print local assistant resources and exit"},
    {"--help, -h", "Show CLI help", "Show this help and exit"},
    {"--version", "Print version", "Print version and exit"},
};

inline constexpr Param reports[] = {
    {"dmon [options]", "Stream GPU metrics", "Stream per-GPU metrics (see ai-z dmon -h)"},
    {"--hardware", "Print hardware info", "Print hardware info and exit without opening the UI"},
    {"benchmark", "Run a benchmark suite", "Run basic tests or select --category inference or memory, then print the table"},
    {"--bench-report", "Run tests, save HTML", "Run all benchmarks and write an HTML report"},
    {"--snapshot", "Print JSON telemetry", "Print a JSON snapshot of all device telemetry and exit"},
    {"--format FMT", "Snapshot type (json)", "Snapshot format (only json is supported)"},
    {"--snapshot-loop [MS]", "Loop, default 500 ms", "Refresh the terminal or stream JSON lines (500 ms by default, 10 ms minimum)"},
};

}  // namespace aiz::cli
