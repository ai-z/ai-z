#include "test_framework.h"
#include "../src/aiz/tui/tui_widgets.h"

#include <bit>
#include <chrono>
#include <string>

namespace {

using namespace aiz;

// Timeline labels and values are aligned to opposite sides of the device box.
bool sameRow(const std::wstring& text, const std::wstring& label, const std::wstring& value) {
  for (auto pos = text.find(label); pos != std::wstring::npos; pos = text.find(label, pos + 1))
    if (text.find(value, pos) < text.find(L'\n', pos)) return true;
  return false;
}

struct Monitor {
  Config cfg{.customView = kBarsView};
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

TEST_CASE("Intel client activity has its own chart and preserves per-GPU device readings") {
  Monitor ui;
  ui.devices(2);
  auto& gpu = ui.state.latest.gpus[0];
  gpu.utilPct.reset();
  gpu.clientBusyPct = 32;
  ui.state.latest.gpus[1].clientBusyPct = 5;
  ui.sample(1);
  ui.key(Command::ViewOverview);
  auto overview = ui.screen();
  REQUIRE(sameRow(overview, L"GPU 0 clients", L"32.0%"));
  REQUIRE(sameRow(overview, L"GPU 1:", L"80.0%"));

  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"Clients", L"32%"));
  gpu.clientBusyPct.reset();
  ui.sample(2);
  REQUIRE(sameRow(ui.screen(), L"Clients", L"N/A"));
  gpu.clientBusyPct = 50;
  gpu.utilPct = 0;
  ui.sample(3);
  ui.key(Command::ViewOverview);
  overview = ui.screen();
  REQUIRE(sameRow(overview, L"GPU 0:", L"0.0%"));
  REQUIRE(overview.find(L"GPU 0 clients") == std::wstring::npos);
}

TEST_CASE("LLM fits a live Radiance server, its cache, latency and local GPU into 80x24") {
  Monitor ui;
  ui.size = {80, 24};
  ui.devices(1);
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "a";
  server.engine = "Radiance";
  server.model = "Qwen4-35B-A3B";
  server.source = "metrics";
  server.active = 1;
  server.queued = 0;
  server.generation = 182.3;
  server.prompt = 0;
  server.kvPct = 67;
  server.kvType = "i8";
  server.kvMaxTokens = 500008;
  server.kvMaxGiB = 5.23;
  server.modelLimit = 500000;
  server.prefixHitPct = 96.8;
  server.draftAcceptedPct = 50.1;
  server.requests = 644;
  server.meanFirstMs = 1510;
  server.meanTokenMs = 5.5;
  server.meanRequestMs = 11430;
  server.meanQueueMs = 0;
  ui.sample(1);
  server.generation = 174.6;
  ui.sample(2);
  ui.key(Command::ViewLlm);
  REQUIRE(ui.state.screen == Screen::Llm);
  const auto screen = ui.screen();
  REQUIRE(sameRow(screen, L"Qwen4-35B-A3B", L"Radiance"));
  REQUIRE(sameRow(screen, L"Active 1", L"Queued 0"));
  REQUIRE(sameRow(screen, L"Generation", L"174.6 tok/s"));
  REQUIRE(screen.find(L"Peak 182.3 tok/s") != screen.npos);
  REQUIRE(sameRow(screen, L"Prefill", L"0.0 tok/s"));
  REQUIRE(sameRow(screen, L"KV cache · i8", L"67.0%"));
  REQUIRE(sameRow(screen, L"KV capacity", L"500,008 tokens"));
  REQUIRE(sameRow(screen, L"Context limit", L"500,000"));
  REQUIRE(sameRow(screen, L"KV max / GPU", L"5.23 GiB"));
  REQUIRE(sameRow(screen, L"Prefix hits", L"96.8%"));
  REQUIRE(sameRow(screen, L"Draft accepted", L"50.1%"));
  REQUIRE(sameRow(screen, L"First token", L"1.51 s"));
  REQUIRE(sameRow(screen, L"Inter-token", L"5.50 ms"));
  REQUIRE(sameRow(screen, L"Queue wait", L"0.00 ms"));
  REQUIRE(sameRow(screen, L"Requests", L"644"));
  REQUIRE(sameRow(screen, L"Local GPU 0", L"160 W"));
  REQUIRE(sameRow(screen, L"VRAM", L"8.0 / 16.0 GiB"));
  REQUIRE(screen.find(L"6LLM") != screen.npos);
  ui.key(Command::Toggle);
  server.generation = 0;
  ui.sample(3);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"174.6 tok/s"));
  REQUIRE(ui.screen().find(L"PAUSED") != screen.npos);
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"0.0 tok/s"));
  REQUIRE(!ui.state.frozen);
}

TEST_CASE("LLM scrolls completed time columns intact across throughput, cache and GPU charts") {
  // At 80 columns several polls share a cell. At 354 columns a single
  // poll can span multiple cells. Both must keep their original grouping.
  for (const int width : {80, 354}) {
    for (const auto mode : {TimelineAgg::Max, TimelineAgg::Avg}) {
      Monitor ui;
      ui.size = {width, 30};
      ui.cfg.timelineAgg = mode;
      ui.devices(1);
      ui.key(Command::ViewLlm);
      auto& server = ui.state.latest.inference.emplace_back();
      server.id = "server";
      server.requests = 1;
      auto& gpu = ui.state.latest.gpus.front();
      gpu.vramTotalGiB = 100;
      const auto poll = [&](int i, double value) {
        server.generation = server.prompt = server.kvPct = value;
        gpu.utilPct = gpu.vramUsedGiB = value;
        ui.sampleMs(i * 500);
      };
      for (int i = 0; i < 120; ++i) poll(i, 0);
      poll(120, 79);
      poll(121, 8);
      const int span = (width - 7) / 2;
      const auto bars = [&](int x, int y) {
        std::vector<int> heights;
        for (int i = 0; i < span; ++i)
          if (const int n = ui.dots(x + i, y, 4)) heights.push_back(n);
        return heights;
      };
      std::vector<int> expected;
      for (int i = 122; i <= 238; ++i) {
        poll(i, 0);
        if (i < 124 || (i > 137 && i % 7)) continue;
        ui.screen();
        if (expected.empty()) {
          expected = bars(2, 4);
          REQUIRE(!expected.empty());
          if (width == 80) {
            REQUIRE(expected.size() == 1);
            REQUIRE(expected.front() == (mode == TimelineAgg::Max ? 13 : 3));
          } else REQUIRE(expected.size() >= 2);
        }
        REQUIRE(bars(2, 4) == expected);
        REQUIRE(bars(2, 10) == expected);
        REQUIRE(bars(width - 2 - span, 5) == expected);
        REQUIRE(bars(2, 24) == expected);
        REQUIRE(bars(width - 2 - span, 24) == expected);
      }
    }
  }
}

TEST_CASE("Custom rate charts keep adjacent polls together as a completed column scrolls") {
  Monitor ui;
  ui.size = {80, 12};
  std::string error;
  ui.state.overrideView = parseCustomView(R"({"version":1,"title":"Rates","layout":{
    "type":"timeline","label":"Rate","metric":"llm.generation","height":4}})", error);
  REQUIRE(ui.state.overrideView);
  ui.key(Command::ViewCustom);
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "server";
  server.generation = 79;
  ui.sampleMs(60000);
  server.generation = 8;
  ui.sampleMs(60500);
  server.generation = 0;
  for (int ms = 61000; ms <= 67000; ms += 500) {
    ui.sampleMs(ms);
    REQUIRE(ui.screen().find(L"Rate: 0.0 tok/s / 100.0 tok/s") != std::wstring::npos);
    int occupied = 0;
    for (int x = 0; x < ui.size.width; ++x)
      if (ui.dots(x, 2, 4)) ++occupied;
    REQUIRE(occupied == 1);
  }
  ui.sample(122);
  REQUIRE(ui.screen().find(L"Rate: 0.0 tok/s / 100.0 tok/s") != std::wstring::npos);
}

TEST_CASE("Long LLM history retains the whole oldest column until it leaves the screen") {
  Monitor ui;
  ui.size = {80, 30};
  ui.cfg.timelineSamples = 960;
  ui.cfg.timelineAgg = TimelineAgg::Max;
  ui.key(Command::ViewLlm);
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "server";
  server.requests = 1;
  server.generation = 79;
  ui.sample(0);
  server.generation = 20;
  for (int i = 1; i <= 984; ++i) ui.sampleMs(500 * i);
  // At 492 s the first column still includes t=0, outside the exact 480 s peak window.
  REQUIRE(ui.screen().find(L"Peak 20.0 tok/s") != std::wstring::npos);
  REQUIRE(ui.dots(2, 4, 4) == 13);
  ui.sample(494);
  ui.screen();
  REQUIRE(ui.dots(2, 4, 4) == 3);
}

TEST_CASE("LLM keeps the throughput scale after a peak expires but updates the peak label") {
  Monitor ui;
  ui.size = {80, 30};
  ui.key(Command::ViewLlm);
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "server";
  server.requests = 1;
  server.generation = 120;
  ui.sample(0);
  server.generation = 25;
  ui.sample(4);
  REQUIRE(ui.screen().find(L"Peak 120.0 tok/s") != std::wstring::npos);
  const auto before = ui.dots(37, 4, 4);
  REQUIRE(before > 0);
  ui.sample(63);
  REQUIRE(ui.screen().find(L"Peak 25.0 tok/s") != std::wstring::npos);
  REQUIRE(ui.dots(37, 4, 4) == before);
  // Elapsed time leaves a gap between samples after a long stall.
  REQUIRE(ui.frame.at(28, 7).ch == L' ');
}

TEST_CASE("LLM keeps servers separate, scrolls on small screens and edits only inference sources") {
  Monitor ui;
  ui.key(Command::ViewLlm);
  REQUIRE(ui.screen().find(L"No server detected") != std::wstring::npos);
  ui.key(Command::ConfigureView);
  REQUIRE(ui.state.screen == Screen::ViewSettings);
  REQUIRE(ui.screen().find(L"Monitoring") != std::wstring::npos);
  ui.key(Command::Toggle);
  REQUIRE(!ui.state.draft.inference.enabled);
  ui.key(Command::Back);
  REQUIRE(ui.cfg.inference.enabled);
  REQUIRE(ui.state.screen == Screen::Llm);
  ui.devices(2);
  InferenceTelemetry first, second;
  first.id = "a";
  first.engine = "llama.cpp";
  first.source = "slots";
  first.generation = 42;
  first.contextUsed = 170;
  first.contextSize = 4096;
  second.id = "b";
  second.engine = "vLLM";
  second.generation = 88;
  second.kvPct = 0;
  ui.state.latest.inference = {first, second};
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"Context", L"4.2%"));
  REQUIRE(sameRow(ui.screen(), L"tokens", L"170 / 4,096"));
  REQUIRE(ui.screen().find(L"KV cache") == std::wstring::npos);
  ui.key(Command::Right);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"88.0 tok/s"));
  REQUIRE(sameRow(ui.screen(), L"KV cache", L"0.0%"));
  REQUIRE(ui.screen().find(L"42.0 tok/s") == std::wstring::npos);
  ui.state.latest.inference = {second, first};
  ui.sample(2);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"88.0 tok/s"));
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"Local GPU 1") == std::wstring::npos);
  ui.size = {40, 13};
  REQUIRE(ui.screen().find(L"Generation") != std::wstring::npos);
  for (int i = 0; i < 4; ++i) ui.key(Command::CustomPageDown);
  REQUIRE(ui.screen().find(L"Local GPU 0") != std::wstring::npos);
  ui.key(Command::Left);
  REQUIRE(ui.state.llmScroll == 0);
  ui.key(Command::ViewDmon);
  REQUIRE(ui.state.screen == Screen::Dmon);
  ui.key(Command::ViewLlm);
  ui.key(Command::ViewTimelines);
  REQUIRE(ui.state.screen == Screen::Timelines);
}

TEST_CASE("LLM distinguishes model listings, completed logs and disabled monitoring") {
  Monitor ui;
  ui.key(Command::ViewLlm);
  auto& s = ui.state.latest.inference.emplace_back();
  s.engine = "Ollama";
  s.source = "models";
  REQUIRE(ui.screen().find(L"loaded models only") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"tok/s") == std::wstring::npos);
  s.engine = "llama.cpp";
  s.source = "file";
  s.lastGeneration = 29.3;
  REQUIRE(sameRow(ui.screen(), L"Last generation", L"29.3 tok/s"));
  REQUIRE(ui.screen().find(L"Peak") == std::wstring::npos);
  ui.cfg.inference.enabled = false;
  REQUIRE(ui.screen().find(L"monitoring is off") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"29.3") == std::wstring::npos);
}

TEST_CASE("GPU focus follows the user across dashboards and the process filter") {
  Monitor ui;
  ui.devices(2);
  ui.sample(1);
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"Total PCIe RX", L"105.0 MiB/s"));
  ui.key(Command::ViewOverview);
  ui.key(Command::CycleGpu);
  ui.key(Command::CycleGpu);
  auto text = ui.screen();
  REQUIRE(text.find(L"[Tab] GPU 1") != std::wstring::npos);
  REQUIRE(text.find(L"> GPU 1") != std::wstring::npos);
  REQUIRE(text.find(L"4.0/16.0 GiB") != std::wstring::npos);
  REQUIRE(text.find(L"12.0 free") != std::wstring::npos);

  ui.key(Command::ViewTimelines);
  text = ui.screen();
  REQUIRE(text.find(L"▾ GPU 1") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Usage", L"80.0 %"));
  REQUIRE(sameRow(text, L"Power", L"130.0 W"));
  REQUIRE(sameRow(text, L"Temp", L"60.0 C"));
  REQUIRE(sameRow(text, L"VRAM", L"25.0 %"));
  REQUIRE(sameRow(text, L"PCIe RX", L"100.0 MiB/s"));
  REQUIRE(text.find(L"GPU 0") == std::wstring::npos);
  REQUIRE(text.find(L"Total PCIe") == std::wstring::npos);

  ui.key(Command::ViewCustom);
  text = ui.screen();
  REQUIRE(text.find(L"GPU 0") == std::wstring::npos);
  REQUIRE(text.find(L"▾ GPU 1") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Clock", L"1234.0 MHz"));
  REQUIRE(text.find(L"1700.0 MHz") == std::wstring::npos);
  REQUIRE(sameRow(text, L"MemCtrl", L"N/A"));

  ui.key(Command::NavProcesses);
  updateProcesses(ui.state, {{1, "a", "", 1, 0, 1, 0, {}, 0}, {2, "b", "", 2, 0, 2, 0, {}, 1}});
  const auto& processes = ui.state.processes;
  REQUIRE(processes.visible.size() == 1);
  REQUIRE(processes.rows[processes.visible.front()].pid == 2);
  ui.key(Command::CycleGpu);
  REQUIRE(processes.visible.size() == 2);
  REQUIRE(!ui.state.selectedGpu());
  ui.key(Command::CycleGpu);
  ui.key(Command::Back);
  ui.key(Command::ViewOverview);
  REQUIRE(ui.screen().find(L"> GPU 0") != std::wstring::npos);
  ui.key(Command::NavProcesses);
  ui.key(processKey('G'));
  REQUIRE(!ui.state.selectedGpu());
}

TEST_CASE("Absent and single GPUs have no selector and never borrow a PCIe reading") {
  Monitor ui;
  for (const int count : {0, 1}) {
    ui.devices(count);
    if (count) ui.state.latest.gpus[0].pcieRxMBps.reset();
    ui.sample(count);
    for (const auto cmd : {Command::ViewOverview, Command::ViewTimelines, Command::ViewDmon, Command::ViewCustom}) {
      ui.key(cmd);
      ui.key(Command::CycleGpu);
      REQUIRE(!ui.state.selectedGpu());
      const auto text = ui.screen();
      REQUIRE(text.find(L"[Tab]") == std::wstring::npos);
      REQUIRE(text.find(L"105.0 MiB/s") == std::wstring::npos);
      if (!count) REQUIRE(text.find(L"GPU 0") == std::wstring::npos);
    }
  }
}

TEST_CASE("System-wide PCIe counters stay labeled and do not follow a selected adapter") {
  Monitor ui;
  ui.devices(2);
  for (auto& gpu : ui.state.latest.gpus) gpu.pcieRxMBps.reset();
  ui.state.latest.pcieRx = Sample{72, "MiB/s", "pdh"};
  ui.sample(1);
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"System PCIe RX", L"72.0 MiB/s"));
  ui.key(Command::CycleGpu);
  REQUIRE(sameRow(ui.screen(), L"PCIe RX", L"N/A"));
  REQUIRE(ui.screen().find(L"72.0 MiB/s") == std::wstring::npos);
}

TEST_CASE("Activity fits four GPUs at 80x24 and pages before shrinking either history below two rows") {
  Monitor ui;
  ui.size = {80, 24};
  ui.devices(4);
  ui.cfg.showGpuClock = ui.cfg.showGpuMemClock = true;
  for (int i = 0; i < 4; ++i) {
    auto& gpu = ui.state.latest.gpus[i];
    gpu.utilPct = 100.0 - 12.5 * i;
    gpu.smActivePct = 12.5 * (i + 1);
  }
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto text = ui.screen();
  REQUIRE(ui.state.preset == TimelinePreset::Activity);
  REQUIRE(text.find(L"MHz") == std::wstring::npos);
  REQUIRE(text.find(L"VRAM") != std::wstring::npos);
  REQUIRE(text.find(L"Power") != std::wstring::npos);
  REQUIRE(ui.frame.at(30, 1).ch == L'-');
  for (int i = 0; i < 4; ++i) {
    REQUIRE(text.find(L"▾ GPU " + std::to_wstring(i)) != std::wstring::npos);
    const int top = 3 + 5 * i;
    if (i) REQUIRE(ui.frame.at(79, top - 1).ch == L'─');
    REQUIRE(ui.frame.at(28, top).ch == L'├');
    REQUIRE(ui.frame.at(28, top + 2).ch == L'├');
    for (int x = 30; x < 80; ++x) REQUIRE(ui.frame.at(x, top + 1).underline);
    REQUIRE(ui.dots(79, top, 2) == 8 - i);
    REQUIRE(ui.dots(79, top + 2, 2) == i + 1);
  }
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"▾ CPU") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"▾ I/O") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"▾ GPU") == std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  ui.key(Command::CpuBarsPageUp);
  ui.size.height = 23;
  REQUIRE(ui.screen().find(L"GPU 3") == std::wstring::npos);
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"GPU 3") != std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  REQUIRE(ui.screen().find(L"GPU 0") != std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▸ GPU 2") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"▾ GPU 3") != std::wstring::npos);
  ui.key(Command::Activate);
  ui.key(Command::CycleGpu);
  ui.size = {100, 40};
  ui.key(Command::CyclePreset);
  REQUIRE(ui.state.preset == TimelinePreset::Saved);
  REQUIRE(sameRow(ui.screen(), L"Clock", L"1700.0 MHz"));
}

TEST_CASE("Activity reserves half the timeline area for GPUs and a quarter each for CPU and I/O") {
  Monitor ui;
  ui.devices(2);
  ui.state.latest.gpus[0].smActivePct = 25;
  ui.state.latest.gpus[1].smActivePct = 50;
  auto& server = ui.state.latest.inference.emplace_back();
  server.engine = "llama.cpp";
  server.id = "model";
  server.generation = 20;
  ui.sample(0);
  ui.size = {80, 24};
  ui.key(Command::ViewTimelines);
  REQUIRE(ui.screen().find(L"▾ GPU 1") != std::wstring::npos);
  REQUIRE(ui.frame.at(1, 7).ch == L'▾');
  REQUIRE(ui.frame.at(3, 12).ch == L'C');
  REQUIRE(ui.frame.at(3, 17).ch == L'I');
  ui.key(Command::CycleGpu);
  for (const auto size : {Viewport{80, 24}, Viewport{100, 32}, Viewport{120, 40}, Viewport{160, 56}}) {
    ui.size = size;
    const auto text = ui.screen();
    const int quarter = (size.height - 4) / 4;
    REQUIRE(text.find(L"▾ GPU 1") == text.npos);
    REQUIRE(text.find(L"▾ CPU") != text.npos);
    REQUIRE(text.find(L"▾ I/O") != text.npos);
    REQUIRE(ui.frame.at(3, 2 + 2 * quarter).ch == L'C');
    REQUIRE(ui.frame.at(3, 2 + 3 * quarter).ch == L'I');
    REQUIRE(text.find(L"Disk Write") != text.npos);
    REQUIRE(text.find(L"Net TX") == text.npos);
    REQUIRE(text.find(L"Generation") == text.npos);
    REQUIRE(text.find(L"PgDn") != text.npos);
  }
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(sameRow(ui.screen(), L"Generation", L"20.0 tok/s"));
  REQUIRE(ui.screen().find(L"PgUp") != std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▸ I/O") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"Disk Read") == std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▾ I/O") != std::wstring::npos);
}

TEST_CASE("Compact I/O timelines share scales and follow the frozen CPU and GPU poll") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& live = ui.state.latest;
  live.diskRead = Sample{50, "MiB/s", ""};
  live.diskWrite = Sample{25, "MiB/s", ""};
  live.netRx = Sample{2.5 / 1024, "MiB/s", ""};
  live.netTx = Sample{1.25 / 1024, "MiB/s", ""};
  live.cpu = Sample{10, "%", ""};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  auto text = ui.screen();
  REQUIRE(sameRow(text, L"Disk Read", L"50.0 MiB/s"));
  REQUIRE(sameRow(text, L"Disk Write", L"25.0 MiB/s"));
  REQUIRE(text.find(L"Net RX") == text.npos);
  REQUIRE(text.find(L"Net TX") == text.npos);
  REQUIRE(ui.frame.at(29, 18).ch == L'╴');
  REQUIRE(ui.frame.at(29, 20).ch == L'╴');
  REQUIRE(ui.dots(79, 18, 2) == 4);
  REQUIRE(ui.dots(79, 20, 2) == 2);
  REQUIRE(ui.frame.at(79, 19).underline);
  live.diskRead = Sample{0, "MiB/s", ""};
  live.diskWrite.reset();
  live.cpu = Sample{20, "%", ""};
  ui.sample(2);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Disk Write", L"N/A"));
  REQUIRE(ui.frame.at(79, 19).ch == L'·');
  REQUIRE(ui.frame.at(79, 21).ch == L' ');
  ui.key(Command::Toggle);
  ui.key(Command::Left);
  ui.key(Command::ZoomIn);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"10.0 %"));
  REQUIRE(sameRow(text, L"Disk Write", L"25.0 MiB/s"));
  REQUIRE(ui.dots(76, 20, 2) == 2);
  REQUIRE(ui.frame.at(76, 21).style == static_cast<std::uint16_t>(Style::FooterActive));
  ui.size = {120, 40};
  ui.screen();
  REQUIRE(ui.dots(114, 30, 4) == 8);
  REQUIRE(ui.dots(114, 34, 4) == 4);
}

TEST_CASE("Network histories are opt-in and H. Bars keeps both live network rates") {
  Monitor ui;
  ui.cfg.showNetRx = ui.cfg.showNetTx = true;
  ui.state.latest.netRx = Sample{15, "MiB/s", ""};
  ui.state.latest.netTx = Sample{10, "MiB/s", ""};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto activity = ui.screen();
  REQUIRE(activity.find(L"Net RX") == activity.npos);
  REQUIRE(activity.find(L"Net TX") == activity.npos);
  ui.key(Command::ViewCustom);
  REQUIRE(sameRow(ui.screen(), L"Net RX", L"15.0 MiB/s"));
  REQUIRE(sameRow(ui.screen(), L"Net TX", L"10.0 MiB/s"));
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"Net RX", L"15.0 MiB/s"));
  REQUIRE(sameRow(ui.screen(), L"Net TX", L"10.0 MiB/s"));
}

TEST_CASE("Short terminals fit both disk histories and expand them on resize") {
  Monitor ui;
  ui.size = {80, 8};
  ui.state.latest.diskRead = Sample{50, "MiB/s", ""};
  ui.state.latest.diskWrite = Sample{25, "MiB/s", ""};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  ui.key(Command::Down);
  auto text = ui.screen();
  REQUIRE(text.find(L"▾ I/O") != text.npos);
  REQUIRE(text.find(L"Disk Read") != text.npos);
  REQUIRE(text.find(L"Disk Write") != text.npos);
  REQUIRE(ui.frame.at(79, 3).ch == L'▄');
  REQUIRE(ui.frame.at(79, 4).ch == L'┄');
  REQUIRE(ui.frame.at(79, 5).ch == L'▂');
  ui.size = {80, 24};
  text = ui.screen();
  REQUIRE(text.find(L"Disk Read") != text.npos);
  REQUIRE(text.find(L"Disk Write") != text.npos);
  REQUIRE(ui.frame.at(3, 12).ch == L'I');
}

TEST_CASE("H. Bars aligns four GPU boxes with Timelines and shows current percentages on a shared scale") {
  Monitor ui;
  ui.devices(4);
  ui.size = {80, 24};
  for (int i = 0; i < 4; ++i) {
    auto& gpu = ui.state.latest.gpus[i];
    gpu.utilPct = i * 30;
    gpu.smActivePct = 100 - 10 * i;
    gpu.pcieLinkGen = 4;
    gpu.pcieLinkWidth = 16;
    gpu.pcieTxMBps = i + 1;
  }
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  ui.screen();
  const auto timelines = ui.frame;
  ui.key(Command::ViewCustom);
  const auto text = ui.screen();
  REQUIRE(text.find(L"100%") != text.npos);
  REQUIRE(text.find(L"Now") == text.npos);
  REQUIRE(text.find(L"PCIe Gen4 x16") != text.npos);
  REQUIRE(sameRow(text, L"TX", L"4.0 MiB/s"));
  for (int i = 0; i < 4; ++i) {
    const int top = 3 + i * 5;
    REQUIRE(text.find(L"▾ GPU " + std::to_wstring(i)) != text.npos);
    REQUIRE(ui.frame.at(0, top - 1).ch == L'╭');
    REQUIRE(ui.frame.at(0, top + 3).ch == L'╰');
    for (int y = top; y < top + 3; ++y) {
      REQUIRE(ui.frame.at(28, y).ch == L'├');
      REQUIRE(ui.frame.at(29, y).ch == L'╴');
      for (int x = 0; x < 28; ++x) REQUIRE(ui.frame.at(x, y).ch == timelines.at(x, y).ch);
    }
    for (int x = 0; x < 50; ++x) {
      REQUIRE(ui.frame.at(30 + x, top).ch == (x < 15 * i ? L'▆' : L'·'));
      REQUIRE(ui.frame.at(30 + x, top + 2).ch == (x < 50 - 5 * i ? L'▆' : L'·'));
    }
  }
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"▾ CPU") != text.npos);
  REQUIRE(ui.screen().find(L"▾ I/O") != text.npos);
  ui.key(Command::CpuBarsPageUp);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▸ GPU 3") != text.npos);
  ui.key(Command::ViewTimelines);
  REQUIRE(ui.screen().find(L"▸ GPU 3") != text.npos);
  ui.key(Command::Right);
  ui.key(Command::ViewCustom);
  REQUIRE(ui.screen().find(L"▾ GPU 3") != text.npos);
}

TEST_CASE("H. Bars fits GPU details, CPU with RAM, and I/O at 80x24") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& live = ui.state.latest;
  live.gpus[0].memActivityPct = 40;
  live.gpus[0].encoderUtilPct = 60;
  live.gpus[0].decoderUtilPct = 0;
  live.cpu = Sample{20, "%", ""};
  live.cpuMax = Sample{80, "%", ""};
  live.ramPct = Sample{65, "%", ""};
  for (unsigned i = 0; i < 16; ++i) live.cpuCores.push_back({0, i, double(i)});
  live.diskRead = Sample{80, "MiB/s", ""};
  live.diskWrite = Sample{40, "MiB/s", ""};
  live.netRx = Sample{4.0 / 1024, "MiB/s", ""};
  live.netTx = Sample{2.0 / 1024, "MiB/s", ""};
  ui.sample(0);
  ui.key(Command::ViewCustom);
  const auto text = ui.screen();
  REQUIRE(sameRow(text, L"MCtrl", L"40%"));
  REQUIRE(sameRow(text, L"Enc", L"60%"));
  REQUIRE(sameRow(text, L"Dec", L"0%"));
  REQUIRE(text.find(L"▾ Memory") == text.npos);
  REQUIRE(text.find(L"▾ CPU") < text.find(L"│ RAM"));
  REQUIRE(text.find(L"│ RAM") < text.find(L"▾ I/O"));
  REQUIRE(sameRow(text, L"RAM", L"65.0 %"));
  REQUIRE(sameRow(text, L"Disk Read", L"80.0 MiB/s"));
  REQUIRE(sameRow(text, L"Disk Write", L"40.0 MiB/s"));
  REQUIRE(sameRow(text, L"Net RX", L"4.0 KiB/s"));
  REQUIRE(sameRow(text, L"Net TX", L"2.0 KiB/s"));
  REQUIRE(sameRow(text, L"Disk Write", L"100 MiB/s"));
  REQUIRE(sameRow(text, L"Net TX", L"5 KiB/s"));
  // Equal fractions of different scales fill the same number of cells.
  for (int x = 30; x < 67; ++x) {
    REQUIRE(ui.frame.at(x, 17).ch == (x < 60 ? L'▆' : L'·'));
    REQUIRE(ui.frame.at(x, 18).ch == (x < 45 ? L'▆' : L'·'));
    REQUIRE(ui.frame.at(x, 19).ch == ui.frame.at(x, 17).ch);
    REQUIRE(ui.frame.at(x, 20).ch == ui.frame.at(x, 18).ch);
  }
  REQUIRE(text.find(L"All cores (16)") != text.npos);
  REQUIRE(sameRow(text, L"PgUp/PgDn", L"1/3"));
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(sameRow(ui.screen(), L"PgUp/PgDn", L"2/3"));
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"15 [") != text.npos);
  ui.key(Command::Down);
  ui.key(Command::Activate);
  const auto folded = ui.screen();
  REQUIRE(folded.find(L"▸ CPU") != text.npos);
  REQUIRE(folded.find(L"│ RAM") == text.npos);
  REQUIRE(folded.find(L"Disk Read") != text.npos);
  ui.key(Command::Down);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"▸ I/O") != text.npos);
  REQUIRE(ui.screen().find(L"Disk Read") == text.npos);
  REQUIRE(ui.screen().find(L"Net TX") == text.npos);
}

TEST_CASE("CPU boxes show RAM used and total in GB without changing the live percentage bar") {
  Monitor ui;
  ui.size = {80, 24};
  ui.devices(1);
  auto& live = ui.state.latest;
  constexpr double gibPerGB = 1e9 / 1073741824.0;
  live.ram = RamUsage{86.1 * gibPerGB, 128 * gibPerGB, 100 * 86.1 / 128};
  live.ramPct = Sample{live.ram->usedPct, "%", ""};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  auto text = ui.screen();
  REQUIRE(sameRow(text, L"│ RAM", L"86.1 GB/128 GB"));
  REQUIRE(ui.frame.at(2, 14).ch == L'H');
  REQUIRE(ui.frame.at(2, 15).ch == L'R');
  REQUIRE(ui.frame.at(28, 15).ch == L'│');
  REQUIRE(ui.frame.at(0, 16).ch == L'╰');
  for (int x = 1; x < 28; ++x) REQUIRE(ui.frame.at(x, 16).ch == L'─');
  REQUIRE(ui.frame.at(28, 16).ch == L'╯');
  REQUIRE(ui.frame.at(3, 17).ch == L'I');
  ui.key(Command::ViewCustom);
  text = ui.screen();
  REQUIRE(sameRow(text, L"│ RAM", L"86.1 GB/128 GB"));
  REQUIRE(sameRow(text, L"│ RAM", L"67.3%"));
  const int ramRow = static_cast<int>(text.find(L"│ RAM") / (ui.frame.width + 1));
  REQUIRE(ui.frame.at(54, ramRow).ch == L'▆');
  REQUIRE(ui.frame.at(55, ramRow).ch == L'·');
  ui.key(Command::ViewOverview);
  REQUIRE(sameRow(ui.screen(), L"RAM used / total", L"86.1 GB/128 GB"));
  ui.key(Command::ViewCustom);
  ui.size = {42, 24};
  REQUIRE(sameRow(ui.screen(), L"│ RAM", L"86.1/128 GB  67%"));
  ui.cfg.showRamBars = false;
  REQUIRE(ui.screen().find(L"86.1 GB/128 GB") == text.npos);
}

TEST_CASE("Timelines fit RAM inside short CPU boxes and keep summary statistics when taller") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 20};
  ui.state.latest.cpu = Sample{25, "%", ""};
  ui.state.latest.cpuMax = Sample{80, "%", ""};
  ui.state.latest.ram = RamUsage{8, 32, 25};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto compact = ui.screen();
  REQUIRE(sameRow(compact, L"Usage 25%", L"Hot 80%"));
  REQUIRE(sameRow(compact, L"│ RAM", L"8.6 GB/34.4 GB"));
  REQUIRE(compact.find(L"╰ RAM") == compact.npos);
  ui.size.height = 32;
  const auto tall = ui.screen();
  REQUIRE(tall.find(L"Hottest Core") < tall.find(L"│ RAM"));
  REQUIRE(tall.find(L"│ RAM") < tall.find(L"Avg 25.0"));
  REQUIRE(sameRow(tall, L"Avg 25.0", L"Peak 30s 25.0"));
}

TEST_CASE("RAM totals follow the timeline cursor through capacity changes and gaps") {
  Monitor ui;
  ui.size = {80, 24};
  auto& live = ui.state.latest;
  auto poll = [&](int sec, double used, double total) {
    live.ram = RamUsage{used, total, 100 * used / total};
    live.ramPct = Sample{live.ram->usedPct, "%", ""};
    ui.sample(sec);
  };
  poll(0, 0, 16);
  live.ram.reset();
  live.ramPct.reset();
  ui.sample(1);
  poll(2, 8, 32);
  ui.key(Command::ViewTimelines);
  ui.key(Command::Toggle);
  poll(3, 16, 64);
  REQUIRE(sameRow(ui.screen(), L"│ RAM", L"8.6 GB/34.4 GB"));
  ui.key(Command::Left);
  REQUIRE(ui.screen().find(L"RAM ") == std::wstring::npos);
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"│ RAM", L"0.0 GB/17.2 GB"));
  ui.key(Command::ViewCustom);
  REQUIRE(sameRow(ui.screen(), L"│ RAM", L"17.2 GB/68.7 GB"));
}

TEST_CASE("H. Bars keeps GPU activity rows stable through missing polls and supports combined video") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& gpu = ui.state.latest.gpus[0];
  gpu.memActivityPct = 0;
  gpu.videoActivityPct = 20;
  ui.sample(0);
  ui.key(Command::ViewCustom);
  auto text = ui.screen();
  REQUIRE(sameRow(text, L"MCtrl", L"0%"));
  REQUIRE(sameRow(text, L"Video", L"20%"));
  REQUIRE(text.find(L"Enc") == text.npos);
  REQUIRE(text.find(L"Dec") == text.npos);
  gpu.memActivityPct.reset();
  gpu.videoActivityPct.reset();
  ui.sample(1);
  text = ui.screen();
  REQUIRE(sameRow(text, L"MCtrl", L"N/A"));
  REQUIRE(sameRow(text, L"Video", L"N/A"));
  ui.cfg.showGpuMemBars = ui.cfg.showGpuEncBars = ui.cfg.showGpuDecBars = false;
  text = ui.screen();
  REQUIRE(text.find(L"MCtrl") == text.npos);
  REQUIRE(text.find(L"Video") == text.npos);
}

TEST_CASE("I/O directions respect H. Bars settings without changing Timelines") {
  Monitor ui;
  ui.cfg.showDiskWriteBars = ui.cfg.showNetRxBars = false;
  ui.cfg.showDiskRead = ui.cfg.showNetRx = ui.cfg.showRam = true;
  ui.state.latest.diskRead = Sample{0, "MiB/s", ""};
  ui.sample(0);
  ui.key(Command::ViewCustom);
  for (int i = 0; i < 2; ++i) {
    if (i) ui.key(Command::CyclePreset);
    const auto text = ui.screen();
    REQUIRE(text.find(L"▾ I/O") != text.npos);
    REQUIRE(sameRow(text, L"Disk Read", L"0.0 MiB/s"));
    REQUIRE(sameRow(text, L"Net TX", L"N/A"));
    REQUIRE(text.find(L"Disk Write") == text.npos);
    REQUIRE(text.find(L"Net RX") == text.npos);
    REQUIRE(text.find(L"▾ Memory") == text.npos);
  }
  ui.cfg.showDiskReadBars = ui.cfg.showNetTxBars = false;
  REQUIRE(ui.screen().find(L"▾ I/O") == std::wstring::npos);
  ui.key(Command::ViewTimelines);
  const auto timelines = ui.screen();
  REQUIRE(timelines.find(L"▾ Memory") != timelines.npos);
  REQUIRE(timelines.find(L"▾ Disk") != timelines.npos);
  REQUIRE(timelines.find(L"▾ Network") != timelines.npos);
}

TEST_CASE("H. Bars keeps VRAM and unavailable SM separate and stays live during timeline inspection") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 9};
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  ui.key(Command::Toggle);
  ui.state.latest.gpus[0].utilPct = 70;
  ui.sample(1);
  ui.key(Command::ViewCustom);
  const auto text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"70%"));
  REQUIRE(sameRow(text, L"VRAM", L"50%"));
  REQUIRE(sameRow(text, L"SM", L"N/A"));
  REQUIRE(text.find(L"SMAM") == text.npos);
  REQUIRE(ui.frame.at(54, 4).ch == L'▆');
  REQUIRE(ui.frame.at(55, 4).ch == L'·');
  REQUIRE(ui.frame.at(30, 5).ch == L' ');
  ui.key(Command::Left);
  REQUIRE(ui.screen().find(L"▸ GPU 0") != text.npos);
  ui.key(Command::Right);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"10%"));
  REQUIRE(ui.state.frozen);
}

TEST_CASE("Saved bars label their full scale and keep meter lengths aligned across units") {
  Monitor ui;
  ui.size = {88, 24};  // 36 columns for labels, 39 for bars and 13 for the scale.
  ui.devices(1);
  ui.cfg.showCpuBars = ui.cfg.showCpuHotBars = ui.cfg.showRamBars = false;
  ui.cfg.showDiskReadBars = ui.cfg.showDiskWriteBars = ui.cfg.showNetRxBars = ui.cfg.showNetTxBars = false;
  ui.cfg.showGpuMemBars = ui.cfg.showGpuMemClockBars = false;
  ui.cfg.showGpuEncBars = ui.cfg.showGpuDecBars = false;
  ui.cfg.showPcieRxBars = ui.cfg.showPcieTxBars = ui.cfg.showVramBars = false;
  auto& gpu = ui.state.latest.gpus[0];
  gpu.utilPct = 50;
  gpu.gpuClockMHz = 1500;
  ui.sample(0);
  ui.key(Command::ViewCustom);
  ui.key(Command::CyclePreset);
  auto text = ui.screen();
  REQUIRE(ui.state.preset == TimelinePreset::Saved);
  REQUIRE(text.find(L"Scale") != text.npos);
  REQUIRE(sameRow(text, L"Clock", L"3000 MHz"));
  REQUIRE(text.find(L"VRAM") == text.npos);
  for (int x = 36; x < 75; ++x) {
    REQUIRE(ui.frame.at(x, 3).ch == (x < 56 ? L'▆' : L'·'));
    REQUIRE(ui.frame.at(x, 5).ch == ui.frame.at(x, 3).ch);
  }
  gpu.utilPct = 0;
  gpu.gpuClockMHz.reset();
  ui.sample(1);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Clock", L"N/A"));
  REQUIRE(ui.frame.at(36, 3).ch == L'·');
  REQUIRE(ui.frame.at(36, 5).ch == L' ');
  ui.key(Command::ViewTimelines);
  REQUIRE(ui.screen().find(L"T Saved") != text.npos);
}

TEST_CASE("Activity follows the selected GPU and poll for PCIe generation, lanes and both directions") {
  Monitor ui;
  ui.devices(2);
  ui.cfg.showPcieRx = ui.cfg.showPcieTx = false;
  ui.size = {80, 24};
  auto& gpu = ui.state.latest.gpus[1];
  gpu.pcieLinkGen = 4;
  gpu.pcieLinkWidth = 8;
  gpu.pcieRxMBps = 12.5;
  gpu.pcieTxMBps = 0;
  gpu.smActivePct = 67;
  ui.sample(0);
  gpu.pcieLinkGen = 1;
  gpu.pcieLinkWidth = 4;
  gpu.pcieRxMBps = 128;
  gpu.pcieTxMBps = 1024;
  gpu.pcieEstimated = true;
  ui.sample(1);
  ui.key(Command::ViewTimelines);
  ui.key(Command::CycleGpu);
  ui.key(Command::CycleGpu);
  const auto current = ui.screen();
  REQUIRE(current.find(L"GPU 0") == std::wstring::npos);
  REQUIRE(sameRow(current, L"PCIe", L"Gen1 x4"));
  REQUIRE(sameRow(current, L"RX", L"~128 MiB/s"));
  REQUIRE(sameRow(current, L"TX", L"~1.1 GB/s"));
  REQUIRE(current.find(L"┄┄┄┄") != std::wstring::npos);
  ui.key(Command::Toggle);
  ui.key(Command::Left);
  const auto past = ui.screen();
  REQUIRE(sameRow(past, L"PCIe", L"Gen4 x8"));
  REQUIRE(sameRow(past, L"RX", L"12.5 MiB/s"));
  REQUIRE(sameRow(past, L"TX", L"0.0 MiB/s"));
  REQUIRE(past.find(L"~") == std::wstring::npos);
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen().find(L"Gen4 x8") != std::wstring::npos);
}

TEST_CASE("Activity keeps PCIe totals distinct from unavailable and narrow directional readings") {
  Monitor ui;
  ui.devices(1);
  ui.size = {80, 24};
  auto& gpu = ui.state.latest.gpus[0];
  gpu.pcieRxMBps.reset();
  gpu.pcieCombinedGBps = 12.5;
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto combined = ui.screen();
  REQUIRE(combined.find(L"RX+TX") != std::wstring::npos);
  REQUIRE(combined.find(L"12.5 GB/s") != std::wstring::npos);
  REQUIRE(combined.find(L"105") == std::wstring::npos);
  gpu.pcieCombinedGBps.reset();
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"RX", L"N/A"));
  REQUIRE(sameRow(ui.screen(), L"TX", L"N/A"));
  ui.size = {42, 16};
  gpu.pcieRxMBps = 20000;
  gpu.pcieTxMBps = 30000;
  gpu.pcieLinkGen = 5;
  gpu.pcieLinkWidth = 16;
  ui.sample(2);
  const auto narrow = ui.screen();
  REQUIRE(narrow.find(L"Gen5 x16") != std::wstring::npos);
  REQUIRE(sameRow(narrow, L"RX", L"21.0GB/s"));
  REQUIRE(sameRow(narrow, L"TX", L"31.5GB/s"));
}

TEST_CASE("Activity keeps one plot on unsupported GPUs and two on supported GPUs") {
  Monitor ui;
  ui.devices(2);
  ui.size = {80, 13};  // Four rows for GPU 0 and five for GPU 1.
  ui.state.latest.gpus[1].smActivePct = 50;
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"10%"));
  REQUIRE(sameRow(text, L"SM", L"N/A"));
  REQUIRE(sameRow(text, L"SM", L"50%"));
  REQUIRE(ui.dots(79, 9, 2) == 4);
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"GPU 1") == std::wstring::npos);
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"GPU 0") == std::wstring::npos);
  REQUIRE(sameRow(ui.screen(), L"SM", L"50%"));
}

TEST_CASE("Activity distinguishes unavailable SM counters, zero load and missing polls") {
  Monitor ui;
  ui.devices(1);
  ui.cfg.showCpu = false;
  ui.size = {93, 9};  // 61 plot columns, one per second including the endpoints.
  auto& gpu = ui.state.latest.gpus[0];
  gpu.utilPct = 50;
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"SM", L"N/A"));
  REQUIRE(ui.dots(92) == 8);  // Usage takes all four rows.
  gpu.smActivePct = 0;
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"SM", L"0%"));
  REQUIRE(ui.dots(92, 3, 2) == 4);
  REQUIRE(ui.frame.at(92, 6).ch == L'·');
  gpu.smActivePct = 25;
  ui.sample(2);
  gpu.smActivePct.reset();
  gpu.tempC = 80;
  ui.sample(3);
  REQUIRE(sameRow(ui.screen(), L"SM", L"N/A"));
  REQUIRE(ui.frame.at(92, 6).ch == L' ');
  REQUIRE(ui.dots(91, 5, 2) == 2);
  ui.key(Command::Toggle);
  ui.key(Command::Left);
  const auto paused = ui.screen();
  REQUIRE(sameRow(paused, L"SM", L"25%"));
  REQUIRE(sameRow(paused, L"Temp", L"40C"));
  REQUIRE(paused.find(L"80C") == std::wstring::npos);
}

TEST_CASE("GPU usage extends to the busier PCIe direction on a shared percentage scale") {
  for (const auto style : {TimelineGraphStyle::Braille, TimelineGraphStyle::Smooth, TimelineGraphStyle::Block}) {
    Monitor ui;
    ui.size = {93, 9};
    ui.cfg.timelineGraphStyle = style;
    ui.cfg.colorTheme = ColorTheme::Colorful;
    ui.devices(1);
    auto& gpu = ui.state.latest.gpus[0];
    gpu.utilPct = 25;
    gpu.pcieLinkGen = 1;
    gpu.pcieLinkWidth = 4;  // 1 GB/s each way, reported rates use MiB/s.
    gpu.pcieRxMBps = 500000000.0 / (1 << 20);
    gpu.pcieTxMBps = 750000000.0 / (1 << 20);
    ui.sample(0);
    ui.key(Command::ViewTimelines);
    const auto text = ui.screen();
    REQUIRE(sameRow(text, L"Usage", L"25%"));
    REQUIRE(sameRow(text, L"PCIe", L"75%"));
    REQUIRE(ui.frame.at(92, 3).ch == L' ');
    for (int y = 4; y <= 6; ++y) {
      REQUIRE(ui.frame.at(92, y).ch != L' ');
      REQUIRE(ui.frame.at(92, y).style == static_cast<std::uint16_t>(y == 6 ? Style::Gpu : Style::Warning));
    }
    ui.cfg.showCpu = ui.cfg.showCpuHot = ui.cfg.showPcieRx = false;
    ui.cfg.showGpuTemp = ui.cfg.showGpuPower = ui.cfg.showVram = false;
    ui.size = {97, 10};
    ui.key(Command::CyclePreset);
    const auto saved = ui.screen();
    REQUIRE(sameRow(saved, L"PCIe", L"75.0 %"));
    REQUIRE(sameRow(saved, L"Avg 25.0", L"Peak 30s 25.0"));
    REQUIRE(ui.frame.at(96, 4).style == static_cast<std::uint16_t>(Style::Warning));
    ui.cfg.showPcieOverlay = false;
    REQUIRE(!sameRow(ui.screen(), L"PCIe", L"75.0 %"));
    REQUIRE(ui.frame.at(96, 4).ch == L' ');
    ui.cfg.showPcieOverlay = true;
    ui.cfg.compactGraphs = true;
    ui.size = {80, 7};
    REQUIRE(sameRow(ui.screen(), L"Usage 25%", L"PCIe 75%"));
    ui.key(Command::ViewCustom);
    REQUIRE(ui.screen().find(L"75%") == text.npos);
  }
}

TEST_CASE("PCIe overlay uses each poll's link capacity through aggregation, pause and zoom") {
  Monitor ui;
  ui.size = {93, 9};
  ui.devices(1);
  auto& gpu = ui.state.latest.gpus[0];
  gpu.utilPct = 0;
  gpu.pcieLinkGen = 1;
  gpu.pcieLinkWidth = 4;
  gpu.pcieRxMBps = 1e9 / (1 << 20);
  gpu.pcieTxMBps = 0;
  gpu.pcieEstimated = true;
  ui.sampleMs(0);
  gpu.utilPct = 25;
  gpu.pcieLinkGen = 2;
  gpu.pcieEstimated = false;
  ui.sampleMs(500);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"50%"));
  REQUIRE(ui.dots(92) == 16);
  ui.cfg.timelineAgg = TimelineAgg::Avg;
  ui.screen();
  REQUIRE(ui.dots(92) == 12);
  ui.key(Command::Toggle);
  gpu.pcieLinkWidth = 8;
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"50%"));
  REQUIRE(ui.dots(92) == 8);
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"~100%"));
  REQUIRE(ui.dots(92) == 16);
  ui.key(Command::ZoomIn);
  ui.screen();
  REQUIRE(ui.dots(91) == 16);
  REQUIRE(ui.dots(92) == 8);
  REQUIRE(ui.frame.at(91, 6).style == static_cast<std::uint16_t>(Style::Warning));
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"25%"));
}

TEST_CASE("PCIe overlay preserves gaps, idle and combined-only samples without borrowing host totals") {
  Monitor ui;
  ui.size = {93, 9};
  ui.devices(1);
  auto& gpu = ui.state.latest.gpus[0];
  gpu.pcieRxMBps.reset();
  gpu.pcieLinkGen = 1;
  gpu.pcieLinkWidth = 4;
  gpu.utilPct = 25;
  ui.state.latest.pcieRx = Sample{1000, "MiB/s", "pdh"};
  ui.sample(0);
  gpu.pcieCombinedGBps = 1.5;
  ui.sample(1);
  ui.key(Command::ViewTimelines);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"~75%"));
  gpu.utilPct.reset();
  ui.sample(2);
  gpu.utilPct = 0;
  gpu.pcieCombinedGBps.reset();
  gpu.pcieRxMBps = 0.25;
  ui.sample(3);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"<1%"));
  gpu.utilPct = 75;
  gpu.pcieRxMBps = 20;
  ui.sample(4);
  gpu.utilPct = 25;
  gpu.pcieLinkWidth.reset();
  gpu.pcieRxMBps = 1000;
  ui.sample(5);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"N/A"));
  REQUIRE(ui.dots(87) == 4);
  REQUIRE(ui.dots(88) == 12);
  REQUIRE(ui.frame.at(89, 6).ch == L' ');
  REQUIRE(ui.frame.at(90, 6).ch == L'·');
  REQUIRE(ui.dots(91) == 12);
  REQUIRE(ui.dots(92) == 4);
}

TEST_CASE("Compact GPU timelines keep PCIe spikes on their own adapter and off SM activity") {
  Monitor ui;
  ui.size = {80, 24};
  ui.devices(4);
  for (auto& gpu : ui.state.latest.gpus) {
    gpu.utilPct = 50;
    gpu.smActivePct = 25;
    gpu.pcieLinkGen = 1;
    gpu.pcieLinkWidth = 4;
    gpu.pcieTxMBps = 0;
  }
  ui.state.latest.gpus[1].pcieTxMBps = 1200;
  ui.sample(0);
  ui.key(Command::ViewTimelines);
  const auto text = ui.screen();
  REQUIRE(text.find(L"PCIe 100%") != text.npos);
  REQUIRE(text.find(L"VRAM") != text.npos);
  for (int i = 0; i < 4; ++i) {
    const int top = 3 + i * 5;
    REQUIRE(ui.dots(79, top, 2) == (i == 1 ? 8 : 4));
    REQUIRE(ui.dots(79, top + 2, 2) == 2);
  }
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"PCIe 100%") == text.npos);
  ui.key(Command::CycleGpu);
  REQUIRE(sameRow(ui.screen(), L"PCIe", L"100%"));
}

TEST_CASE("Timelines extend the CPU bar to the hottest core on one percentage scale") {
  for (const auto style : {TimelineGraphStyle::Braille, TimelineGraphStyle::Smooth, TimelineGraphStyle::Block}) {
    Monitor ui;
    ui.size = {93, 10};  // Four rows of history, one second per column.
    ui.cfg.timelineGraphStyle = style;
    ui.cfg.colorTheme = ColorTheme::Colorful;
    ui.key(Command::ViewTimelines);
    auto& live = ui.state.latest;
    live.cpu = Sample{25, "%", ""};
    live.cpuMax = Sample{75, "%", ""};
    ui.sample(0);
    const auto text = ui.screen();
    REQUIRE(sameRow(text, L"Usage", L"25.0 %"));
    REQUIRE(sameRow(text, L"Hottest Core", L"75.0 %"));
    REQUIRE(sameRow(text, L"Avg 25.0", L"Peak 30s 25.0"));
    REQUIRE(text.find(L"├╴") == text.rfind(L"├╴"));
    REQUIRE(ui.frame.at(30, 3).ch == L'├');
    REQUIRE(ui.frame.at(2, 4).style == static_cast<std::uint16_t>(Style::Warning));
    REQUIRE(ui.frame.at(92, 3).ch == L' ');
    for (int y = 4; y <= 6; ++y) {
      REQUIRE(ui.frame.at(92, y).ch != L' ');
      REQUIRE(ui.frame.at(92, y).style == static_cast<std::uint16_t>(y == 6 ? Style::Cpu : Style::Warning));
    }
    ui.key(Command::CyclePreset);
    REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"75.0 %"));
    REQUIRE(ui.frame.at(92, 4).style == static_cast<std::uint16_t>(Style::Warning));
    ui.cfg.showCpuHot = false;
    REQUIRE(ui.screen().find(L"Hottest Core") == text.npos);
    REQUIRE(ui.frame.at(92, 5).ch == L' ');
    REQUIRE(ui.frame.at(92, 6).style == static_cast<std::uint16_t>(Style::Cpu));
    ui.cfg.showCpuHot = true;
    ui.cfg.showCpu = false;
    REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"75.0 %"));
    REQUIRE(ui.frame.at(92, 3).ch == L' ');
    REQUIRE(ui.frame.at(92, 4).ch != L' ');
  }
}

TEST_CASE("A compact CPU timeline retains both readings on its single line") {
  Monitor ui;
  ui.size = {80, 7};
  ui.cfg.compactGraphs = true;
  ui.state.latest.cpu = Sample{25, "%", ""};
  ui.state.latest.cpuMax = Sample{80, "%", ""};
  ui.sample(0);
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"Usage 25%", L"Hot 80%"));
}

TEST_CASE("CPU and hottest core share time buckets, zoom and the exact frozen poll") {
  Monitor ui;
  ui.size = {93, 10};
  ui.key(Command::ViewTimelines);
  auto& live = ui.state.latest;
  live.cpu = Sample{0, "%", ""};
  live.cpuMax = Sample{100, "%", ""};
  ui.sampleMs(0);
  live.cpu = live.cpuMax = Sample{50, "%", ""};
  ui.sampleMs(500);
  ui.cfg.timelineAgg = TimelineAgg::Max;
  ui.screen();
  const auto red = static_cast<std::uint16_t>(Style::Warning);
  REQUIRE(ui.dots(92) == 16);
  REQUIRE(ui.frame.at(92, 4).style == red);
  REQUIRE(ui.frame.at(92, 5).style != red);
  ui.cfg.timelineAgg = TimelineAgg::Avg;
  ui.screen();
  REQUIRE(ui.dots(92) == 12);
  REQUIRE(ui.frame.at(92, 5).style == red);
  REQUIRE(ui.frame.at(92, 6).style != red);
  ui.key(Command::Toggle);
  live.cpuMax = Sample{80, "%", ""};
  ui.sample(1);
  REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"50.0 %"));
  REQUIRE(ui.dots(92) == 8);
  REQUIRE(ui.frame.at(92, 5).style != red);
  ui.key(Command::Left);
  const auto earlier = ui.screen();
  REQUIRE(sameRow(earlier, L"Usage", L"0.0 %"));
  REQUIRE(sameRow(earlier, L"Hottest Core", L"100.0 %"));
  REQUIRE(ui.dots(92) == 16);
  REQUIRE(ui.frame.at(92, 6).style == red);
  ui.key(Command::ZoomIn);
  ui.screen();
  REQUIRE(ui.dots(91) == 16);
  REQUIRE(ui.dots(92) == 8);
  REQUIRE(ui.frame.at(91, 6).style == red);
  REQUIRE(ui.frame.at(92, 6).style != red);
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"80.0 %"));
}

TEST_CASE("Hottest core never fills a CPU gap or shortens the CPU bar") {
  Monitor ui;
  ui.size = {93, 10};
  ui.key(Command::ViewTimelines);
  auto& live = ui.state.latest;
  live.cpuMax = Sample{100, "%", ""};
  ui.sample(0);
  live.cpu = Sample{75, "%", ""};
  live.cpuMax = Sample{50, "%", ""};
  ui.sample(1);
  live.cpu = Sample{0, "%", ""};
  live.cpuMax = Sample{0, "%", ""};
  ui.sample(2);
  live.cpu = Sample{25, "%", ""};
  live.cpuMax.reset();
  ui.sample(3);
  REQUIRE(sameRow(ui.screen(), L"Hottest Core", L"N/A"));
  REQUIRE(ui.frame.at(89, 6).ch == L' ');
  REQUIRE(ui.dots(90) == 12);
  REQUIRE(ui.frame.at(91, 6).ch == L'·');
  REQUIRE(ui.dots(92) == 4);
  for (int x = 89; x <= 92; ++x)
    for (int y = 3; y <= 6; ++y)
      REQUIRE(ui.frame.at(x, y).style != static_cast<std::uint16_t>(Style::Warning));
}

TEST_CASE("Timelines put each device in one box and align the ruler, charts and inspection cursor") {
  Monitor ui;
  ui.size = {100, 24};
  ui.devices(1);
  ui.state.cpuDevice = "CPU model";
  ui.state.gpuDeviceNames[0] = "Board model";
  ui.state.latest.cpu = Sample{30, "%", ""};
  ui.state.latest.cpuMax = Sample{50, "%", ""};
  ui.sample(0);
  ui.openSaved();
  const auto text = ui.screen();
  REQUIRE(text.find(L"╭▾ CPU  CPU model") < text.find(L"╭▾ GPU 0  Board model"));
  REQUIRE(text.find(L"╭▾ GPU 0  Board model") != std::wstring::npos);
  REQUIRE(text.find(L"GPU 0") == text.rfind(L"GPU 0"));
  REQUIRE(ui.frame.at(36, 1).ch == L'-');
  REQUIRE(ui.frame.at(99, 1).ch == L'w');
  int readings = 0;
  for (int y = 2; y < ui.size.height - 2; ++y) {
    const bool marker = ui.frame.at(34, y).ch == L'├';
    REQUIRE(ui.frame.at(35, y).ch == (marker ? L'╴' : L' '));
    if (ui.frame.at(0, y).ch == L'│' && !marker) REQUIRE(ui.frame.at(34, y).ch == L'│');
    if (ui.frame.at(99, y).ch != L' ') ++readings;
  }
  REQUIRE(readings >= 7);
  ui.key(Command::Toggle);
  ui.screen();
  REQUIRE(ui.frame.at(99, 1).style == static_cast<std::uint16_t>(Style::FooterActive));
  REQUIRE(ui.frame.at(99, 3).style == static_cast<std::uint16_t>(Style::FooterActive));
  REQUIRE(ui.frame.at(34, 3).ch == L'├');
}

TEST_CASE("Timeline folds follow device identity across filters and presets without affecting pause") {
  Monitor ui;
  ui.devices(2);
  ui.cfg.showCpu = ui.cfg.showCpuHot = ui.cfg.showPcieRx = false;
  ui.sample(0);
  ui.sample(1);
  ui.openSaved();
  ui.key(Command::Down);
  ui.key(Command::Activate);
  auto text = ui.screen();
  REQUIRE(text.find(L"▾ GPU 0") != std::wstring::npos);
  REQUIRE(text.find(L"▸ GPU 1") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Power", L"160.0 W"));
  REQUIRE(text.find(L"130.0 W") == std::wstring::npos);
  REQUIRE(!ui.state.frozen);
  REQUIRE(!ui.state.selectedGpu());
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"GPU 1") == std::wstring::npos);
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"▸ GPU 1") != std::wstring::npos);
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen().find(L"▸ GPU 1") != std::wstring::npos);
  ui.key(Command::Right);
  REQUIRE(sameRow(ui.screen(), L"Power", L"130.0 W"));
  ui.key(Command::Left);
  REQUIRE(ui.screen().find(L"▸ GPU 1") != std::wstring::npos);
  ui.key(Command::Toggle);
  ui.key(Command::Left);
  REQUIRE(ui.state.cursorAgo == 1);
  ui.key(Command::Right);
  REQUIRE(ui.state.cursorAgo == 0);
  REQUIRE(ui.screen().find(L"▸ GPU 1") != std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.state.frozen);
  REQUIRE(ui.screen().find(L"▾ GPU 1") != std::wstring::npos);
}

TEST_CASE("Short terminals scroll inside a large timeline device and recover when resized") {
  Monitor ui;
  ui.devices(1);
  ui.cfg.showCpu = ui.cfg.showCpuHot = false;
  ui.cfg.showGpuClock = ui.cfg.showGpuMemClock = true;
  ui.size = {80, 12};
  ui.openSaved();
  REQUIRE(ui.screen().find(L"1–3/7") != std::wstring::npos);
  ui.key(Command::Down);
  REQUIRE(ui.screen().find(L"2–4/7") != std::wstring::npos);
  ui.key(Command::CpuBarsPageDown);
  REQUIRE(ui.screen().find(L"Mem clock") != std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  REQUIRE(ui.screen().find(L"2–4/7") != std::wstring::npos);
  ui.size = {120, 36};
  const auto full = ui.screen();
  REQUIRE(full.find(L"Usage") != std::wstring::npos);
  REQUIRE(full.find(L"Mem clock") != std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"Usage") == std::wstring::npos);
  ui.key(Command::Activate);
  REQUIRE(ui.screen() == full);
}

TEST_CASE("Timelines use elapsed time, preserve gaps and freeze the same poll on every chart") {
  Monitor ui;
  ui.size = {97, 16};  // 36 columns for the device and 61 for history.
  ui.openSaved();
  ui.cfg.showCpuHot = false;
  ui.cfg.showRam = true;
  auto poll = [&](int second, double percent) {
    ui.state.latest.cpu = Sample{percent, "%", ""};
    ui.state.latest.ramPct = Sample{percent + 1, "%", ""};
    ui.sample(second);
  };
  poll(0, 90);
  poll(38, 0);
  ui.state.latest.cpu.reset();
  ui.state.latest.ramPct = Sample{12, "%", ""};
  ui.sample(39);
  poll(40, 30);
  auto text = ui.screen();
  REQUIRE(text.find(L"-60s") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Usage", L"30.0 %"));
  REQUIRE(sameRow(text, L"Avg 40.0", L"Peak 30s 30.0"));
  // One second per column. The zero sits on the baseline, followed by a gap.
  REQUIRE(ui.frame.at(94, 6).ch == L'·');
  REQUIRE(ui.frame.at(95, 6).ch == L' ');
  ui.key(Command::Toggle);
  poll(41, 99);
  ui.key(Command::Left);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"N/A"));
  REQUIRE(sameRow(text, L"RAM", L"12.0 %"));
  REQUIRE(ui.frame.at(95, 3).ch == L'│');
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"0.0 %"));
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"90.0 %"));
  ui.key(Command::ZoomIn);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Usage", L"0.0 %"));
  REQUIRE(text.find(L"Avg 15.0") != std::wstring::npos);
  REQUIRE(text.find(L"-30s") != std::wstring::npos);
  ui.key(Command::Right);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"N/A"));
  ui.key(Command::ZoomOut);
  ui.key(Command::ZoomOut);
  REQUIRE(ui.screen().find(L"-300s") != std::wstring::npos);
  ui.key(Command::ResetZoom);
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"99.0 %"));
  REQUIRE(ui.cfg.refreshMs == 500);
  REQUIRE(ui.cfg.timelineSamples == 120);
}

TEST_CASE("Timelines scale steady GPU readings independently of the visible peak") {
  Monitor ui;
  ui.devices(1);
  ui.size = {218, 25};  // Four 182 × 4 charts with three divider rows.
  ui.cfg.showCpu = ui.cfg.showCpuHot = ui.cfg.showGpu = ui.cfg.showVram = ui.cfg.showPcieRx = false;
  ui.cfg.showGpuClock = ui.cfg.showGpuMemClock = true;
  ui.openSaved();
  auto& gpu = ui.state.latest.gpus.front();
  gpu.watts = 36;
  gpu.tempC = 59;
  gpu.gpuClockMHz = 2610;
  gpu.memClockMHz = 8751;
  for (int i = 0; i <= 120; ++i) ui.sampleMs(i * 500);
  REQUIRE(ui.screen().find(L"Scale 0–300 W") != std::wstring::npos);
  REQUIRE(ui.dots(217) == 2);
  REQUIRE(ui.dots(217, 8) == 9);
  REQUIRE(ui.dots(217, 13) == 14);
  REQUIRE(ui.dots(217, 18) == 10);
  for (int y : {7, 12, 17})
    for (int x = 36; x < 218; ++x) REQUIRE(ui.frame.at(x, y).ch == L'┄');

  gpu.watts = 72;
  ui.sampleMs(60500);
  ui.screen();
  REQUIRE(ui.dots(186) == 2);
  REQUIRE(ui.dots(217) == 4);
  gpu.watts = 36;
  for (int i = 122; i <= 242; ++i) ui.sampleMs(i * 500);
  ui.screen();
  REQUIRE(ui.dots(186) == 2);

  gpu.powerLimitWatts = 180;
  ui.cfg.fahrenheit = true;
  ui.sampleMs(121500);
  const auto text = ui.screen();
  REQUIRE(text.find(L"Scale 0–180 W") != std::wstring::npos);
  REQUIRE(ui.dots(217) == 3);
  REQUIRE(text.find(L"Scale 32–212 F") != std::wstring::npos);
  REQUIRE(ui.dots(217, 8) == 9);
}

TEST_CASE("A larger timeline scale survives zoom and history wrap") {
  Monitor ui;
  ui.size = {100, 10};
  ui.cfg.showCpu = ui.cfg.showCpuHot = false;
  ui.cfg.showDiskRead = true;
  ui.openSaved();
  ui.state.latest.diskRead = Sample{120, "MiB/s", ""};
  ui.sample(0);
  REQUIRE(ui.screen().find(L"Scale 0–200 MiB/s") != std::wstring::npos);
  ui.state.latest.diskRead = Sample{25, "MiB/s", ""};
  for (int i = 1; i <= 62; ++i) ui.sampleMs(i * 500);
  ui.key(Command::ZoomIn);
  ui.screen();
  REQUIRE(ui.dots(99) == 2);
  for (int i = 63; i <= 700; ++i) ui.sampleMs(i * 500);
  ui.key(Command::ZoomOut);
  ui.screen();
  REQUIRE(ui.dots(99) == 2);
}

TEST_CASE("Fixed time columns retain their width and aggregation while scrolling") {
  for (int width : {80, 168, 180, 182}) {
    Monitor ui;
    ui.size = {width + 36, 10};
    ui.cfg.showCpuHot = false;
    ui.openSaved();
    auto poll = [&](int i, double value) {
      ui.state.latest.cpu = Sample{value, "%", ""};
      ui.sampleMs(i * 500);
    };
    for (int i = 0; i < 120; ++i) poll(i, 0);
    // Both readings land in one column at 80 cells. At larger widths
    // they occupy adjacent, sometimes multi-cell, spans.
    poll(120, 72);
    poll(121, 9);
    std::vector<int> expected;
    for (int i = 122; i <= 238; ++i) {
      poll(i, 0);
      for (auto mode : {TimelineAgg::Max, TimelineAgg::Avg}) {
        ui.cfg.timelineAgg = mode;
        ui.screen();
        std::vector<int> heights;
        for (int x = 36; x < ui.size.width; ++x) {
          REQUIRE(ui.frame.at(x, 6).ch != L' ');
          if (const auto n = ui.dots(x)) heights.push_back(n);
        }
        if (width == 80) {
          REQUIRE(heights.size() == 1);
          REQUIRE(heights.front() == (mode == TimelineAgg::Max ? 12 : 6));
        } else {
          if (i == 122 && mode == TimelineAgg::Max) expected = heights;
          REQUIRE(heights.size() >= 2);
          REQUIRE(heights.front() == 12);
          REQUIRE(heights.back() == 1);
          REQUIRE(heights == expected);
        }
      }
    }
  }
}

TEST_CASE("The first visible interval can start just outside the timeline") {
  Monitor ui;
  ui.size = {218, 10};
  ui.cfg.showCpuHot = false;
  ui.openSaved();
  ui.state.latest.cpu = Sample{0, "%", ""};
  for (int i = 0; i <= 120; ++i) ui.sampleMs(i * 501);
  ui.screen();
  for (int x = 36; x < ui.size.width; ++x) REQUIRE(ui.frame.at(x, 6).ch == L'·');
}

TEST_CASE("Slow and missing timeline polls leave gaps even after changing refresh speed") {
  Monitor ui;
  ui.size = {277, 10};
  ui.cfg.showCpuHot = false;
  ui.openSaved();
  ui.key(Command::ZoomIn);
  ui.state.latest.cpu = Sample{0, "%", ""};
  ui.sample(0);
  ui.sampleMs(520);  // Small scheduling delay.
  ui.state.latest.cpu.reset();
  ui.sample(1);
  ui.state.latest.cpu = Sample{0, "%", ""};
  ui.sampleMs(1500);
  ui.sample(3);  // Two skipped polls.
  ui.cfg.refreshMs = 2000;
  ui.screen();
  for (int x = 216; x <= 240; ++x) {
    const bool missing = (x > 220 && x <= 224) || (x > 228 && x <= 236);
    REQUIRE(ui.frame.at(36 + x, 6).ch == (missing ? L' ' : L'·'));
  }
}

TEST_CASE("Workload presets use per-server and per-device histories without editing saved options") {
  Monitor ui;
  ui.devices(1);
  ui.cfg.showGpuTemp = false;
  ui.cfg.fahrenheit = true;
  auto& gpu = ui.state.latest.gpus[0];
  gpu.hotspotC = 50;
  gpu.throttled = true;
  gpu.memActivityPct = 5;
  auto& server = ui.state.latest.inference.emplace_back();
  server.engine = "vLLM";
  server.id = "one";
  server.generation = 50;
  server.prompt = 300;
  server.queued = 3;
  ui.sample(0);
  ui.openSaved();
  const auto saved = ui.screen();
  ui.key(Command::CyclePreset);
  auto text = ui.screen();
  REQUIRE(sameRow(text, L"Prompt", L"300.0 tok/s"));
  REQUIRE(sameRow(text, L"Queued", L"3"));
  REQUIRE(sameRow(text, L"MemCtrl", L"5.0 %"));
  ui.key(Command::CyclePreset);
  text = ui.screen();
  REQUIRE(text.find(L"Disk Read") != std::wstring::npos);
  REQUIRE(text.find(L"│ RAM ") != std::wstring::npos);
  REQUIRE(text.find(L"│ Prompt ") == std::wstring::npos);
  ui.key(Command::CyclePreset);
  text = ui.screen();
  REQUIRE(sameRow(text, L"Temp", L"104.0 F"));
  REQUIRE(text.find(L"Avg 104.0") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Hotspot", L"122.0 F"));
  REQUIRE(sameRow(text, L"Throttled", L"Yes"));
  ui.key(Command::CyclePreset);
  REQUIRE(ui.state.preset == TimelinePreset::Activity);
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen() == saved);
  REQUIRE(!ui.cfg.showGpuTemp);
}

TEST_CASE("Large systems can reach every chart and switch core density in a short terminal") {
  Monitor ui;
  ui.devices(10);
  ui.size = {48, 12};
  for (unsigned i = 0; i < 64; ++i) ui.state.latest.cpuCores.push_back({0, i, double(i)});
  ui.openSaved();
  REQUIRE(ui.screen().find(L"Device 1/12") != std::wstring::npos);
  for (int i = 0; i < 10; ++i) {
    ui.key(Command::CpuBarsPageDown);
    const auto page = ui.screen();
    REQUIRE(page.find(L"▾ GPU " + std::to_wstring(i)) != std::wstring::npos);
    ui.key(Command::CpuBarsPageDown);
    REQUIRE(ui.screen().find(L"Temp") != std::wstring::npos);
  }
  ui.key(Command::ViewCustom);
  for (int i = 0; i < 10; ++i) ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"▾ GPU 9") != std::wstring::npos);
  ui.key(Command::CpuBarsPageUp);
  REQUIRE(ui.screen().find(L"▾ CPU") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"RAM") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"PgUp/PgDn") != std::wstring::npos);
  ui.key(Command::CycleCpuMeters);
  REQUIRE(ui.screen().find(L"63 [") != std::wstring::npos);
  ui.key(Command::CycleCpuMeters);
  REQUIRE(ui.screen().find(L"63 [") == std::wstring::npos);
  REQUIRE(ui.screen().find(L"▾ CPU") != std::wstring::npos);
  for (const auto size : {Viewport{1, 1}, Viewport{9, 5}, Viewport{24, 8}}) {
    ui.size = size;
    for (const auto cmd : {Command::ViewTimelines, Command::ViewCustom, Command::ViewOverview}) {
      ui.key(cmd);
      ui.screen();
      REQUIRE(ui.frame.width == size.width);
      REQUIRE(ui.frame.height == size.height);
    }
  }
}

TEST_CASE("The inspection cursor disambiguates a zero and a spike sharing one column") {
  Monitor ui;
  ui.size = {97, 11};
  ui.cfg.showCpuHot = false;
  ui.openSaved();
  ui.key(Command::ZoomOut);
  ui.state.latest.cpu = Sample{100, "%", ""};
  ui.sample(0);
  ui.state.latest.cpu = Sample{0, "%", ""};
  ui.sample(1);
  ui.screen();
  REQUIRE(ui.frame.at(96, 3).ch != L' ');
  ui.cfg.timelineAgg = TimelineAgg::Avg;
  ui.screen();
  REQUIRE(ui.frame.at(96, 3).ch == L' ');
  ui.key(Command::Toggle);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"0.0 %"));
  REQUIRE(ui.screen().find(L"Avg 50.0") != std::wstring::npos);
  REQUIRE(ui.frame.at(96, 7).ch == L'·');
  ui.key(Command::Left);
  REQUIRE(sameRow(ui.screen(), L"Usage", L"100.0 %"));
  REQUIRE(ui.frame.at(96, 7).ch != L'·');
}

TEST_CASE("Empty presets explain missing sources and short server labels keep their identity") {
  Monitor ui;
  ui.openSaved();
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen().find(L"No server detected") != std::wstring::npos);
  ui.key(Command::CyclePreset);
  ui.key(Command::CyclePreset);
  REQUIRE(ui.screen().find(L"No GPUs detected") != std::wstring::npos);
  ui.key(Command::CyclePreset);
  ui.key(Command::CyclePreset);
  ui.size = {42, 16};
  for (int pid : {2001, 2002}) {
    auto& server = ui.state.latest.inference.emplace_back();
    server.pid = pid;
    server.engine = "llama.cpp";
    server.id = std::to_string(pid);
    server.generation = pid - 2000;
  }
  ui.sample(0);
  const auto text = ui.screen();
  REQUIRE(text.find(L"#2001") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Gen", L"1.0 tok/s"));
  REQUIRE(text.find(L"#2002") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Gen", L"2.0 tok/s"));
}

TEST_CASE("Overview separates live GPU, CPU and disk histories from DMON and the busiest GPU processes") {
  Monitor ui;
  ui.devices(2);
  ui.state.gpuDeviceNames = {"Card A", "Card B"};
  ui.state.latest.cpu = Sample{12, "%", ""};
  ui.state.latest.diskRead = Sample{35, "MiB/s", ""};
  ui.state.latest.diskWrite = Sample{23, "MiB/s", ""};
  ui.state.latest.gpus[0].pcieTxMBps = 20;
  ui.state.latest.gpus[1].pcieTxMBps = 90;
  ui.state.customGpuProcesses = {
      {45, "idle", "", 0, 0, 0, 2, {}, 0},
      {22, "smaller", "", 0, 0, 50, 1, {}, 0},
      {11, "bigger", "", 0, 0, 50, 5, {}, 1},
      {33, "busy", "", 0, 0, 98, 2, {}, 1},
      {10, "host", "", 100, 0, {}, {}, {}, {}},
      {14, "unknown", "", 0, 0, {}, 9, {}, 0}};
  ui.state.processes.paused = true;
  ui.state.processes.query = "ignored";
  ui.sample(0);
  const auto overview = activeCustomView(ui.state, ui.cfg);
  REQUIRE(overview);
  REQUIRE(overview->gpuProcesses);
  REQUIRE(overview->cpuProcessRows == 0);
  REQUIRE(overview->ramProcessRows == 0);
  for (const Viewport size : {Viewport{80, 24}, Viewport{142, 52}}) {
    ui.size = size;
    const auto text = ui.screen();
    const int stride = size.width + 1;
    for (const auto name : {L"GPU 0:", L"GPU 1:", L"CPU history:", L"Disk read:", L"Disk write:"}) {
      REQUIRE(text.find(name) != text.npos);
      REQUIRE(static_cast<int>(text.find(name) % stride) < size.width / 2);
    }
    REQUIRE(text.find(L"DMON") / stride == static_cast<std::size_t>(size.height - 1));
    REQUIRE(sameRow(text, L"GPU 0:", L"gpu util"));
    for (const auto name : {L"util", L"vram", L"rxpci", L"txpci", L"Top GPU processes"}) {
      REQUIRE(text.find(name) != text.npos);
      REQUIRE(static_cast<int>(text.find(name) % stride) > size.width / 2);
    }
    REQUIRE(text.find(L"ecc_cor") == text.npos);
    REQUIRE(text.find(L"pcie_mode") == text.npos);
    REQUIRE(text.find(L"Top GPU processes") / stride == static_cast<std::size_t>(size.height - 8));
    REQUIRE(text.find(L"busy") < text.find(L"bigger"));
    REQUIRE(text.find(L"bigger") < text.find(L"smaller"));
    REQUIRE(text.find(L"smaller") < text.find(L"idle"));
    REQUIRE(text.find(L"idle") != text.npos);
    REQUIRE(text.find(L"unknown") == text.npos);
    REQUIRE(text.find(L"host") == text.npos);
    REQUIRE(maxCustomScroll(ui.state, ui.cfg, ui.size) == 0);
  }

  ui.size = {80, 24};
  for (int n = 1; n < 20; ++n) ui.sampleMs(n * 500);
  const auto live = ui.screen();
  REQUIRE(live.find(L"Top GPU processes") / 81 == 16);
  REQUIRE(live.find(L"100.0    90.0") / 81 == 3);
  REQUIRE(live.find(L"Columns 1–4/7 →") / 81 == 22);
  for (int i = 0; i < 7; ++i) ui.key(Command::Right);
  REQUIRE(ui.screen().find(L"pclk") != live.npos);
  REQUIRE(ui.screen().find(L"← Columns") / 81 == 22);
  ui.key(Command::CycleGpu);
  ui.size = {142, 24};
  const auto focused = ui.screen();
  REQUIRE(focused.find(L"DMON") / 143 == 23);
  REQUIRE(focused.find(L"Columns") == focused.npos);
  REQUIRE(focused.find(L"Card A") != focused.npos);
  REQUIRE(focused.find(L"Card A") == focused.rfind(L"Card A"));
  REQUIRE(sameRow(focused, L"> GPU 0:", L"gpu util"));
  REQUIRE(focused.find(L"> GPU 0:") != live.npos);
  REQUIRE(focused.find(L"GPU 1:") == live.npos);
  REQUIRE(focused.find(L"rxpci") != live.npos);
  REQUIRE(focused.find(L"100.0    90.0") == live.npos);
  REQUIRE(focused.find(L"busy") == live.npos);
  REQUIRE(focused.find(L"unknown") != live.npos);
  REQUIRE(focused.find(L"smaller") != live.npos);
  ui.size = {54, 16};
  ui.key(Command::CustomPageDown);
  REQUIRE(ui.screen().find(L"Top GPU processes") != live.npos);
  REQUIRE(ui.cfg.viewOptions.empty());
}

TEST_CASE("Overview keeps PCIe traffic visible on devices with combined counters") {
  Monitor ui;
  ui.devices(2);
  ui.size = {142, 24};
  auto& gpu = ui.state.latest.gpus[0];
  gpu.pcieRxMBps.reset();
  gpu.pcieCombinedGBps = 1.25;
  ui.state.latest.gpus[1].pcieTxMBps = 0;
  ui.sample(1);
  const auto all = ui.screen();
  REQUIRE(sameRow(all, L"rxpci", L"txpci"));
  REQUIRE(sameRow(all, L"txpci", L"pcie"));
  REQUIRE(all.find(L"1.250") != all.npos);
  ui.key(Command::CycleGpu);
  const auto combined = ui.screen();
  REQUIRE(combined.find(L"rxpci") == combined.npos);
  REQUIRE(combined.find(L"1.250") != combined.npos);
  ui.key(Command::CycleGpu);
  REQUIRE(ui.screen().find(L"rxpci") != combined.npos);
  REQUIRE(ui.screen().find(L"1.250") == combined.npos);
}

TEST_CASE("Overview fits three processes in short terminals and leaves custom widget sizes alone") {
  Monitor ui;
  ui.devices(1);
  ui.size = {96, 20};
  for (int i = 1; i <= 6; ++i) {
    ui.state.customGpuProcesses.push_back({i, "gpu-" + std::to_string(i), "", 0, 0, {}, double(8 - i), {}, 0});
    ui.state.customCpuProcesses.push_back({i, "job-" + std::to_string(i), {}, 1, 1024});
  }
  const auto text = ui.screen();
  REQUIRE(text.find(L"gpu-3") != text.npos);
  REQUIRE(text.find(L"gpu-4") == text.npos);
  REQUIRE(text.find(L"job-1") == text.npos);
  REQUIRE(text.find(L"gpu-1") < text.find(L"gpu-2"));
  ui.state.customGpuProcesses.clear();
  REQUIRE(ui.screen().find(L"No GPU processes reported") != text.npos);

  ui.state.customGpuProcesses.push_back({7, "gpu-worker", "", 0, 0, 87, 2, {}, 0});
  std::string error;
  ui.state.overrideView = parseCustomView(R"({"version":1,"title":"Small","layout":{
    "type":"column","children":[{"type":"timeline","metric":"cpu.usage","label":"CPU","height":2},
    {"type":"processTable","label":"Processes","rows":2},
    {"type":"processTable","label":"GPU jobs","sortBy":"gpu","rows":1}]}})", error);
  REQUIRE(ui.state.overrideView);
  REQUIRE(ui.state.overrideView->gpuProcesses);
  REQUIRE(ui.state.overrideView->cpuProcessRows == 2);
  ui.key(Command::ViewCustom);
  const auto custom = ui.screen();
  REQUIRE(custom.find(L"Processes") / (ui.size.width + 1) == 4);
  REQUIRE(custom.find(L"job-2") != std::wstring::npos);
  REQUIRE(custom.find(L"job-3") == std::wstring::npos);
  REQUIRE(custom.find(L"GPU jobs") / (ui.size.width + 1) == 8);
  REQUIRE(custom.find(L"gpu-worker") != std::wstring::npos);
}

TEST_CASE("Wide Overview charts fill the plot without inventing data before the first sample") {
  Monitor ui;
  ui.devices(1);
  ui.size = {2 * 128 + 3, 32};  // Left pane is 128 columns, including the eight-cell axis.
  ui.cfg.timelineSamples = 12;
  auto& gpu = ui.state.latest.gpus.front();
  gpu.utilPct = 100;
  ui.sample(0);
  ui.screen();
  REQUIRE(ui.frame.at(8, 7).ch == L' ');
  REQUIRE(ui.frame.at(127, 7).ch != L' ');
  // Twelve half-second intervals over 120 columns, starting at t=0.
  ui.sampleMs(500);
  gpu.utilPct.reset();
  ui.sample(1);
  gpu.utilPct = 0;
  for (int i = 3; i <= 12; ++i) ui.sampleMs(i * 500);
  ui.screen();
  // The first two intervals are load and a gap.
  REQUIRE(ui.frame.at(8, 7).ch != L' ');
  REQUIRE(ui.frame.at(17, 7).ch != L' ');
  REQUIRE(ui.frame.at(18, 7).ch == L' ');
  REQUIRE(ui.frame.at(28, 7).ch == L'·');
}

TEST_CASE("Overview and Timelines agree on GPU bars as they scroll across wide and compressed plots") {
  for (const int width : {80, 174}) {
    Monitor ui;
    ui.devices(1);
    ui.openSaved();
    ui.cfg.showCpu = ui.cfg.showCpuHot = ui.cfg.showPcieRx = false;
    ui.cfg.showVram = ui.cfg.showGpuPower = ui.cfg.showGpuTemp = false;
    const auto poll = [&](int i, double value) {
      ui.state.latest.gpus.front().utilPct = value;
      ui.sampleMs(i * 500);
    };
    for (int i = 0; i < 120; ++i) poll(i, 0);
    poll(120, 72);
    poll(121, 9);
    for (int i = 122; i <= 236; ++i) {
      poll(i, 0);
      if (i > 130 && i % 10) continue;
      for (auto mode : {TimelineAgg::Max, TimelineAgg::Avg}) {
        ui.cfg.timelineAgg = mode;
        // Both views have a six-row plot. Overview also has an eight-cell axis.
        ui.size = {2 * (width + 8) + 3, 32};
        ui.key(Command::ViewOverview);
        ui.screen();
        const auto overview = ui.frame;
        ui.size = {width + 36, 12};
        ui.key(Command::ViewTimelines);
        ui.screen();
        for (int x = 0; x < width; ++x) {
          for (int y = 0; y < 6; ++y)
            REQUIRE(overview.at(x + 8, y + 2).ch == ui.frame.at(x + 36, y + 3).ch);
        }
      }
    }
  }
}

TEST_CASE("A completed GPU column keeps its reading through the left edge of Overview") {
  Monitor ui;
  ui.devices(1);
  ui.size = {2 * 182 + 3, 32};  // 174 plot columns after the axis.
  auto& gpu = ui.state.latest.gpus.front();
  gpu.utilPct = 100;
  ui.sample(0);
  gpu.utilPct = 0;
  for (int i = 1; i <= 119; ++i) ui.sampleMs(i * 501);
  ui.screen();
  const auto before = ui.frame;
  ui.sampleMs(60120);
  ui.screen();
  // The clock advanced two columns. Even the partially visible oldest
  // column must keep its reading until the next whole-column scroll.
  for (int y = 2; y <= 7; ++y)
    for (int x = 8; x < 180; ++x)
      REQUIRE(ui.frame.at(x, y).ch == before.at(x + 2, y).ch);
  REQUIRE(ui.frame.at(8, 2).ch != L' ');

  // The 100% reading is slightly older than 60 seconds. It belongs to
  // the leftmost column but must not affect the numeric average.
  ui.cfg.showCpu = ui.cfg.showCpuHot = false;
  ui.cfg.showPcieRx = ui.cfg.showVram = ui.cfg.showGpuPower = ui.cfg.showGpuTemp = false;
  ui.size = {210, 12};
  ui.openSaved();
  REQUIRE(sameRow(ui.screen(), L"Usage", L"0.0 %"));
  REQUIRE(sameRow(ui.screen(), L"Avg 0.0", L"Peak 30s 0.0"));

  ui.size = {2 * 182 + 3, 32};
  ui.key(Command::ViewOverview);
  ui.sampleMs(60621);
  ui.screen();
  REQUIRE(ui.frame.at(8, 7).ch == L'·');
}

TEST_CASE("Overview stays live at its configured duration when Timelines is frozen or zoomed") {
  Monitor ui;
  ui.devices(1);
  ui.size = {2 * 129 + 3, 32};  // 121 plot columns, one per half second.
  auto& gpu = ui.state.latest.gpus.front();
  gpu.utilPct = 100;
  ui.sample(0);
  ui.openSaved();
  ui.key(Command::Toggle);
  ui.key(Command::ZoomIn);
  gpu.utilPct = 0;
  ui.sample(1);  // A late poll leaves a half-second gap.
  for (int i = 3; i <= 120; ++i) ui.sampleMs(i * 500);
  for (auto view : {Command::ViewTimelines, Command::ViewCustom}) {
    ui.key(view);
    ui.key(Command::ViewOverview);
    ui.screen();
    REQUIRE(ui.frame.at(8, 2).ch != L' ');
    REQUIRE(ui.frame.at(9, 7).ch == L' ');
    REQUIRE(ui.frame.at(10, 7).ch == L'·');
    REQUIRE(ui.frame.at(128, 7).ch == L'·');
  }
  ui.key(Command::ViewTimelines);
  const auto text = ui.screen();
  REQUIRE(text.find(L"PAUSED") != std::wstring::npos);
  REQUIRE(text.find(L"-30s") != std::wstring::npos);
  REQUIRE(sameRow(text, L"Usage", L"100.0 %"));
}

TEST_CASE("Overview disk and inference scales survive a peak leaving the window") {
  Monitor ui;
  ui.size = {142, 52};
  auto& server = ui.state.latest.inference.emplace_back();
  server.id = "test";
  server.engine = "vLLM";
  server.source = "metrics";
  for (int i = 0; i <= 122; ++i) {
    const double value = i == 0 ? 120 : 25;
    server.generation = value;
    auto& host = ui.state.latest;
    host.diskRead = Sample{value, "MiB/s", ""};
    host.diskWrite = Sample{2., "MiB/s", ""};
    ui.sampleMs(i * 500);
    if (i != 1 && i != 122) continue;
    const auto text = ui.screen();
    std::size_t offset = 0;
    for (int chart = 0; chart < 3; ++chart) {
      offset = text.find(L"200.0 ┤", offset);
      REQUIRE(offset != std::wstring::npos);
      ++offset;
    }
  }
}
