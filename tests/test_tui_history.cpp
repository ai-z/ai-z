#include "test_framework.h"
#include "../src/aiz/tui/tui_history.h"

#include <cmath>

using namespace aiz;
using namespace std::chrono_literals;

TEST_CASE("Slower GPU polls are recorded once, even for equal readings") {
  Config cfg;
  cfg.refreshMs = 250;
  TuiState state;
  state.latest.gpus.resize(1);
  state.latest.gpus[0].utilPct = 37;
  for (int i = 0; i < 8; ++i) {
    const auto now = SampleClock::time_point{} + 250ms * i;
    updateHostHistory(state, cfg, now);
    if (i % 2 == 0) updateGpuHistory(state, cfg, {now, 500ms}, std::to_string(i));
  }
  const auto& history = state.customHistory;
  REQUIRE(history.times.size() == 8);
  REQUIRE(history.gpuTimes.size() == 4);
  REQUIRE(state.dmon.samples.size() == 4);
  REQUIRE(state.dmon.samples.back().time == "6");
  const auto& series = history.gpus.at(0).usage;
  REQUIRE(series.size() == 4);
  const auto graph = history::project(history::Window(history, cfg, 1), series, TimelineAgg::Avg);
  REQUIRE(graph.count == 4);
  REQUIRE(graph.sum == 148);
  REQUIRE(graph.columns[0].value == 37);
}

TEST_CASE("GPU peaks between refreshes survive resizing and inspection expires stalled readings") {
  Config cfg;
  cfg.refreshMs = 5000;
  cfg.timelineSamples = 2;
  TuiState state;
  state.screen = Screen::Timelines;
  const auto start = SampleClock::time_point{};
  state.latest.cpu = Sample{20, "%", ""};
  updateHostHistory(state, cfg, start);
  state.latest.gpus.resize(1);
  for (int i = 0; i < 4; ++i) {
    state.latest.gpus[0].utilPct = i == 2 ? 95 : 5;
    updateGpuHistory(state, cfg, {start + i * 500ms, 500ms}, std::to_string(i));
  }
  state.latest.cpu->value = 80;
  updateHostHistory(state, cfg, start + 5s);
  const auto& data = state.customHistory;
  const auto& gpu = data.gpus[0].usage;
  for (int width : {1, 2, 101}) {
    const auto projection = history::project(history::Window(data, cfg, width), gpu, TimelineAgg::Max);
    REQUIRE(projection.peak == 95);
    REQUIRE(projection.count == 4);
    if (width == 101) {
      REQUIRE(std::isnan(projection.columns.back().value));
      REQUIRE(projection.columns[60].value == 95);
    }
  }
  state.frozen.emplace(static_cast<const DashboardSample&>(state));
  const history::Window newest(state, cfg, 101);
  REQUIRE(newest.ticks.size() == 5);
  REQUIRE(!newest.selected(gpu));
  REQUIRE(newest.selected(data.cpu) == 80);
  state.cursorAgo = 2;
  const history::Window spike(state, cfg, 101);
  REQUIRE(spike.selected(gpu) == 95);
  REQUIRE(spike.selected(data.cpu) == 20);
}

TEST_CASE("A late GPU poll leaves a gap before its measured interval") {
  Config cfg;
  cfg.refreshMs = 500;
  cfg.timelineSamples = 10;
  TuiState state;
  state.latest.gpus.resize(1);
  state.latest.gpus.front().watts = 75;
  const auto start = SampleClock::time_point{};
  updateGpuHistory(state, cfg, {start, 500ms}, "");
  updateGpuHistory(state, cfg, {start + 5s, 500ms}, "");
  const auto& data = state.customHistory;
  auto graph = history::project(history::Window(data, cfg, 21), data.gpus[0].power, TimelineAgg::Avg);
  REQUIRE(graph.columns.front().value == 75);
  REQUIRE(std::isnan(graph.columns[18].value));
  REQUIRE(graph.columns[19].value == 75);
  REQUIRE(graph.columns[20].value == 75);
}
