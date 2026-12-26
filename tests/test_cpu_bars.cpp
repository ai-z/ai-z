#include <aiz/bench/bench.h>
#include <aiz/tui/tui_core.h>

#include "test_framework.h"

#include <string>

namespace {

std::wstring rowText(const aiz::Frame& frame, int y) {
  std::wstring row;
  for (int x = 0; x < frame.width; ++x) row += frame.at(x, y).ch;
  return row;
}

bool hasText(const aiz::Frame& frame, const std::wstring& text) {
  for (int y = 0; y < frame.height; ++y) {
    if (rowText(frame, y).find(text) != std::wstring::npos) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("CPU bars page through a narrow terminal without hiding the other metric rows") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.cpuDevice = "CPU model";
  state.ramDevice = "Memory";
  state.gpuDeviceNames = {"GPU"};
  state.latest.cpu = aiz::Sample{25.0, "%", ""};
  state.latest.cpuMax = aiz::Sample{100.0, "%", ""};
  state.latest.ramPct = aiz::Sample{60.0, "%", ""};
  state.latest.gpus.resize(1);
  state.latest.gpus.front().utilPct = 10.0;
  state.customGpuCount = 1;
  state.customHistory.gpus.resize(1);
  for (unsigned int i = 0; i < 23; ++i) {
    state.latest.cpuCores.push_back({0, i, 100.0});
  }
  state.latest.cpuCores.front().busyPct.reset();

  aiz::Frame frame;
  const aiz::Viewport narrow{24, 12};
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::applyCommand(state, cfg, aiz::Command::Activate);
  aiz::renderFrame(frame, narrow, state, cfg, false);
  REQUIRE(hasText(frame, L"0 ["));
  REQUIRE(hasText(frame, L"--]"));
  REQUIRE(hasText(frame, L"CPU 1-2/23"));
  REQUIRE(hasText(frame, L"PgUp/PgDn"));
  REQUIRE(!hasText(frame, L"2 ["));
  REQUIRE(hasText(frame, L"▾ GPU 0"));
  REQUIRE(hasText(frame, L"Usage"));
  REQUIRE(hasText(frame, L"10%"));
  aiz::applyCommand(state, cfg, aiz::Command::Down, narrow);
  aiz::renderFrame(frame, narrow, state, cfg, false);
  REQUIRE(hasText(frame, L"▾ CPU"));
  REQUIRE(hasText(frame, L"Hot"));
  REQUIRE(hasText(frame, L"RAM"));
  REQUIRE(!hasText(frame, L"▾ Memory"));
  aiz::applyCommand(state, cfg, aiz::Command::Down, narrow);
  aiz::renderFrame(frame, narrow, state, cfg, false);
  REQUIRE(hasText(frame, L"▾ I/O"));
  REQUIRE(hasText(frame, L"Net RX"));
  aiz::applyCommand(state, cfg, aiz::Command::Up, narrow);
  aiz::applyCommand(state, cfg, aiz::Command::Up, narrow);
  REQUIRE(rowText(frame, frame.height - 1).starts_with(L"ESC"));

  aiz::applyCommand(state, cfg, aiz::Command::CpuBarsPageDown, narrow);
  aiz::renderFrame(frame, narrow, state, cfg, false);
  REQUIRE(hasText(frame, L"2 ["));
  REQUIRE(hasText(frame, L"100%]"));
  REQUIRE(!hasText(frame, L"0 ["));

  aiz::applyCommand(state, cfg, aiz::Command::CpuBarsPageUp, narrow);
  aiz::renderFrame(frame, narrow, state, cfg, false);
  REQUIRE(hasText(frame, L"0 ["));

  for (std::size_t i = 0; i < state.latest.cpuCores.size(); ++i) {
    aiz::applyCommand(state, cfg, aiz::Command::CpuBarsPageDown, narrow);
  }
  aiz::renderFrame(frame, narrow, state, cfg, false);
  REQUIRE(hasText(frame, L"CPU 23-23/23"));
  REQUIRE(hasText(frame, L"22 ["));
  REQUIRE(hasText(frame, L"▾ GPU 0"));

  aiz::renderFrame(frame, {120, 32}, state, cfg, false);
  REQUIRE(hasText(frame, L"2 ["));
  REQUIRE(hasText(frame, L"22 ["));
  REQUIRE(!hasText(frame, L"PgUp/PgDn"));

  cfg.showCpuBars = false;
  aiz::renderFrame(frame, narrow, state, cfg, false);
  REQUIRE(!hasText(frame, L"22 ["));
  REQUIRE(!hasText(frame, L"25.0 %"));
  REQUIRE(hasText(frame, L"Hot"));

  cfg.showCpuBars = true;
  aiz::applyCommand(state, cfg, aiz::Command::ViewTimelines);
  aiz::renderFrame(frame, {120, 32}, state, cfg, false);
  REQUIRE(!hasText(frame, L"0 ["));
}

TEST_CASE("CPU bars distinguish processors with the same index in different groups") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.latest.cpuCores = {{0, 0, 10.0}, {1, 0, 100.0}};
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::applyCommand(state, cfg, aiz::Command::Activate);

  aiz::Frame frame;
  aiz::renderFrame(frame, {40, 8}, state, cfg, false);
  REQUIRE(hasText(frame, L"0,0 ["));
  REQUIRE(hasText(frame, L"1,0 ["));
  REQUIRE(hasText(frame, L"10%]"));
  REQUIRE(hasText(frame, L"100%]"));
}
