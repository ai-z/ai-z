#pragma once

#include <aiz/tui/tui_core.h>

#include <limits>

namespace aiz {

// A refresh records host values. A GPU poll records device values, even if
// several polls complete between two refreshes.
void updateHostHistory(TuiState& state, const Config& cfg, SampleClock::time_point now);
void updateGpuHistory(TuiState& state, const Config& cfg, PollTime poll, std::string stamp);

inline const DashboardSample& sampleFor(const TuiState& state) {
  if (state.dashboard() == Screen::Timelines && state.frozen) return *state.frozen;
  return state;
}

namespace history {

double windowSeconds(const Config& cfg, unsigned zoomSeconds = 0);

struct Window {
  struct Poll {
    double age;
    int first, last;
    double validity = 0;
  };
  double seconds;
  double peakSeconds;
  int columns;
  std::vector<Poll> host, gpu;  // Newest first. Both use the same right edge.
  std::vector<Poll> ticks;
  std::size_t cursor = 0;

  Window(const TuiState& state, const Config& cfg, int width);
  Window(const CustomViewHistory& history, const Config& cfg, int width);

  const std::vector<Poll>& polls(const DashboardSeries& series) const {
    return series.gpuClock ? gpu : host;
  }
  std::optional<double> selected(const DashboardSeries& series) const;

private:
  void layout(const CustomViewHistory& history);
};

struct Column {
  double value = std::numeric_limits<double>::quiet_NaN();
  int count = 0;
};

struct Projection {
  std::vector<Column> columns;
  std::vector<Column> upper;
  double sum = 0;
  int count = 0;
  double peak = std::numeric_limits<double>::quiet_NaN();
};

Projection project(const Window& window, const DashboardSeries& series, TimelineAgg aggregation,
                   const DashboardSeries* overlay = nullptr);

}  // namespace history
}  // namespace aiz
