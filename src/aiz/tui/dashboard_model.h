// SPDX-License-Identifier: MIT
#pragma once

#include <aiz/tui/tui_core.h>
#include <functional>

// Shared inputs to the Linux terminal and desktop renderers. Series and
// settings callbacks refer to the current state and must not outlive it.
namespace aiz::dashboard {

// A panel references a single device or server for both its live reading and
// history. Only the explicitly named PCIe total spans multiple devices.
struct DeviceLabel {
  std::string id;
  std::string title;
  std::optional<std::size_t> gpu = std::nullopt;
};

inline constexpr char kIoDevice[] = "I/O";

struct Panel {
  ViewMetric metric;
  std::string title;
  std::optional<double> value;
  std::string unit;
  const DashboardSeries* series = nullptr;
  std::string context;
  std::string missing = "N/A";
  double powerLimitWatts = 0;
  double pairedPeak = 0;
  DeviceLabel device{};
  std::string note{};
  const RamUsage* ram = nullptr;
  const DashboardSeries* overlay = nullptr;
  std::optional<double> overlayValue = std::nullopt;
  const DashboardSeries* overlayEstimates = nullptr;
  bool overlayEstimated = false;
};

std::vector<Panel> panelsFor(const TuiState& state, const Config& cfg);
double chartMaximum(const Panel& panel);

struct Binding {
  std::size_t gpu = 0;
  std::size_t core = 0;
  std::size_t llm = 0;
};

struct Reading {
  std::optional<double> number;
  std::string_view unit;
  std::string text;
};

Reading readMetric(const TuiState& state, ViewMetric metric, Binding binding);
const DashboardSeries* timelineFor(const TuiState& state, ViewMetric metric, Binding binding);

struct Setting {
  std::wstring section;
  std::wstring name;
  std::wstring value;
  std::function<void(Config&, int)> change;
  int textField = -1;
  bool available = true;
};

using Rows = std::vector<Setting>;

Rows settingsRows(const TuiState& state);

}  // namespace aiz::dashboard
