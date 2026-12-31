// SPDX-License-Identifier: MIT
#include "model.h"
#include "connections.h"
#include "agent.h"
#include "bench/benchmark_metric.h"
#include "metrics/inference.h"
#include "metrics/intel_gpu.h"
#include "tui/dashboard_workers.h"
#include "tui/ncurses_bench.h"
#include "tui/ncurses_bench_rows.h"
#include "tui/ncurses_bootprobe.h"
#include <aiz/platform/config_paths.h>

#include <algorithm>
#include <charconv>
#include <future>
#include <iostream>

namespace aiz::desktop {
namespace {
using C = Command;
const std::map<std::string_view, C> navigation = {
    {"1", C::ViewOverview}, {"2", C::ViewTimelines}, {"3", C::ViewDmon}, {"4", C::ViewCustom},
    {"5", C::CycleCustomViews}, {"6", C::ViewLlm}, {"7", C::ViewMemoryMap}, {"F1", C::NavHelp},
    {"F2", C::NavHardware}, {"F3", C::NavBenchmarks}, {"F4", C::NavConfig}, {"F5", C::NavProcesses}};
const std::map<std::string_view, C> controls = {
    {"back", C::Back}, {"configure", C::ConfigureView}, {"save", C::Save}, {"defaults", C::Defaults},
    {"up", C::Up}, {"down", C::Down}, {"left", C::Left}, {"right", C::Right}, {"enter", C::Activate},
    {"space", C::Toggle}, {"next", C::NextSection}, {"gpu", C::CycleGpu}, {"meters", C::CycleCpuMeters},
    {"in", C::ZoomIn}, {"out", C::ZoomOut}, {"reset", C::ResetZoom}, {"preset", C::CyclePreset},
    {"name", C::SortProcessName}, {"cpu", C::SortCpu}, {"ram", C::SortRam}, {"gpu-sort", C::SortGpu},
    {"vram", C::SortVram}, {"filter", C::ToggleGpuOnly}, {"pin", C::PinProcess},
    {"details", C::BenchDetails}, {"menu", C::ChooseCustomView}};

int integer(std::string_view s) {
  if (s.empty()) return -1;
  int n = -1;
  const auto end = s.data() + s.size();
  const auto result = std::from_chars(s.data(), end, n);
  return result.ec == std::errc{} && result.ptr == end ? n : -1;
}

std::pair<std::string_view, std::string_view> split(std::string_view s) {
  auto pos = s.find(' ');
  return {s.substr(0, pos), pos == s.npos ? std::string_view{} : s.substr(pos + 1)};
}

void moveHardwareSelection(HardwareView& view, int width, std::string_view key) {
  const auto columns = hardwareColumns(view, width);
  for (int col = 0; col < static_cast<int>(columns.size()); ++col) {
    const auto& column = columns[col];
    auto it = std::find(column.begin(), column.end(), view.selected);
    if (it == column.end()) continue;
    if (key == "up" || key == "down") {
      const auto row = static_cast<int>(it - column.begin()) + (key == "up" ? -1 : 1);
      if (row >= 0 && row < static_cast<int>(column.size())) view.selected = column[row];
    } else if (columns.size() == 1) {
      view.sections[view.selected].collapsed = key == "left";
    } else {
      const int next = col + (key == "left" ? -1 : 1);
      if (next < 0 || next >= static_cast<int>(columns.size())) return;
      const auto row = static_cast<std::size_t>(it - column.begin());
      view.selected = columns[next][std::min(row, columns[next].size() - 1)];
    }
    return;
  }
}

class Engine {
  const bool debug;
  const std::filesystem::path directory = platform::configDirectory() / "views";
  Config cfg = Config::load();
  Connections connections;
  TuiState state;
  int width = 1100;
  std::atomic<bool> dirty{true}, cancel{false};
  std::string response, message, clipboard, cpuName;
  DashboardWorkers workers;
  ncurses::BootHardwareProbe probe;
  std::future<ViewImportResult> importing;
  std::jthread catalog, benchmark;

  void refreshHardware() {
    if (state.hardware.refreshing) return;
    state.hardware.refreshing = true;
    probe.start([this] { dirty = true; });
  }

  void prepareBenchmarks() {
    auto& view = state.benchmarks;
    if (state.hardware.refreshing || view.detecting || catalog.joinable()) return;
    view.detecting = true;
    catalog = std::jthread([this, cpu = cpuName](std::stop_token stop) {
      BenchmarkView pending;
      try {
        // Benchmarks must use the real inventory even in demo mode.
        const auto devices = debug ? detectBenchmarkGpus() : workers.inventory;
        for (const auto category : bench::categories) {
          if (stop.stop_requested()) return;
          ncurses::buildBenchRows(pending, devices, cpu, category);
        }
      } catch (...) {
        pending.devices.clear();
      }
      std::lock_guard lock(workers.mutex);
      state.benchmarks.devices = std::move(pending.devices);
      state.benchmarks.detecting = false;
      handleBenchCommand(state.benchmarks, C::None);
      dirty = true;
    });
  }

  void finishWork() {
    HardwareInfo info;
    if (probe.tryConsume(info, state.hardwareLines)) {
      state.hardware.refreshing = false;
      updateHardwareView(state, info);
      cpuName = info.cpuName;
      if (state.screen == Screen::Benchmarks) prepareBenchmarks();
    }
    if (importing.valid() && importing.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      state.customImportPending = false;
      auto result = importing.get();
      if (result.entry) {
        state.customViews = loadCustomViews(directory);
        state.customViewSel = static_cast<int>(customViewIndex(state, result.entry->id).value_or(0));
        message = "Imported " + result.entry->title;
      } else message = result.error;
    }
  }

  void runBenchmark(std::string_view key, std::string_view arg) {
    auto& b = state.benchmarks;
    if (b.detecting || state.hardware.refreshing) return;
    if (key == "report") {
      ncurses::benchGenerateHtmlReport(state);
      return;
    }
    if (key == "category") {
      const auto category = bench::parseCategory(arg);
      if (!category) return;
      {
        std::lock_guard lock(b.mutex);
        if (b.active) return;
        b.categorySelections[b.category] = b.selected;
        b.category = *category;
        b.selected = b.categorySelections[*category];
        b.categoryFocus = true;
      }
      handleBenchCommand(b, C::None);
      return;
    }
    if (key == "stop" || key == "run" || key == "collapse") {
      std::lock_guard lock(b.mutex);
      if (b.active) {
        if (key == "stop") b.stopping = true;
        return;
      }
      if (key == "stop") return;
      auto [device, test] = split(arg);
      int d = integer(device), i = integer(test);
      if (d < 0 || d >= static_cast<int>(b.devices.size()) || b.devices[d].category != b.category) return;
      if (key == "collapse") {
        b.devices[d].collapsed = !b.devices[d].collapsed;
        b.selected = {d, -1};
        b.categoryFocus = false;
        return;
      }
      if (i < 0 || i >= static_cast<int>(b.devices[d].tests.size())) return;
      b.selected = {d, i};
      b.categoryFocus = false;
    }
    if (key == "suite" || key == "run" || (key == "enter" && !b.categoryFocus))
      ncurses::benchRun(benchmark, b, key == "suite", [this] { dirty = true; });
    else if (auto it = controls.find(key); it != controls.end()) handleBenchCommand(b, it->second);
  }

  void command(std::string_view input) {
    auto [key, arg] = split(input);
    const int n = integer(arg);
    auto& s = state;
    if (key == "width") {
      width = std::clamp(n, 320, 7680);
      return;
    }
    message.clear();
    if (key == "server" && isInferenceDashboard(s.screen)) {
      auto [action, data] = split(arg);
      return connections.command(action, data, s, cfg);
    }
    if (auto it = navigation.find(key); it != navigation.end()) {
      if (s.editingSettings()) applyCommand(s, cfg, C::Back);
      if (key == "4" || key == "F4") s.customViews = loadCustomViews(directory);
      // Sidebar navigation is global, including from a modal terminal page.
      if (!isCustomDashboard(s.screen) && s.screen != Screen::CustomPicker &&
          !isInferenceDashboard(s.screen) && s.screen != Screen::Timelines) s.screen = Screen::Overview;
      applyCommand(s, cfg, it->second);
      if ((s.screen == Screen::Hardware || s.screen == Screen::Benchmarks) && s.hardwareLines.empty())
        refreshHardware();
      if (s.screen == Screen::Benchmarks) prepareBenchmarks();
      return;
    }
    if (key == "copy") {
      clipboard = agentPrompt();
      return;
    }
    if (key == "back") {
      applyCommand(s, cfg, C::Back);
      return;
    }
    if (s.screen == Screen::Benchmarks) return runBenchmark(key, arg);
    if (s.editingSettings()) {
      if (key == "edit") {
        auto [id, text] = split(arg);
        const int field = integer(id);
        if (field < 3 || field > 6 || text.size() > 2048 || text.find_first_of("\r\n") != text.npos ||
            (field == 3 && !text.empty() && !inference::validEndpoint(std::string(text)))) {
          message = "Use a single line up to 2048 bytes and an HTTP(S) base URL without credentials, query or fragment.";
          return;
        }
        inferenceSetting(s.draft.inference, field) = text;
        return;
      }
      if (key == "change" || key == "decrease") {
        if (n < 0 || n >= static_cast<int>(dashboard::settingsRows(s).size())) return;
        s.configSel = n;
        key = key == "change" ? "right" : "left";
      }
    }
    if (key == "refresh") {
      if (s.screen == Screen::Hardware) refreshHardware();
      if (s.screen == Screen::CustomPicker) s.customViews = loadCustomViews(directory);
    } else if (key == "choose" && s.screen == Screen::CustomPicker) {
      if (n >= 0 && n < static_cast<int>(s.customViews.size())) {
        s.customViewSel = n;
        applyCommand(s, cfg, C::Activate);
      }
    } else if (key == "import" && s.screen == Screen::CustomPicker && !importing.valid()) {
      s.customImportPending = true;
      importing = std::async(std::launch::async, [this, source = std::string(arg)] {
        return importCustomView(source, directory, cancel);
      });
    } else if (key == "device" && n >= 0 && n <= static_cast<int>(s.latest.gpus.size())) {
      for (std::size_t i = 0; i <= s.latest.gpus.size() && s.processes.device.value_or(-1) + 1 != n; ++i)
        applyCommand(s, cfg, C::CycleGpu);
    } else if (key == "mode" && n >= 0 && n < 5) {
      s.preset = static_cast<TimelinePreset>(n);
      s.metricOffset = 0;
      s.timelineDevice.clear();
    } else if (key == "fold") {
      s.timelineDevice = arg;
      if (!s.foldedTimelines.erase(std::string(arg))) s.foldedTimelines.insert(std::string(arg));
    } else if (key == "inspect" && s.screen == Screen::Timelines) {
      if (!s.frozen) applyCommand(s, cfg, C::Toggle);
      const history::Window window(s, cfg, 1001);
      auto it = std::min_element(window.ticks.begin(), window.ticks.end(), [n](auto& a, auto& b) {
        return std::abs(a.last - n) < std::abs(b.last - n);
      });
      s.cursorAgo = static_cast<std::size_t>(it - window.ticks.begin());
    } else if (key == "query" && s.screen == Screen::Processes) {
      s.processes.query = arg;
      filterProcesses(s.processes);
    } else if (key == "process" && s.screen == Screen::Processes) {
      auto& p = s.processes;
      for (int i = 0; i < static_cast<int>(p.visible.size()); ++i) {
        const auto& row = p.rows[p.visible[i]];
        if (processId(row) == arg) {
          p.details = p.selected != i || !p.details;
          p.selected = i;
          p.followSelection = true;
          break;
        }
      }
    } else if (key == "section" && s.screen == Screen::Hardware && n >= 0 &&
               n < static_cast<int>(s.hardware.sections.size())) {
      s.hardware.selected = n;
      auto& section = s.hardware.sections[n];
      section.collapsed = !section.collapsed;
    } else if (s.screen == Screen::Hardware && (key == "up" || key == "down" || key == "left" || key == "right")) {
      moveHardwareSelection(s.hardware, width, key);
    } else if (key == "faster" || key == "slower") {
      const auto step = std::max(10u, cfg.refreshMs / 10);
      cfg.refreshMs = std::clamp(key == "faster" ? cfg.refreshMs - step : cfg.refreshMs + step,
                                 Config::minRefreshMs, Config::maxRefreshMs);
      workers.refreshChanged();
    } else if (key == "live") {
      s.dmon.rowsBack = 0;
    } else if (s.screen == Screen::Dmon && (key == "up" || key == "down" || key == "pgup" || key == "pgdn")) {
      const int total = static_cast<int>(s.dmon.samples.size() * (s.selectedGpu() ? 1 : s.customGpuCount));
      const int delta = key == "up" ? 1 : key == "down" ? -1 : key == "pgup" ? dmonRows : -dmonRows;
      s.dmon.rowsBack = std::clamp(s.dmon.rowsBack + delta, 0, std::max(0, total - dmonRows));
    } else {
      auto it = controls.find(key);
      auto cmd = it == controls.end() ? C::None : it->second;
      if (s.screen == Screen::Hardware && key == "details") cmd = C::HardwareDetails;
      if (s.screen == Screen::Processes && key == "pgup") cmd = C::ProcessPageUp;
      if (s.screen == Screen::Processes && key == "pgdn") cmd = C::ProcessPageDown;
      applyCommand(s, cfg, cmd, {140, 26});
      if (key == "save") workers.refreshChanged();
    }
  }

public:
  explicit Engine(bool demo) : debug(demo), connections(demo), workers(state, cfg, demo, [this] { dirty = true; }) {
    state.customViews = loadCustomViews(directory);
    workers.start();
  }

  ~Engine() {
    cancel = true;
    benchmark.request_stop();
    catalog.request_stop();
  }

  const char* update(std::string_view input) {
    if (!dirty.exchange(false) && input.empty() && !connections.ready()) return nullptr;
    Json model;
    {
      std::lock_guard lock(workers.mutex);
      expireGpu(state, SampleClock::now());
      finishWork();
      if (!input.empty()) command(input);
      connections.finish(state, cfg);
      model = page(state, cfg, width);
      if (isInferenceDashboard(state.screen)) model["connection"] = connections.model(cfg);
      if (((input == "up" || input == "down" || input == "next") && state.screen != Screen::Dmon) ||
          (state.screen == Screen::Hardware && (input == "left" || input == "right")))
        model["reveal"] = true;
      state.inferenceEditing = false;
      if (!message.empty()) model["message"] = message;
      if (!clipboard.empty()) model["clipboard"] = std::exchange(clipboard, {});
    }
    response = model.dump(-1, ' ', false, Json::error_handler_t::replace);
    return response.c_str();
  }
};
}  // namespace

// One Rust worker owns this handle. Returned UTF-8 lives until the next
// update or destruction. No exceptions or allocations cross the ABI.
extern "C" Engine* aiz_gui_create(unsigned version, bool debug) noexcept {
  try {
    if (version != 1) return nullptr;
    return new Engine(debug);
  } catch (...) { return nullptr; }
}

extern "C" const char* aiz_gui_update(Engine* engine, const char* input) noexcept {
  try { return engine->update(input); }
  catch (const std::exception& error) { std::cerr << "AI-Z: " << error.what() << '\n'; }
  catch (...) {}
  return R"({"message":"Could not read this dashboard."})";
}

extern "C" void aiz_gui_destroy(Engine* engine) noexcept { delete engine; }
}  // namespace aiz::desktop

extern "C" int aiz_gui_main(bool debug, bool smoke);
int main(int argc, char** argv) {
  bool debug = false, smoke = false;
  for (int i = 1; i < argc; ++i) {
    std::string_view flag(argv[i]);
    if (flag == "--debug") debug = true;
    else if (flag == "--ui-smoke") smoke = debug = true;
    else {
      std::cout << "AI-Z experimental Linux desktop app\n\n"
                << "Usage: ai-z-gui [--debug] [--ui-smoke]\n"
                << "  --debug     Simulate telemetry. Benchmarks still use real hardware.\n"
                << "  --ui-smoke  Exercise desktop navigation with simulated data and exit.\n";
      return flag == "--help" ? 0 : 2;
    }
  }
  const auto cfg = aiz::Config::load();
  aiz::configureIntelEuProfiling(cfg.intelEuProfiling);
  aiz::i18n::setLanguageTag(cfg.language.empty() ? aiz::i18n::systemLanguageTag() : cfg.language);
  return aiz_gui_main(debug, smoke);
}
