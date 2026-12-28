#pragma once

#include "test_framework.h"
#include "../src/aiz/tui/tui_widgets.h"

#include <bit>
#include <chrono>
#include <string>

namespace {

using namespace aiz;

// Timeline labels and values are aligned to opposite sides of the device box.
inline bool sameRow(const std::wstring& text, const std::wstring& label, const std::wstring& value) {
  for (auto pos = text.find(label); pos != std::wstring::npos; pos = text.find(label, pos + 1))
    if (text.find(value, pos) < text.find(L'\n', pos)) return true;
  return false;
}

struct Monitor {
  Monitor() { cfg.customView = kBarsView; }

  Config cfg;
  TuiState state;
  Viewport size{100, 36};
  Frame frame;

  void key(Command cmd) { applyCommand(state, cfg, cmd, size); }
  void openSaved() {
    key(Command::ViewTimelines);
    key(Command::CyclePreset);
    REQUIRE(state.preset == TimelinePreset::Saved);
  }
  void sampleMs(int ms) {
    updateDashboardHistory(state, cfg, SampleClock::time_point{} + std::chrono::milliseconds(ms));
  }
  void sample(int second) { sampleMs(second * 1000); }
  // A four-row Braille plot allows 16 distinct positive heights.
  int dots(int x, int top = 3, int rows = 4) {
    int height = 0;
    for (int y = top; y < top + rows; ++y) {
      const unsigned ch = frame.at(x, y).ch;
      if (ch >= 0x2800 && ch < 0x2900) height += std::popcount(ch - 0x2800);
    }
    return height;
  }
  std::wstring screen() {
    renderFrame(frame, size, state, cfg, false);
    std::wstring text;
    for (int y = 0; y < frame.height; ++y) {
      for (int x = 0; x < frame.width; ++x) text += frame.at(x, y).ch;
      text += L'\n';
    }
    return text;
  }
  void devices(int n) {
    state.latest.gpus.resize(n);
    state.customGpuCount = n;
    state.gpuDeviceNames.resize(n);
    for (int i = 0; i < n; ++i) {
      auto& gpu = state.latest.gpus[i];
      gpu.utilPct = i ? 80 : 10;
      gpu.vramTotalGiB = 16;
      gpu.vramUsedGiB = i ? 4 : 8;
      gpu.watts = i ? 130 : 160;
      gpu.tempC = i ? 60 : 40;
      gpu.pcieRxMBps = i ? 100 : 5;
      gpu.gpuClockMHz = i ? 1234 : 1700;
    }
    state.latest.pcieRx = Sample{105, "MiB/s", ""};
  }
};

}  // namespace
