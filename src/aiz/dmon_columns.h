#pragma once

#include <aiz/tui/telemetry.h>

#include <string>
#include <string_view>
#include <vector>

namespace aiz::dmon {

inline constexpr std::string_view groups = "pucmtevfbrla";
inline constexpr std::string_view dashboardGroups = "pucmtevfbrlax";
static_assert(dashboardGroups.starts_with(groups));

struct Column {
  int width;
  std::string_view name;
  std::string_view unit;
  std::string value;
};

std::string sampleTime();
std::vector<Column> dashboardColumns(std::string_view selected, const GpuTelemetrySnapshot& gpu, bool fahrenheit);

}  // namespace aiz::dmon
