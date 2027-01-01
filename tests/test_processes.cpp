#include "test_framework.h"
#include "../src/aiz/config/color_themes.h"
#include "../src/aiz/tui/tui_widgets.h"

#include <algorithm>
#include <cmath>

namespace {

using namespace aiz;

struct Processes {
  Config cfg;
  TuiState state;
  ProcessView& view = state.processes;
  Viewport size{80, 24};
  std::vector<ProcessEntry> rows = {
      {12, "python", "python -m server --port 8100", 4, 2ull << 30, 40, 6, {}, 0},
      {12, "python", "python -m server --port 8100", 4, 2ull << 30, 90, 4, {}, 1},
      {27, "Browser", "browser --system", 15, 3ull << 30, 0, 0.5, 0.125, 0},
      {99, "editor", "editor remaining.txt", 35, 1ull << 30, {}, {}, {}, {}},
  };

  Processes() {
    applyCommand(state, cfg, Command::NavProcesses);
    state.customGpuCount = 2;
    state.gpuDeviceNames = {"Fast GPU", "Other GPU"};
    state.latest.gpus.resize(2);
    state.latest.gpus[0].vramUsedGiB = 9;
    state.latest.gpus[0].vramTotalGiB = 16;
    InferenceTelemetry server;
    server.pid = 12;
    server.engine = "vLLM";
    server.model = "Example 7B";
    server.generation = 32.5;
    server.contextUsed = 502;
    server.contextSize = 8192;
    state.latest.inference = {server};
    refresh();
  }

  void refresh() { updateProcesses(state, rows); }
  void key(Command cmd) { applyCommand(state, cfg, cmd, size); }
  void key(char c) { key(processKey(c)); }
  const ProcessEntry& selected() const { return view.rows.at(view.visible.at(view.selected)); }
  std::wstring screen() const {
    Frame frame;
    renderFrame(frame, size, state, cfg, false);
    std::wstring text;
    for (int y = 0; y < frame.height; ++y) {
      for (int x = 0; x < frame.width; ++x) text += frame.at(x, y).ch;
      text += L'\n';
    }
    return text;
  }
};

TEST_CASE("Displayed Processes shortcuts sort immediately, reverse order and put missing readings last") {
  Processes ui;
  REQUIRE(ui.view.visible.size() == 3);
  REQUIRE(ui.selected().vramUsedGiB == 6);
  REQUIRE(ui.screen().find(L"VRAM ↓") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"GPU only ON") != std::wstring::npos);
  ui.key('G');
  REQUIRE(ui.view.visible.size() == 4);
  REQUIRE(ui.screen().find(L"GPU only OFF") != std::wstring::npos);
  REQUIRE(ui.selected().pid == 99);
  ui.key('1');
  REQUIRE(ui.selected().name == "Browser");
  ui.key('2');
  REQUIRE(ui.selected().pid == 99);
  ui.key('3');
  REQUIRE(ui.selected().gpuIndex == 1);
  ui.key('3');
  REQUIRE(ui.selected().gpuUtilPct == 0);
  REQUIRE(ui.screen().find(L"GPU ↑") != std::wstring::npos);
  ui.key('4');
  REQUIRE(ui.selected().pid == 27);
  ui.key('5');
  REQUIRE(ui.selected().vramUsedGiB == 6);
  ui.key('g');
  REQUIRE(ui.view.visible.size() == 3);
  REQUIRE(ui.view.sort == Command::SortVram);
  ui.key('o');
  REQUIRE(ui.view.visible.size() == 4);
}

TEST_CASE("Processes counts distinct PIDs and filters per device without summing client allocations") {
  Processes ui;
  REQUIRE(ui.screen().find(L"2 processes") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"9.0/16 GiB") != std::wstring::npos);
  REQUIRE(ui.screen().find(L"128 MiB") != std::wstring::npos);
  ui.key(Command::CycleProcessGpu);
  REQUIRE(ui.view.device == 0);
  REQUIRE(ui.view.visible.size() == 2);
  ui.key(Command::CycleProcessGpu);
  REQUIRE(ui.view.device == 1);
  REQUIRE(ui.view.visible.size() == 1);
  REQUIRE(ui.selected().vramUsedGiB == 4);
  ui.key(Command::CycleProcessGpu);
  REQUIRE(!ui.view.device);
  REQUIRE(ui.view.visible.size() == 3);
  ui.rows.clear();
  ui.refresh();
  REQUIRE(ui.screen().find(L"Press G") != std::wstring::npos);
  ui.key('g');
  REQUIRE(ui.screen().find(L"No process data") != std::wstring::npos);
}

TEST_CASE("Process search handles name, PID, command, model and engine and Esc clears the filter") {
  Processes ui;
  ui.key('/');
  REQUIRE(ui.view.searching);
  for (const auto* text : {"PyThOn", "12", "8100", "example 7b", "vllm"}) {
    ui.view.query = text;
    filterProcesses(ui.view);
    REQUIRE(ui.view.visible.size() == 2);
    REQUIRE(ui.selected().pid == 12);
  }
  ui.view.query = "editor";
  filterProcesses(ui.view);
  REQUIRE(ui.view.visible.empty());
  REQUIRE(ui.screen().find(L"No matches") != std::wstring::npos);
  ui.key(Command::Back);
  REQUIRE(ui.view.query.empty());
  REQUIRE(ui.state.screen == Screen::Processes);
  ui.key(Command::Back);
  REQUIRE(ui.state.screen == Screen::Overview);
}

TEST_CASE("Process selection follows PID and GPU across refresh, pinning and exit") {
  Processes ui;
  ui.key(Command::Down);
  REQUIRE(ui.selected().gpuIndex == 1);
  ui.rows[1].vramUsedGiB = 0.2;
  ui.refresh();
  REQUIRE(ui.selected().gpuIndex == 1);
  REQUIRE(ui.view.selected == 2);
  ui.key('P');
  REQUIRE(ui.view.pinned == ui.selected().lifetime());
  REQUIRE(ui.selected().gpuIndex == 1);
  REQUIRE(ui.view.selected == 1);
  ui.key('1');
  REQUIRE(ui.selected().pid == 12);
  ui.key('p');
  REQUIRE(!ui.view.pinned);
  REQUIRE(ui.view.rows[ui.view.visible.front()].pid == 27);
  ui.key('p');
  ui.key(Command::Activate);
  ui.rows.erase(ui.rows.begin(), ui.rows.begin() + 2);
  ui.refresh();
  REQUIRE(!ui.view.pinned);
  REQUIRE(!ui.view.details);
  REQUIRE(ui.view.history.size() == 2);
  REQUIRE(ui.selected().pid == 27);
}

TEST_CASE("Process details keep the selected adapter when sorting and close if it is filtered out") {
  Processes ui;
  ui.key(Command::Down);
  ui.key(Command::Activate);
  ui.key('3');
  REQUIRE(ui.view.details);
  REQUIRE(ui.selected().gpuIndex == 1);
  REQUIRE(ui.view.selected == 0);
  ui.key(Command::CycleProcessGpu);
  REQUIRE(!ui.view.details);
  REQUIRE(ui.selected().gpuIndex == 0);
  ui.key('g');
  REQUIRE(!ui.view.device);
  REQUIRE(ui.view.visible.size() == 4);
  ui.key(Command::CycleProcessGpu);
  REQUIRE(ui.screen().find(L"GPU only ON") != std::wstring::npos);
  ui.key('G');
  REQUIRE(!ui.view.device);
  REQUIRE(ui.view.visible.size() == 4);
}

TEST_CASE("Process details exclude unrelated servers and show last generation separately") {
  Processes ui;
  auto& server = ui.state.latest.inference.front();
  server.generation.reset();
  server.lastGeneration = 14.2;
  ui.refresh();
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"Last 14.2 tok/s") != std::wstring::npos);
  server.pid = 0;
  ui.refresh();
  REQUIRE(ui.screen().find(L"tok/s") == std::wstring::npos);
  REQUIRE(ui.screen().find(L"Example 7B") == std::wstring::npos);
  ui.key(Command::Back);
  ui.key('g');
  ui.key(Command::Activate);
  REQUIRE(ui.selected().pid == 99);
  REQUIRE(ui.screen().find(L"editor remaining.txt") != std::wstring::npos);
  REQUIRE(ui.view.history.at(ui.selected().key()).utilization.max() == 35);
}

TEST_CASE("Pause freezes process history, GPU totals and inference without disabling navigation") {
  Processes ui;
  ui.key(Command::Toggle);
  ui.state.latest.gpus[0].vramUsedGiB = 12;
  ui.state.latest.inference.clear();
  ui.rows[0].vramUsedGiB = 8;
  ui.refresh();
  ui.key(Command::Activate);
  const auto text = ui.screen();
  REQUIRE(text.find(L"PAUSED") != text.npos);
  REQUIRE(text.find(L"9.0/16 GiB") != text.npos);
  REQUIRE(text.find(L"vLLM") != text.npos);
  REQUIRE(text.find(L"32.5 tok/s") != text.npos);
  REQUIRE(text.find(L"502/8192") != text.npos);
  REQUIRE(text.find(L"python -m server") != text.npos);
  REQUIRE(ui.view.history.at(ui.selected().key()).memory.size() == 1);
  ui.key(Command::Down);
  REQUIRE(ui.screen().find(L"Other GPU") != text.npos);
  ui.key(Command::Toggle);
  for (int i = 0; i < 60; ++i) ui.refresh();
  REQUIRE(ui.screen().find(L"12.0/16 GiB") != text.npos);
  REQUIRE(ui.screen().find(L"vLLM") == text.npos);
  REQUIRE(ui.view.history.at(ui.rows[0].key()).memory.size() == 48);
  REQUIRE(ui.view.history.at(ui.rows[0].key()).memory.max() == 8);
  REQUIRE(ui.view.history.at(ui.rows[1].key()).memory.max() == 4);
  ui.rows[1].gpuUtilPct.reset();
  ui.refresh();
  REQUIRE(std::isnan(ui.view.history.at(ui.rows[1].key()).utilization.values().back()));
}

TEST_CASE("Process table scrolls beyond a screen, with responsive details and bounded command text") {
  Processes ui;
  ui.size = {54, 12};
  for (int i = 100; i < 180; ++i) {
    auto row = ui.rows[0];
    row.pid = i;
    row.name = "worker" + std::to_string(i);
    row.cmdline = "start\n" + std::string(300, 'x') + " --end";
    row.vramUsedGiB = 0.1;
    ui.rows.push_back(row);
  }
  ui.refresh();
  REQUIRE(ui.screen().find(L"worker179") == std::wstring::npos);
  for (int i = 0; i < 25; ++i) ui.key(Command::ProcessPageDown);
  REQUIRE(ui.screen().find(L"worker179") != std::wstring::npos);
  REQUIRE(ui.selected().pid == 179);
  ui.key(Command::Activate);
  REQUIRE(ui.screen().find(L"Scroll details") != std::wstring::npos);
  for (int i = 0; i < 30; ++i) ui.key(Command::Right);
  REQUIRE(ui.screen().find(L"--end") != std::wstring::npos);
  ui.key(Command::ProcessPageUp);
  REQUIRE(ui.selected().pid < 179);
  REQUIRE(ui.view.detailScroll == 0);
  ui.size = {135, 24};
  const auto wide = ui.screen();
  REQUIRE(wide.find(L"╭─ Details") / 136 == wide.find(L"VRAM ↓") / 136);
  REQUIRE(wide.find(L"start ") != wide.npos);
  REQUIRE(std::count(wide.begin(), wide.end(), L'\n') == 24);
  ui.key(Command::Back);
  REQUIRE(ui.state.screen == Screen::Processes);
  REQUIRE(!ui.view.details);
}

TEST_CASE("Processes renders tiny terminals, long search strings and all themes") {
  Processes ui;
  for (const auto& choice : kColorThemes) {
    ui.cfg.colorTheme = choice.theme;
    for (int w : {1, 7, 22, 38, 54, 60, 80, 112, 114, 180}) {
      for (int h : {1, 3, 5, 8, 9, 12, 16, 34}) {
        ui.size = {w, h};
        ui.view.details = true;
        REQUIRE(ui.screen().size() == static_cast<std::size_t>((w + 1) * h));
        ui.key('/');
        ui.view.query = std::string(240, 'x');
        ui.view.cursor = 240;
        filterProcesses(ui.view);
        REQUIRE(ui.screen().size() == static_cast<std::size_t>((w + 1) * h));
        ui.key(Command::Back);
      }
    }
  }
}

}  // namespace

TEST_CASE("PID reuse clears retained process data, details and pinning across adapters") {
  Processes ui;
  ui.key('p');
  ui.key(Command::Activate);
  REQUIRE(ui.view.pinned);
  REQUIRE(ui.view.details);
  const auto old = ui.selected().key();
  for (auto& row : ui.rows) {
    if (row.pid != 12) continue;
    row.startTicks = 101;
    row.gpuUtilPct = 0;
  }
  ui.refresh();
  REQUIRE(!ui.view.pinned);
  REQUIRE(!ui.view.details);
  REQUIRE(!ui.view.history.contains(old));
  for (const auto& row : ui.rows) {
    if (row.pid != 12) continue;
    REQUIRE(ui.view.history.at(row.key()).utilization.size() == 1);
    REQUIRE(ui.view.history.at(row.key()).utilization.max() == 0);
  }
}
