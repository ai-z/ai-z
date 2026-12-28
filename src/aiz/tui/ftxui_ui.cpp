#include <aiz/tui/ftxui_ui.h>

#include <aiz/tui/tui_core.h>

#include <aiz/bench/bench.h>
#include <aiz/hw/hardware_info.h>
#include <aiz/i18n.h>
#include <aiz/platform/config_paths.h>
#include <aiz/version.h>

#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/canvas.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/color.hpp>
#include <ftxui/screen/screen.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <clocale>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Reuse the existing helpers from the ncurses implementation.
#include "ncurses_probe.h"
#include "demo_sampler.h"
#include "../metrics/polling.h"
#include "ncurses_bench.h"
#include "ncurses_sampler.h"
#include "../metrics/gpu_inventory.h"
#include "ncurses_bootprobe.h"
#include "ncurses_bench_rows.h"
#include "tui_widgets.h"
#include "../agent.h"
#include "../platform/clipboard.h"
#include "../metrics/inference.h"

namespace aiz {

namespace {

static std::string trimAscii(std::string s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
  return s;
}

static std::string afterColonSpace(const std::string& s) {
  const std::size_t pos = s.find(": ");
  if (pos == std::string::npos) return s;
  return s.substr(pos + 2);
}

static int parseFirstInt(const std::string& s) {
  int cur = 0;
  bool inNum = false;
  for (char ch : s) {
    if (std::isdigit(static_cast<unsigned char>(ch))) {
      inNum = true;
      cur = cur * 10 + (ch - '0');
    } else if (inNum) {
      break;
    }
  }
  return inNum ? cur : 0;
}

static std::string formatTimelineRamDevice(const HardwareInfo& hw) {
  const std::string& s = hw.ramSummary;
  if (s.empty() || s == "--" || s == "unknown") return {};

  std::string type;
  {
    const char* kTypes[] = {"DDR5", "DDR4", "DDR3", "DDR2", "LPDDR5", "LPDDR4", "LPDDR3"};
    for (const char* t : kTypes) {
      if (s.find(t) != std::string::npos) {
        type = t;
        break;
      }
    }
  }

  int speed = 0;
  {
    const std::size_t sp = s.find("speed:");
    if (sp != std::string::npos) {
      speed = parseFirstInt(s.substr(sp));
    }
  }

  if (!type.empty() && speed > 0) return type + " " + std::to_string(speed) + " MT/s";
  if (speed > 0) return std::to_string(speed) + " MT/s";
  if (!type.empty()) return type;
  return {};
}

static std::string formatTimelineDiskDevice(const HardwareInfo& hw) {
  if (hw.perDiskLines.empty()) return {};
  std::string first = afterColonSpace(hw.perDiskLines.front());
  first = trimAscii(first);
  if (hw.perDiskLines.size() > 1) {
    first += " +" + std::to_string(hw.perDiskLines.size() - 1);
  }
  return first;
}

static std::string formatTimelineNetDevice(const HardwareInfo& hw) {
  if (hw.perNicLines.empty()) return {};
  std::string first = afterColonSpace(hw.perNicLines.front());
  first = trimAscii(first);
  const std::size_t open = first.find(" (");
  const std::size_t close = first.rfind(")");
  if (open != std::string::npos && close != std::string::npos && close > open) {
    std::string inParens = first.substr(open + 2, close - (open + 2));
    first.erase(open);
    first = trimAscii(first);
    inParens = trimAscii(inParens);
    if (!inParens.empty()) first += " " + inParens;
  }
  if (hw.perNicLines.size() > 1) {
    first += " +" + std::to_string(hw.perNicLines.size() - 1);
  }
  return first;
}

static void applyTimelineDevicesFromHw(TuiState& state, const HardwareInfo& hw) {
  const std::string ramDev = formatTimelineRamDevice(hw);
  const std::string diskDev = formatTimelineDiskDevice(hw);
  const std::string netDev = formatTimelineNetDevice(hw);

  if (!ramDev.empty() && state.ramDevice.empty()) state.ramDevice = ramDev;
  if (!diskDev.empty() && state.diskDevice.empty()) state.diskDevice = diskDev;
  if (!netDev.empty() && state.netDevice.empty()) state.netDevice = netDev;
}

static bool envFlagSet(const char* name) {
  if (!name) return false;
  if (const char* v = std::getenv(name)) {
    if (*v == '\0') return false;
    if (v[0] == '0' && v[1] == '\0') return false;
    return true;
  }
  return false;
}

// Convert Frame/Cell-based rendering to FTXUI Element
struct FtxuiStyle {
  std::optional<ftxui::Color> fg;
  std::optional<ftxui::Color> bg;
  bool bold = false;
};

static FtxuiStyle styleToFtxuiStyle(Style style, ColorTheme theme) {
  using namespace ftxui;

  if (style == Style::PromptButton) return {.fg = 0x14182e_rgb, .bg = 0xffd166_rgb, .bold = true};

  if (theme == ColorTheme::Colorful) {
    switch (style) {
      case Style::Header: return {.fg = 0xc4a7ff_rgb, .bold = true};
      case Style::FooterKey:
      case Style::Hot: return {.fg = 0xffd166_rgb, .bold = true};
      case Style::FooterBlock: return {.fg = 0x14182e_rgb, .bg = 0xb9a3ff_rgb};
      case Style::FooterHot: return {.fg = 0x592042_rgb, .bg = 0xb9a3ff_rgb, .bold = true};
      case Style::FooterActive: return {.fg = 0x102038_rgb, .bg = 0x58ebcf_rgb, .bold = true};
      case Style::Link:
      case Style::Section: return {.fg = 0x51ddf6_rgb};
      case Style::Gpu:
      case Style::Value: return {.fg = 0x62e6a6_rgb};
      case Style::Cpu: return {.fg = 0x69afff_rgb};
      case Style::Memory: return {.fg = 0xc1a0ff_rgb};
      case Style::Thermal: return {.fg = 0xffa65c_rgb};
      case Style::Incoming: return {.fg = 0x43dcca_rgb};
      case Style::Outgoing: return {.fg = 0xff8cc8_rgb};
      case Style::Inference: return {.fg = 0xffd166_rgb};
      case Style::Track: return {.fg = 0x536786_rgb};
      case Style::Muted: return {.fg = 0x9baac5_rgb};
      case Style::Warning: return {.fg = 0xff707c_rgb, .bold = true};
      default: return {};
    }
  }

  // Light-blue footer label background (requested).
  const Color footerBg = Color(173, 216, 230);  // "light blue"
  const Color footerBgActive = Color(100, 170, 255);

  switch (style) {
    case Style::Header:
      return {.fg = Color::Cyan};
    case Style::FooterKey:
      return {.fg = Color::Yellow, .bold = true};
    case Style::FooterBlock:
      return {.fg = Color::Black, .bg = footerBg};
    case Style::FooterHot:
      return {.fg = Color::Red, .bg = footerBg, .bold = true};
    case Style::FooterActive:
      return {.fg = Color::White, .bg = footerBgActive, .bold = true};
    case Style::Hot:
      return {.fg = Color::Yellow, .bold = true};
    case Style::Link:
    case Style::Section:
      return {.fg = Color::Cyan};
    case Style::Value:
      return {.fg = Color::Green};
    case Style::Muted:
      return {.fg = Color(137, 150, 164)};
    case Style::Warning:
      return {.fg = Color::Red, .bold = true};
    case Style::Default:
    default:
      return {};
  }
}

// Convert Frame to FTXUI Elements
static ftxui::Element frameToElement(const Frame& frame, ColorTheme theme, ftxui::Box& promptButton) {
  using namespace ftxui;
  promptButton = Box{.x_max = -1};
  
  std::vector<Element> lines;
  lines.reserve(static_cast<std::size_t>(frame.height));
  
  for (int y = 0; y < frame.height; ++y) {
    std::vector<Element> lineElements;
    
    int x = 0;
    while (x < frame.width) {
      const Cell& cell = frame.at(x, y);
      
      // Skip wide-char continuation markers
      if (cell.ch == kWideContinuation) {
        ++x;
        continue;
      }
      
      // Collect consecutive cells with the same style
      Style currentStyle = static_cast<Style>(cell.style);
      std::wstring run;
      run.push_back(cell.ch);
      ++x;
      
      while (x < frame.width) {
        const Cell& next = frame.at(x, y);
        if (next.ch == kWideContinuation) {
          ++x;
          continue;
        }
        if (static_cast<Style>(next.style) != currentStyle || next.underline != cell.underline) {
          break;
        }
        run.push_back(next.ch);
        ++x;
      }
      
      // Convert wstring to string (UTF-8)
      std::string utf8;
      for (wchar_t wc : run) {
        if (wc < 0x80) {
          utf8.push_back(static_cast<char>(wc));
        } else if (wc < 0x800) {
          utf8.push_back(static_cast<char>(0xC0 | (wc >> 6)));
          utf8.push_back(static_cast<char>(0x80 | (wc & 0x3F)));
        } else if (wc < 0x10000) {
          utf8.push_back(static_cast<char>(0xE0 | (wc >> 12)));
          utf8.push_back(static_cast<char>(0x80 | ((wc >> 6) & 0x3F)));
          utf8.push_back(static_cast<char>(0x80 | (wc & 0x3F)));
        } else {
          utf8.push_back(static_cast<char>(0xF0 | (wc >> 18)));
          utf8.push_back(static_cast<char>(0x80 | ((wc >> 12) & 0x3F)));
          utf8.push_back(static_cast<char>(0x80 | ((wc >> 6) & 0x3F)));
          utf8.push_back(static_cast<char>(0x80 | (wc & 0x3F)));
        }
      }
      
      Element elem = text(utf8);
      const FtxuiStyle style = styleToFtxuiStyle(currentStyle, theme);
      if (style.fg) elem = elem | color(*style.fg);
      if (style.bg) elem = elem | bgcolor(*style.bg);
      if (style.bold) elem = elem | bold;
      if (cell.underline) elem = elem | underlined;
      if (currentStyle == Style::Link) elem = elem | hyperlink(utf8) | underlined;
      if (currentStyle == Style::PromptButton) elem = elem | reflect(promptButton);
      lineElements.push_back(elem);
    }
    
    lines.push_back(hbox(std::move(lineElements)));
  }
  
  return vbox(std::move(lines));
}

// Map FTXUI events to our Command enum
static Command eventToCommand(const ftxui::Event& event, Screen currentScreen, bool bars) {
  using namespace ftxui;
  
  // Q always quits outside text entry.
  if (event == Event::Character('q') || event == Event::Character('Q')) {
    return Command::Quit;
  }
  
  // ESC goes back (or quits if on main screen)
  if (event == Event::Escape) {
    if (currentScreen == Screen::Overview) {
      return Command::Quit;
    }
    return Command::Back;
  }
  
  // Navigation keys
  if (event == Event::ArrowUp || event == Event::Character('k')) {
    return Command::Up;
  }
  if (event == Event::ArrowDown || event == Event::Character('j')) {
    return Command::Down;
  }
  if (event == Event::ArrowLeft || event == Event::Character('h')) {
    return Command::Left;
  }
  if (event == Event::ArrowRight || event == Event::Character('l')) {
    return Command::Right;
  }
  
  // Enter/Space for activation
  if (event == Event::Return) {
    return Command::Activate;
  }
  if (event == Event::Character(' ')) {
    return Command::Toggle;
  }
  
  if (event == Event::Tab && (currentScreen == Screen::Overview || currentScreen == Screen::Timelines ||
                              currentScreen == Screen::Dmon || currentScreen == Screen::Llm ||
                              bars || currentScreen == Screen::Processes)) return Command::CycleGpu;
  if (currentScreen == Screen::Processes) {
    if (event == Event::PageUp) return Command::ProcessPageUp;
    if (event == Event::PageDown) return Command::ProcessPageDown;
    if (event.is_character() && event.character().size() == 1) {
      const auto command = processKey(event.character()[0]);
      if (command != Command::None) return command;
    }
  }

  // Function keys and shortcuts
  if (event == Event::F1 || event == Event::Character('?')) {
    return Command::NavHelp;
  }
  if (event == Event::F2 || event == Event::Character('w') || event == Event::Character('W')) {
    return Command::NavHardware;
  }
  if (event == Event::F3 || event == Event::Character('b') || event == Event::Character('B')) {
    return Command::NavBenchmarks;
  }
  if (event == Event::F4 || event == Event::Character('c') || event == Event::Character('C')) {
    return Command::NavConfig;
  }
  if (event == Event::F5) {
    return Command::NavProcesses;
  }
  if (event == Event::F10) {
    return Command::Quit;
  }
  if (event == Event::Character('p') || event == Event::Character('P')) {
    return Command::NavProcesses;
  }
  
  // Screen-specific number keys
  if (currentScreen == Screen::Benchmarks) {
    if (event == Event::Character('d') || event == Event::Character('D')) return Command::BenchDetails;
    if (event == Event::Character('1')) {
      return Command::BenchRunAll;
    }
    if (event == Event::Character('2')) {
      return Command::BenchReport;
    }
  } else if (currentScreen == Screen::Timelines || currentScreen == Screen::Llm ||
             isCustomDashboard(currentScreen) || currentScreen == Screen::CustomPicker) {
    if (event == Event::Character('1')) return Command::ViewOverview;
    if (event == Event::Character('2')) return Command::ViewTimelines;
    if (event == Event::Character('3')) return Command::ViewDmon;
    if (event == Event::Character('4'))
      return currentScreen == Screen::Custom ? Command::ChooseCustomView : Command::ViewCustom;
    if (event == Event::Character('5')) return Command::CycleCustomViews;
    if (event == Event::Character('6') || event == Event::Character('L')) return Command::ViewLlm;
    if (event == Event::v || event == Event::V) return Command::ConfigureView;
  }
  if (currentScreen == Screen::Help) {
    if (event == Event::Tab) return Command::NextSection;
    if (event == Event::PageUp) return Command::HelpPageUp;
    if (event == Event::PageDown) return Command::HelpPageDown;
  }
  if ((!bars && isCustomDashboard(currentScreen)) || currentScreen == Screen::Llm || currentScreen == Screen::CustomPicker) {
    if (event == Event::PageUp) return Command::CustomPageUp;
    if (event == Event::PageDown) return Command::CustomPageDown;
  }
  if (currentScreen == Screen::Timelines || bars) {
    if (event == Event::Character('[')) return Command::ZoomOut;
    if (event == Event::Character(']')) return Command::ZoomIn;
    if (event == Event::Character('0')) return Command::ResetZoom;
    if (event == Event::Character('t') || event == Event::Character('T')) return Command::CyclePreset;
    if (event == Event::Character('m') || event == Event::Character('M')) return Command::CycleCpuMeters;
    if (event == Event::PageUp) return Command::CpuBarsPageUp;
    if (event == Event::PageDown) return Command::CpuBarsPageDown;
  }
  
  // Back to timelines
  if (event == Event::Backspace) {
    return Command::Back;
  }
  
  // Config screen actions
  if (currentScreen == Screen::Config || currentScreen == Screen::ViewSettings) {
    if (event == Event::Tab) return Command::NextSection;
    if (event == Event::Character('s') || event == Event::Character('S')) {
      return Command::Save;
    }
    if (event == Event::Character('d') || event == Event::Character('D')) {
      return Command::Defaults;
    }
  }
  
  if (currentScreen == Screen::Hardware) {
    if (event == Event::Character('r') || event == Event::Character('R')) return Command::Refresh;
    if (event == Event::Character('d') || event == Event::Character('D')) return Command::HardwareDetails;
    if (event == Event::PageUp) return Command::HardwarePageUp;
    if (event == Event::PageDown) return Command::HardwarePageDown;
  }
  
  return Command::None;
}

}  // namespace

int FtxuiUi::run(Config& cfg, bool debugMode, const std::filesystem::path& viewFile) {
  if (debugMode) {
    std::cerr << "ai-z: entering FtxuiUi::run()\n";
    std::cerr.flush();
  }

  std::setlocale(LC_ALL, "");

  TuiState state;
  const auto viewsDir = platform::configDirectory() / "views";
  state.customViews = loadCustomViews(viewsDir);
  if (!viewFile.empty()) {
    std::string error;
    state.overrideView = loadCustomView(viewFile, error);
    if (!state.overrideView) {
      std::cerr << "Error loading view " << viewFile << ": " << error << '\n';
      return 1;
    }
    std::error_code ec;
    const auto path = std::filesystem::absolute(viewFile, ec).lexically_normal().generic_u8string();
    state.overrideViewId = "file:" + std::string(path.begin(), path.end());
    if (ec || state.overrideViewId.find_first_of("\r\n") != std::string::npos) {
      std::cerr << "Invalid view path.\n";
      return 1;
    }
    state.screen = Screen::Custom;
  }

  const auto inventory = debugMode ? GpuInventory{0, {}} : detectGpus();
  const auto nvmlCount = inventory.nvmlCount;
  const auto& linuxGpus = inventory.drm;
  const unsigned gpuCount = debugMode ? DemoSampler::gpuCount : std::max(1u, inventory.size());
  const bool detectedGpu = debugMode || inventory.size() != 0;

  // Device names
  const std::string cpuNameFast = ncurses::probeCpuNameFast();
  const unsigned int probeGpuCount = nvmlCount > 0 ? nvmlCount : gpuCount;
  std::vector<std::string> gpuNamesInit = ncurses::probeGpuNamesFast(probeGpuCount, nvmlCount > 0);
  if (!ncurses::hasRealDeviceNames(gpuNamesInit)) {
    std::vector<std::string> cudaNames = ncurses::probeGpuNamesCudaFast(probeGpuCount);
    if (ncurses::hasRealDeviceNames(cudaNames)) gpuNamesInit = std::move(cudaNames);
  }
  if (nvmlCount > 0) {
    for (const auto& device : linuxGpus) {
      std::string name = device.name;
      if (name.empty()) name = device.vendor == GpuVendor::Amd ? "AMD GPU" : "Intel GPU";
      if (!device.pciSlotName.empty()) name += " (" + device.pciSlotName + ")";
      gpuNamesInit.push_back(std::move(name));
    }
  }

  if (!cpuNameFast.empty()) state.cpuDevice = cpuNameFast;
  if (ncurses::hasRealDeviceNames(gpuNamesInit)) state.gpuDeviceNames = std::move(gpuNamesInit);
  if (debugMode) {
    state.cpuDevice = "Demo CPU";
    state.gpuDeviceNames.clear();
    for (unsigned int i = 0; i < gpuCount; ++i) state.gpuDeviceNames.push_back("Demo GPU " + std::to_string(i));
  }
  if (detectedGpu || ncurses::hasRealDeviceNames(state.gpuDeviceNames)) state.customGpuCount = gpuCount;

  auto screen = ftxui::ScreenInteractive::Fullscreen();
  std::atomic<bool> running{true};
  std::mutex stateMutex;
  std::condition_variable_any wake;
  auto redraw = [&] {
    if (running) screen.PostEvent(ftxui::Event::Custom);
  };
  ncurses::GpuTelemetrySampler gpuSampler(gpuCount, inventory);
  if (!debugMode && !envFlagSet("AI_Z_DISABLE_GPU_SAMPLER")) {
    gpuSampler.start([&](ncurses::GpuPoll poll) {
      std::lock_guard lock(stateMutex);
      publishGpu(state, cfg, std::move(poll));
    });
  }

  HardwareInfo hwCache;
  ncurses::BootHardwareProbe bootProbe;
  std::jthread catalogThread, benchThread;
  bool waitingForHardware = false;
  auto startCatalog = [&] {
    auto& view = state.benchmarks;
    if (state.screen != Screen::Benchmarks || !view.devices.empty() || view.detecting) return;
    view.detecting = true;
    if (state.hardware.refreshing) {
      waitingForHardware = true;
      return;
    }
    const auto count = detectedGpu || ncurses::hasRealDeviceNames(state.gpuDeviceNames) ? gpuCount : 0;
    catalogThread = std::jthread([&, count, hw = hwCache, names = state.gpuDeviceNames] {
      BenchmarkView catalog;
      try {
        ncurses::buildBenchRows(catalog, hw, count, inventory, names);
      } catch (...) {
        catalog.devices.clear();
      }
      {
        std::lock_guard lock(stateMutex);
        view.devices = std::move(catalog.devices);
        view.selected = catalog.selected;
        view.detecting = false;
      }
      redraw();
    });
  };
  auto applyHardware = [&]() {
    updateHardwareView(state, hwCache);
    applyTimelineDevicesFromHw(state, hwCache);
    if (debugMode) return;
    if (!hwCache.cpuName.empty() && hwCache.cpuName != "--" && hwCache.cpuName != "unknown") {
      state.cpuDevice = hwCache.cpuName;
    }
    if (!ncurses::hasRealDeviceNames(state.gpuDeviceNames)) {
      auto names = ncurses::parseGpuNames(hwCache, gpuCount);
      if (ncurses::hasRealDeviceNames(names)) state.gpuDeviceNames = std::move(names);
    }
    if (ncurses::hasRealDeviceNames(state.gpuDeviceNames)) state.customGpuCount = gpuCount;
  };
  auto refreshHardware = [&]() {
    if (state.hardware.refreshing) return;
    state.hardware.refreshing = true;
    bootProbe.start(redraw);
  };
  auto consumeProbe = [&]() {
    if (!state.hardware.refreshing || !bootProbe.tryConsume(hwCache, state.hardwareLines)) return;
    state.hardware.refreshing = false;
    applyHardware();
    if (waitingForHardware) {
      waitingForHardware = false;
      state.benchmarks.detecting = false;
      startCatalog();
    }
  };
  if (!debugMode && !envFlagSet("AI_Z_DISABLE_BOOT_PROBE")) refreshHardware();

  std::optional<std::uint32_t> smokeMs;
  if (const char* v = std::getenv("AI_Z_TUI_SMOKE_MS")) {
    const long ms = std::strtol(v, nullptr, 10);
    if (ms > 0) smokeMs = static_cast<std::uint32_t>(ms);
  }
  const auto smokeStart = std::chrono::steady_clock::now();

  auto adjustRefreshMs = [&](bool faster) {
    const std::uint32_t cur = cfg.refreshMs;
    const std::uint32_t step = std::max<std::uint32_t>(10u, cur / 10u);
    std::uint64_t next = cur;
    if (faster) {
      next = (cur > step) ? (static_cast<std::uint64_t>(cur) - step) : 0ull;
    } else {
      next = static_cast<std::uint64_t>(cur) + step;
    }
    next = std::clamp<std::uint64_t>(next, Config::minRefreshMs, Config::maxRefreshMs);
    cfg.refreshMs = static_cast<std::uint32_t>(next);
    wake.notify_all();
  };

  std::atomic<bool> cancelImport{false};
  std::future<ViewImportResult> viewImport;
  ftxui::InputOption importInputOptions;
  importInputOptions.content = &state.customImportSource;
  importInputOptions.cursor_position = &state.customImportCursor;
  importInputOptions.multiline = false;
  auto importInput = ftxui::Input(std::move(importInputOptions));
  ftxui::InputOption inferenceOptions;
  inferenceOptions.content = &state.inferenceInput;
  inferenceOptions.cursor_position = &state.inferenceCursor;
  inferenceOptions.multiline = false;
  auto inferenceInput = ftxui::Input(std::move(inferenceOptions));
  ftxui::InputOption searchOptions;
  searchOptions.content = &state.processes.query;
  searchOptions.cursor_position = &state.processes.cursor;
  searchOptions.multiline = false;
  auto processSearch = ftxui::Input(std::move(searchOptions));
  bool searchPasting = false;
  bool importPasting = false;
  bool inferencePasting = false;
  bool importPasteInvalid = false;

  const auto inViewPicker = [&] { return state.screen == Screen::CustomPicker; };
  const auto finishImport = [&] {
    if (!viewImport.valid() || viewImport.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    state.customImportPending = false;
    ViewImportResult result;
    try {
      result = viewImport.get();
    } catch (const std::exception&) {
      result.error = "Could not import the view.";
    }
    if (!result.entry) {
      state.customImportError = std::move(result.error);
      state.customImportEditing = inViewPicker();
      return;
    }
    state.customImportSource.clear();
    state.customImportCursor = 0;
    state.customImportDone = true;
    const auto existing = std::find_if(state.customViews.begin(), state.customViews.end(), [&](const ViewEntry& entry) {
      return entry.id == result.entry->id;
    });
    if (inViewPicker()) {
      state.customViewSel = static_cast<int>(existing - state.customViews.begin());
    }
    if (existing == state.customViews.end()) state.customViews.push_back(std::move(*result.entry));
    else *existing = std::move(*result.entry);
  };
  
  // Use the actual rendered bounds, including any wrapping and scrolling.
  ftxui::Box promptButton{.x_max = -1};
  auto renderer = ftxui::Renderer([&] {
    // Get terminal dimensions
    int cols = ftxui::Terminal::Size().dimx;
    int rows = ftxui::Terminal::Size().dimy;
    std::lock_guard lock(stateMutex);
    finishImport();
    consumeProbe();
    expireGpu(state, SampleClock::now());

    // Render to Frame
    Frame frame;
    Viewport vp{cols, rows};
    renderFrame(frame, vp, state, cfg, debugMode);
    
    // Convert to FTXUI element and force it to fill the terminal
    using namespace ftxui;
    const auto theme = state.screen == Screen::Config ? state.draft.colorTheme : cfg.colorTheme;
    return frameToElement(frame, theme, promptButton) | size(WIDTH, EQUAL, cols) | size(HEIGHT, EQUAL, rows);
  });

  // Event handler component
  auto component = ftxui::CatchEvent(renderer, [&](ftxui::Event event) {
    // Handle resize
    if (event == ftxui::Event::Custom) {
      return false;
    }
    std::lock_guard lock(stateMutex);

    auto& processes = state.processes;
    if (state.screen == Screen::Processes && processes.searching) {
      using ftxui::Event;
      if (event == Event::Special("\x1b[200~")) searchPasting = true;
      else if (event == Event::Special("\x1b[201~")) searchPasting = false;
      else if (searchPasting && !event.is_character()) return true;
      else if (event == Event::Return) processes.searching = false;
      else if (event == Event::Escape || event == Event::CtrlU) {
        processes.query.clear();
        processes.cursor = 0;
        processes.searching = event != Event::Escape;
      } else if (!event.is_mouse() && (!event.is_character() ||
                 processes.query.size() + event.character().size() <= 256)) {
        processSearch->OnEvent(event);
      }
      filterProcesses(processes);
      return true;
    }

    if (state.inferenceEditing) {
      using ftxui::Event;
      if (event == Event::Special("\x1b[200~")) {
        inferencePasting = true;
      } else if (event == Event::Special("\x1b[201~")) {
        inferencePasting = false;
      } else if (inferencePasting && (!event.is_character() || !state.inferenceError.empty())) {
        if (event == Event::Return || event == Event::Tab) {
          state.inferenceInput.clear();
          state.inferenceCursor = 0;
          state.inferenceError = "Paste a single line.";
        }
      } else if (event == Event::Escape) {
        state.inferenceEditing = false;
      } else if (event == Event::Return) {
        const auto value = trimAscii(state.inferenceInput);
        if (value.size() > 2048 || value.find_first_of("\r\n") != value.npos) {
          state.inferenceError = "Enter a single line of up to 2048 bytes.";
        } else if (state.inferenceSel == 3 && !inference::validEndpoint(value)) {
          state.inferenceError = "Use an HTTP(S) base URL without credentials, query or fragment.";
        } else {
          inferenceSetting(state.draft.inference, state.inferenceSel) = value;
          state.inferenceEditing = false;
        }
      } else if (event == Event::CtrlU) {
        state.inferenceInput.clear();
        state.inferenceCursor = 0;
        state.inferenceError.clear();
      } else if (!event.is_mouse() && (!event.is_character() || state.inferenceInput.size() <= 2048)) {
        if (inferenceInput->OnEvent(event)) state.inferenceError.clear();
      }
      return true;
    }

    if (state.screen == Screen::Config || (inViewPicker() && !state.customImportEditing)) {
      bool copy = event == ftxui::Event::p || event == ftxui::Event::P;
      if (event.is_mouse()) {
        const auto& mouse = event.mouse();
        copy = mouse.button == ftxui::Mouse::Left && mouse.motion == ftxui::Mouse::Pressed &&
               promptButton.Contain(mouse.x, mouse.y);
      }
      if (copy) {
        using i18n::MsgId;
        const auto result = platform::copyToClipboard(agentPrompt());
        state.promptNotice = result == platform::CopyResult::Copied ? MsgId::PromptCopied :
            result == platform::CopyResult::TerminalRequest ? MsgId::PromptSent : MsgId::PromptUnavailable;
        return true;
      }
    }

    if (inViewPicker() && state.customImportEditing) {
      using ftxui::Event;
      if (event == Event::Special("\x1b[200~")) {
        importPasting = true;
        importPasteInvalid = false;
      } else if (event == Event::Special("\x1b[201~")) {
        importPasting = false;
      } else if (importPasting && (importPasteInvalid || !event.is_character())) {
        if (event == Event::Return || event == Event::Tab) {
          importPasteInvalid = true;
          state.customImportError = "Paste a single URL or file path.";
          state.customImportSource.clear();
          state.customImportCursor = 0;
        }
      } else if (event == Event::Escape) {
        state.customImportEditing = false;
        state.customImportError.clear();
        state.customImportSource.clear();
        state.customImportCursor = 0;
      } else if (event == Event::Return) {
        try {
          viewImport = std::async(std::launch::async, [source = state.customImportSource, &viewsDir, &cancelImport] {
            return importCustomView(source, viewsDir, cancelImport);
          });
          state.customImportError.clear();
          state.customImportEditing = false;
          state.customImportPending = true;
        } catch (const std::system_error&) {
          state.customImportError = "Could not start the import.";
        }
      } else if (event == Event::CtrlU) {
        state.customImportError.clear();
        state.customImportSource.clear();
        state.customImportCursor = 0;
      } else if (!event.is_mouse() && (!event.is_character() ||
                 state.customImportSource.size() <= kMaxCustomViewImportSource)) {
        if (importInput->OnEvent(event)) state.customImportError.clear();
      }
      return true;
    }
    if (inViewPicker() && (event == ftxui::Event::r || event == ftxui::Event::R)) {
      const auto* selected = highlightedCustomView(state);
      const auto id = selected ? selected->id : std::string{};
      state.customViews = loadCustomViews(viewsDir);
      state.customViewSel = static_cast<int>(customViewIndex(state, id).value_or(0));
      state.promptNotice.reset();
      state.customImportDone = false;
      state.customImportError.clear();
      return true;
    }
    if ((inViewPicker() || state.screen == Screen::Custom) &&
        (event == ftxui::Event::i || event == ftxui::Event::I)) {
      if (!inViewPicker()) applyCommand(state, cfg, Command::ChooseCustomView);
      if (!state.customImportPending) {
        state.customImportDone = false;
        state.customImportEditing = true;
        importPasting = false;
      }
      return true;
    }
    
    // Speed controls
    if (!state.editingSettings() && (event == ftxui::Event::Character('+') || event == ftxui::Event::Character('='))) {
      adjustRefreshMs(true);
      return true;
    }
    if (!state.editingSettings() && (event == ftxui::Event::Character('-') || event == ftxui::Event::Character('_'))) {
      adjustRefreshMs(false);
      return true;
    }
    
    const bool bars = state.screen == Screen::Custom && isBarsView(state, cfg);
    Command cmd = eventToCommand(event, state.screen, bars);
    
    if (cmd == Command::None) {
      return false;
    }
    
    if (cmd == Command::Quit) {
      running = false;
      screen.Exit();
      return true;
    }
    
    if (state.screen == Screen::Custom && !bars && cmd == Command::Activate) cmd = Command::ChooseCustomView;
    // Pick up files added by a coding assistant without requiring a restart.
    if (cmd == Command::ChooseCustomView || cmd == Command::NavConfig ||
        (cmd == Command::ViewCustom && !inViewPicker()))
      state.customViews = loadCustomViews(viewsDir);
    if (state.screen == Screen::Processes || state.editingSettings() || state.screen == Screen::CustomPicker ||
        cmd == Command::NavHelp || cmd == Command::NavHardware || cmd == Command::NavBenchmarks ||
        cmd == Command::NavConfig || cmd == Command::NavProcesses || cmd == Command::Back ||
        state.screen == Screen::Help || state.screen == Screen::Timelines || state.screen == Screen::Llm ||
        isCustomDashboard(state.screen)) {
      const auto size = ftxui::Terminal::Size();
      const auto previousRefresh = cfg.refreshMs;
      applyCommand(state, cfg, cmd, {size.dimx, size.dimy});
      if (previousRefresh != cfg.refreshMs) wake.notify_all();
      if (state.screen == Screen::Hardware || state.screen == Screen::Benchmarks) {
        if (state.hardwareLines.empty()) refreshHardware();
        startCatalog();
      }
      return true;
    }

    if (state.screen == Screen::Hardware) {
      if (cmd == Command::Refresh) {
        refreshHardware();
      } else {
        const auto size = ftxui::Terminal::Size();
        applyCommand(state, cfg, cmd, {size.dimx, size.dimy});
      }
      return true;
    }
    
    if (state.screen == Screen::Benchmarks) {
      if (state.benchmarks.detecting) return true;
      if (cmd == Command::Activate || cmd == Command::BenchRunAll) {
        ncurses::benchRun(benchThread, state.benchmarks, cmd == Command::BenchRunAll,
                          [&screen]() { screen.PostEvent(ftxui::Event::Custom); });
      } else if (cmd == Command::BenchReport) {
        ncurses::benchGenerateHtmlReport(state);
      } else {
        applyCommand(state, cfg, cmd);
      }
      return true;
    }

    return false;
  });

  // HTTP and journal I/O must not delay the GPU sampler or hold the UI lock.
  std::jthread inferenceWorker;
  if (!debugMode) {
    inferenceWorker = std::jthread([&](std::stop_token stop) {
      std::optional<inference::Monitor> monitor;
      while (!stop.stop_requested()) {
        const auto next = SampleClock::now() + std::chrono::seconds(1);
        try {
          InferenceConfig settings;
          {
            std::lock_guard lock(stateMutex);
            settings = cfg.inference;
          }
          if (!monitor) monitor.emplace();
          auto rows = monitor->sample(settings, stop);
          std::lock_guard lock(stateMutex);
          if (settings == cfg.inference) state.latest.inference = std::move(rows);
        } catch (...) {
          monitor.reset();
          std::lock_guard lock(stateMutex);
          state.latest.inference.clear();
        }
        std::unique_lock lock(stateMutex);
        wake.wait_until(lock, stop, next, [] { return false; });
      }
    });
  }

  std::optional<DemoSampler> demo;
  if (debugMode) demo.emplace();
  HostSampler host(inventory);
  std::jthread updateThread([&](std::stop_token stop) {
    while (!stop.stop_requested() && running) {
      const auto start = SampleClock::now();
      if (smokeMs && start - smokeStart >= std::chrono::milliseconds(*smokeMs)) {
        screen.Exit();
        break;
      }
      ProcessRequest request;
      std::uint32_t refresh;
      {
        std::lock_guard lock(stateMutex);
        refresh = cfg.refreshMs;
        request.showProcesses = state.screen == Screen::Processes && !state.processes.paused;
        if (isCustomDashboard(state.dashboard())) {
          if (const auto view = activeCustomView(state, state.editingSettings() ? state.draft : cfg)) {
            request.cpuRows = view->cpuProcessRows;
            request.ramRows = view->ramProcessRows;
            request.gpuTable = view->gpuProcesses && state.customGpuCount > 0;
          }
        }
      }

      const auto interval = std::chrono::milliseconds(refresh);
      try {
        if (demo) {
          auto poll = demo->sample(request);
          std::lock_guard lock(stateMutex);
          publishGpu(state, cfg, std::move(poll.gpu), interval);
          state.latest.inference = {std::move(poll.server)};
          publishHost(state, cfg, request, std::move(poll.host));
        } else {
          auto poll = host.sample(request);
          std::lock_guard lock(stateMutex);
          publishHost(state, cfg, request, std::move(poll));
        }
      } catch (...) {
        // A transient read failure produces a gap instead of a stale value.
        std::lock_guard lock(stateMutex);
        publishHost(state, cfg, request, {});
      }

      redraw();
      auto next = metrics::nextPoll(start, interval);
      if (smokeMs) next = std::min(next, smokeStart + std::chrono::milliseconds(*smokeMs));
      std::unique_lock lock(stateMutex);
      wake.wait_until(lock, stop, next, [&] { return !running || cfg.refreshMs != refresh; });
    }
  });

  screen.Loop(component);

  running = false;
  benchThread.request_stop();
  updateThread.request_stop();
  inferenceWorker.request_stop();
  cancelImport.store(true);
  gpuSampler.stop();
  if (viewImport.valid()) viewImport.wait();
  return 0;
}

// Factory function - this replaces makeUi()
std::unique_ptr<Ui> makeUi() {
  return std::make_unique<FtxuiUi>();
}

}  // namespace aiz
