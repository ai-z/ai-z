#pragma once

#include <aiz/metrics/telemetry.h>

#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace aiz::dmon {

inline constexpr std::string_view groups = "pucmtevfbrlahxiq";

struct Column {
  int width;
  std::string_view name;
  std::string_view unit;
  std::string value;
};

std::string sampleTime();
void recordReportedColumns(const GpuTelemetrySnapshot& gpu, std::set<std::string_view>& reported);
std::vector<Column> dashboardColumns(std::string_view selected, const GpuTelemetrySnapshot& gpu, bool fahrenheit);

}  // namespace aiz::dmon
