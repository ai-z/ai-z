// SPDX-License-Identifier: MIT
#pragma once

#include "tui/dashboard_model.h"
#include "tui/tui_history.h"
#include "tui/tui_widgets.h"
#include <nlohmann/json.hpp>

namespace aiz::desktop {

using Json = nlohmann::json;
using Value = std::optional<double>;
using namespace std::string_literals;

// The desktop receives one bounded page at a time. Choices are label/command
// pairs. A null plot column is a gap, including before the first acquisition.
inline Json group(std::string kind = "column", std::string title = {}) {
  return {{"kind", kind}, {"title", title}, {"children", Json::array()}};
}
inline void add(Json& node, Json child) { node["children"].push_back(std::move(child)); }
inline void tool(Json& node, std::string title, std::string action) {
  node["tools"].push_back({title, action});
}
inline void field(Json& node, std::string title, std::string value) {
  node["fields"].push_back({title, value});
}
inline Json table(std::string title, std::vector<std::string> columns) {
  return {{"kind", "table"}, {"title", title}, {"columns", columns}, {"rows", Json::array()}};
}

inline std::string processId(const ProcessEntry& row) {
  return std::to_string(row.pid) + " " + std::to_string(row.startTicks) + " " + std::to_string(row.gpuIndex.value_or(-1));
}
std::string utf8(std::wstring_view value);
std::string number(Value value, std::string_view unit = {}, int precision = 1);
Json page(const TuiState& state, const Config& cfg, int width);
std::vector<std::vector<int>> hardwareColumns(const HardwareView& view, int width);
Json monitoring(Json& header, const TuiState& state, const Config& cfg, int width);
Json dashboardView(Json& header, const TuiState& state, const Config& cfg, int width);
Json inferenceView(Json& header, const TuiState& state, const Config& cfg, int width);
inline constexpr int dmonRows = 24;

}  // namespace aiz::desktop
