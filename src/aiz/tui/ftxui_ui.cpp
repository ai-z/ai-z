#include <aiz/tui/ftxui_ui.h>

#include <aiz/tui/tui_core.h>

#include <aiz/bench/bench.h>
#include <aiz/hw/hardware_info.h>
#include <aiz/i18n.h>
#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/disk_bandwidth.h>
#include <aiz/metrics/network_bandwidth.h>
#include <aiz/metrics/nvidia_nvml.h>
#include <aiz/metrics/process_list.h>
#include <aiz/metrics/ram_usage.h>
#include <aiz/metrics/timeline.h>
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
#include <cstdlib>
#include <cstring>
#include <future>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(AI_Z_PLATFORM_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif
#endif

// Reuse the existing helpers from the ncurses implementation.
#include "ncurses_probe.h"
#include "../metrics/telemetry_readings.h"
#include "ncurses_bench.h"
#include "ncurses_sampler.h"
#include "../metrics/gpu_inventory.h"
#if defined(AI_Z_PLATFORM_LINUX)
#include "../metrics/amd_process.h"
#endif
#include "ncurses_bootprobe.h"
#include "ncurses_bench_rows.h"
#include "tui_widgets.h"
#include "../agent.h"
#include "../platform/clipboard.h"
#include "../metrics/inference.h"

namespace aiz {

namespace {

static std::vector<CpuProcessInfo> demoProcesses() {
  std::vector<CpuProcessInfo> processes;
  const char* names[] = {"inference", "renderer", "terminal", "editor", "worker", "indexer",
                         "compositor", "file-manager", "audio", "sync", "agent", "shell"};
  for (int i = 0; i < 12; ++i) {
    processes.push_back({1000 + i, names[i], {}, 83.0 / (i + 1), 1024ull * 1024 * (64 + i * 36)});
  }
  return processes;
}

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

static std::string formatRamText(const std::optional<RamUsage>& ram) {
  if (!ram) return "--";
  std::ostringstream out;
  out << std::fixed << std::setprecision(1) << ram->usedGiB << "/" << ram->totalGiB
      << "G(" << std::setprecision(0) << ram->usedPct << "%)";
  return out.str();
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

static bool windowsEnvFlagSet(const char* name) {
  if (!name) return false;
  if (const char* v = std::getenv(name)) {
    if (*v == '\0') return false;
    if (v[0] == '0' && v[1] == '\0') return false;
    return true;
  }
  return false;
}

class RandomWalk {
public:
  RandomWalk(double minV, double maxV, double stepStd)
      : minV_(minV), maxV_(maxV), step_(0.0, stepStd) {
    std::random_device rd;
    rng_.seed(rd());
    std::uniform_real_distribution<double> init(minV_, maxV_);
    value_ = init(rng_);
  }

  double next() {
    value_ = std::clamp(value_ + step_(rng_), minV_, maxV_);
    return value_;
  }

private:
  double minV_;
  double maxV_;
  std::mt19937 rng_;
  std::normal_distribution<double> step_;
  double value_ = 0.0;
};

#if defined(AI_Z_PLATFORM_WINDOWS)
static bool enableWindowsVirtualTerminal() {
  // Set console code page to UTF-8 so Unicode block characters (█▄▀ etc.)
  // display correctly even without the Windows "Beta: Use Unicode UTF-8"
  // option enabled.
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);

  HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
  if (hOut == INVALID_HANDLE_VALUE) return false;
  DWORD mode = 0;
  if (!GetConsoleMode(hOut, &mode)) return false;
  mode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
  if (!SetConsoleMode(hOut, mode)) return false;

  HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
  if (hIn == INVALID_HANDLE_VALUE) return false;
  if (!GetConsoleMode(hIn, &mode)) return false;
  mode |= ENABLE_VIRTUAL_TERMINAL_INPUT;
  SetConsoleMode(hIn, mode);
  return true;
}
#endif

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

#if defined(AI_Z_PLATFORM_WINDOWS)
  enableWindowsVirtualTerminal();
#endif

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

  CpuUsageCollector cpuCol;
  CpuCoreUsageCollector cpuCoreCol;
  DiskBandwidthCollector diskReadCol(DiskBandwidthMode::Read);
  DiskBandwidthCollector diskWriteCol(DiskBandwidthMode::Write);
  NetworkBandwidthCollector netRxCol(NetworkBandwidthMode::Rx);
  NetworkBandwidthCollector netTxCol(NetworkBandwidthMode::Tx);
  ProcessSampler procSampler;

  // Debug generators
  RandomWalk dbgCpu(0.0, 100.0, 10.0);
  RandomWalk dbgCpuMax(0.0, 100.0, 12.0);
  RandomWalk dbgGpu(0.0, 100.0, 12.0);
  RandomWalk dbgDiskR(0.0, 3000.0, 250.0);
  RandomWalk dbgDiskW(0.0, 3000.0, 250.0);
  RandomWalk dbgNetRx(0.0, 5000.0, 350.0);
  RandomWalk dbgNetTx(0.0, 5000.0, 350.0);
  RandomWalk dbgPcieRx(0.0, 32000.0, 2500.0);
  RandomWalk dbgPcieTx(0.0, 32000.0, 2500.0);
  RandomWalk dbgRamPct(0.0, 100.0, 6.0);
  RandomWalk dbgVramPct(0.0, 100.0, 8.0);
  RandomWalk dbgGpuW(5.0, 350.0, 20.0);
  RandomWalk dbgGpuTemp(25.0, 92.0, 6.0);

  unsigned int gpuCount = debugMode ? 4 : 1;
  bool detectedGpu = debugMode;
  const auto inventory = debugMode ? GpuInventory{0, {}} : detectGpus();
  const auto nvmlCount = inventory.nvmlCount;
  const auto& linuxGpus = inventory.drm;
  if (!debugMode) {
    const unsigned int count = inventory.size();
    if (count > 0) {
      gpuCount = count;
      detectedGpu = true;
    }
#if defined(_WIN32)
    if (!detectedGpu) {
      if (const unsigned int nSys = ncurses::probeGpuCountFast(); nSys > 0) {
        gpuCount = nSys;
        detectedGpu = true;
      }
    }
#endif
  }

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

#if defined(AI_Z_PLATFORM_LINUX)
  AmdProcessSampler amdProcesses(linuxGpus, nvmlCount);
#endif
  ncurses::GpuTelemetrySampler gpuSampler(gpuCount, nvmlCount, linuxGpus);
  const bool disableGpuSampler = windowsEnvFlagSet("AI_Z_DISABLE_GPU_SAMPLER");
  if (!debugMode && !disableGpuSampler) {
    gpuSampler.start();
  }

#if defined(_WIN32)
  if (!debugMode && nvmlCount == 0 && !ncurses::GpuTelemetrySampler::isPcieThroughputSupported()) {
    cfg.showPcieRx = false;
    cfg.showPcieTx = false;
  }
#endif

  // Hardware probe cache
  HardwareInfo hwCache;

  // Boot-time hardware probe
  ncurses::BootHardwareProbe bootProbe;
  const bool disableBootProbe = windowsEnvFlagSet("AI_Z_DISABLE_BOOT_PROBE");
#if defined(_WIN32)
  const bool enableBootProbeThread = windowsEnvFlagSet("AI_Z_ENABLE_BOOT_PROBE");
#else
  const bool enableBootProbeThread = true;
#endif

  const bool backgroundProbe = !debugMode && !disableBootProbe && enableBootProbeThread;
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
    if (backgroundProbe) {
      bootProbe.start();
      state.hardware.refreshing = true;
    } else {
      hwCache = HardwareInfo::probe();
      state.hardwareLines = hwCache.toLines();
      applyHardware();
    }
  };
  auto consumeProbe = [&]() {
    if (!state.hardware.refreshing || !bootProbe.tryConsume(hwCache, state.hardwareLines)) return;
    bootProbe.stop();
    state.hardware.refreshing = false;
    applyHardware();
  };
  if (backgroundProbe) refreshHardware();

  // Benchmark runner state
  std::jthread benchThread;
  auto ensureHardwareAndBenches = [&]() {
    if (state.hardwareLines.empty()) {
      if (!state.hardware.refreshing) refreshHardware();
      // The benchmark catalog needs device names. Hardware can show the
      // pending probe without blocking navigation or probing twice.
      if (state.screen == Screen::Benchmarks && state.hardware.refreshing) bootProbe.stop();
      consumeProbe();
    }
    // A late boot probe must never replace a running test or erase results.
    if (state.screen == Screen::Benchmarks && state.benchmarks.devices.empty()) {
      const bool hasGpu = detectedGpu || ncurses::hasRealDeviceNames(state.gpuDeviceNames);
      ncurses::buildBenchRows(state, hwCache, hasGpu ? gpuCount : 0, inventory);
    }
  };

  std::uint64_t uiTick = 0;
  std::atomic<bool> running{true};
  std::mutex stateMutex;

  std::optional<std::uint32_t> smokeMs;
  if (const char* v = std::getenv("AI_Z_TUI_SMOKE_MS")) {
    const long ms = std::strtol(v, nullptr, 10);
    if (ms > 0) smokeMs = static_cast<std::uint32_t>(ms);
  }
  const auto smokeStart = std::chrono::steady_clock::now();

  constexpr std::uint32_t kRefreshMinMs = 200;
  constexpr std::uint32_t kRefreshMaxMs = 5000;

  auto adjustRefreshMs = [&](bool faster) {
    const std::uint32_t cur = cfg.refreshMs;
    const std::uint32_t step = std::max<std::uint32_t>(10u, cur / 10u);
    std::uint64_t next = cur;
    if (faster) {
      next = (cur > step) ? (static_cast<std::uint64_t>(cur) - step) : 0ull;
    } else {
      next = static_cast<std::uint64_t>(cur) + step;
    }
    next = std::clamp<std::uint64_t>(next, kRefreshMinMs, kRefreshMaxMs);
    cfg.refreshMs = static_cast<std::uint32_t>(next);
  };

  // FTXUI screen
  auto screen = ftxui::ScreenInteractive::Fullscreen();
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
      applyCommand(state, cfg, cmd, {size.dimx, size.dimy});
      if (state.screen == Screen::Hardware || state.screen == Screen::Benchmarks) ensureHardwareAndBenches();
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
      inference::Monitor monitor;
      while (!stop.stop_requested()) {
        const auto next = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        InferenceConfig settings;
        {
          std::lock_guard lock(stateMutex);
          settings = cfg.inference;
        }
        auto rows = monitor.sample(settings, stop);
        {
          std::lock_guard lock(stateMutex);
          if (settings == cfg.inference) state.latest.inference = std::move(rows);
        }
        while (!stop.stop_requested() && std::chrono::steady_clock::now() < next)
          std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
    });
  }

  // Background update loop
  std::atomic<bool> stopUpdate{false};
  std::thread updateThread([&]() {
    while (!stopUpdate && running) {
      auto frameStart = std::chrono::steady_clock::now();
      
      if (smokeMs) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - smokeStart);
        if (elapsed.count() >= static_cast<long long>(*smokeMs)) {
          running = false;
          screen.Exit();
          break;
        }
      }
      
      ++uiTick;
      bool showProcesses = false;
      bool gpuProcessTable = false;
      int cpuProcessRows = 0;
      int ramProcessRows = 0;
      {
        std::lock_guard lock(stateMutex);
        showProcesses = state.screen == Screen::Processes && !state.processes.paused;
        if (isCustomDashboard(state.dashboard())) {
          if (const auto view = activeCustomView(state, state.editingSettings() ? state.draft : cfg)) {
            cpuProcessRows = view->cpuProcessRows;
            ramProcessRows = view->ramProcessRows;
            gpuProcessTable = view->gpuProcesses && state.customGpuCount > 0;
          }
        }
      }
      
      // Sample telemetry
      std::optional<Sample> cpu, disk, diskRead, diskWrite, netRx, netTx;
      std::vector<CpuCoreUsage> cpuCores;
      std::optional<RamUsage> ram;
      std::optional<Sample> ramPct, pcieRx, pcieTx;
      std::vector<std::optional<metrics::GpuTelemetry>> gpuTel(gpuCount);
      
      if (debugMode) {
        const double cpuVal = dbgCpu.next();
        cpu = Sample{cpuVal, "%", "debug"};
        const double maxBusy = std::max(cpuVal, dbgCpuMax.next());
        for (unsigned int i = 0; i < 8; ++i) {
          cpuCores.push_back({0, i, maxBusy * (1.0 - i / 10.0)});
        }
        diskRead = Sample{dbgDiskR.next(), "MB/s", ""};
        diskWrite = Sample{dbgDiskW.next(), "MB/s", ""};
        netRx = Sample{dbgNetRx.next(), "MB/s", ""};
        netTx = Sample{dbgNetTx.next(), "MB/s", ""};
        pcieRx = Sample{dbgPcieRx.next(), "MB/s", "debug"};
        pcieTx = Sample{dbgPcieTx.next(), "MB/s", "debug"};

        const double totalRam = readRamTotalGiB().value_or(16.0);
        const double ramPctV = dbgRamPct.next();
        const double usedRam = (ramPctV / 100.0) * totalRam;
        ram = RamUsage{usedRam, totalRam, ramPctV};
        ramPct = Sample{ramPctV, "%", "debug"};

        const double util = dbgGpu.next();
        metrics::GpuTelemetry gt;
        gt.utilPct = util;
        gt.smActivePct = util * (0.6 + 0.3 * std::sin(uiTick * 0.14));
        gt.memUtilPct = util * 0.8;
        gt.vramUsedGiB = 4.0 + (dbgVramPct.next() / 100.0) * 20.0;
        gt.vramTotalGiB = 24.0;
        gt.watts = dbgGpuW.next();
        gt.tempC = dbgGpuTemp.next();
        gt.gpuClockMHz = static_cast<unsigned int>(1500 + util * 5);
        gt.memClockMHz = static_cast<unsigned int>(8000 + util * 10);
        gt.encoderUtilPct = util * 0.3;
        gt.decoderUtilPct = util * 0.2;
        gt.hotspotC = *gt.tempC + 12;
        gt.memoryTempC = *gt.tempC + 6;
        gt.powerLimitWatts = 300;
        gt.voltageMv = static_cast<unsigned int>(650 + 4 * util);
        gt.fanRpm = static_cast<unsigned int>(800 + 24 * util);
        gt.fanPct = 20 + 0.6 * util;
        gt.gttUsedGiB = 0.5 + util * 0.02;
        gt.gttTotalGiB = 16;
        gt.visibleVramUsedGiB = gt.vramUsedGiB;
        gt.visibleVramTotalGiB = gt.vramTotalGiB;
        gt.socClockMHz = 900;
        gt.fabricClockMHz = 1250;
        gt.dclkMHz = 25 + static_cast<unsigned>(util * 8);
        gt.socVoltageMv = 825;
        gt.memVoltageMv = 1250;
        gt.vrGfxTempC = *gt.tempC + 3;
        gt.vrSocTempC = *gt.tempC - 2;
        gt.vrMemTempC = *gt.tempC + 1;
        gt.sampleCycles = uiTick * 500ULL;
        gt.pptCycles = uiTick * 5ULL;
        gt.prochotCycles = gt.socketThermalCycles = gt.vrThermalCycles = gt.hbmThermalCycles = 0;
        gt.videoActivityPct = util * 0.4;
        gt.throttled = *gt.tempC > 88;
        gt.eccCorrectable = 0;
        gt.eccUncorrectable = 0;
        gt.eccDeferred = 0;
        gt.pcieLinkGen = 4;
        gt.pcieLinkWidth = 16;
        gt.pcieRxMBps = pcieRx->value;
        gt.pcieTxMBps = pcieTx->value;
        gt.source = "nvml";
        gt.pstate = util > 10 ? "P2" : "P8";
        gt.jpegUtilPct = util * 0.05;
        gt.ofaUtilPct = util * 0.08;
        gt.videoClockMHz = 1200 + static_cast<unsigned>(util * 5);
        gt.powerAverageWatts = gt.watts;
        gt.powerInstantWatts = *gt.watts * (1 + 0.04 * std::sin(uiTick * 0.3));
        gt.energyMilliJoules = uiTick * 75000ULL;
        gt.powerCapNs = uiTick * 1000ULL;
        gt.thermalThrottleNs = gt.swThermalSlowdownNs = gt.hwThermalSlowdownNs = gt.hwPowerBrakeNs = 0;
        gt.pcieReplayCount = 0;
        gt.bar1UsedBytes = 96ULL << 20;
        gt.bar1TotalBytes = 24ULL << 30;
        const auto simulateEngines = [](auto& gpu) {
          const double busy = *gpu.utilPct;
          gpu.computeUtilPct = busy * 0.8;
          gpu.renderUtilPct = busy * 0.3;
          gpu.copyUtilPct = busy * 0.2;
          gpu.mediaEnhancementUtilPct = busy * 0.1;
          gpu.euActivePct = busy * 0.75;
          gpu.euStallPct = busy * 0.25;
          gpu.euIdlePct = 100 - busy;
          gpu.memoryReadMBps = busy * 800;
          gpu.memoryWriteMBps = busy * 400;
          gpu.memoryBandwidthPct = busy * 0.6;
          gpu.throttleReason = *gpu.throttled ? "thermal" : "none";
          gpu.rasErrors["reset_uncorrectable"] = 0;
          gpu.powerMaxLimitWatts = 300;
        };
        simulateEngines(gt);
        gpuTel[0] = gt;
        for (unsigned int i = 1; i < gpuCount; ++i) {
          auto device = gt;
          device.utilPct = std::clamp(util + (i % 2 == 0 ? 11.0 : -14.0) * i, 0.0, 100.0);
          device.smActivePct = *device.utilPct * (0.6 + 0.3 * std::sin(uiTick * 0.14 + i));
          device.memUtilPct = *device.utilPct * 0.8;
          device.encoderUtilPct = *device.utilPct * 0.3;
          device.decoderUtilPct = *device.utilPct * 0.2;
          device.pcieRxMBps = *gt.pcieRxMBps / (i + 1);
          device.pcieTxMBps = *gt.pcieTxMBps / (i + 1);
          device.watts = *gt.watts * (1.0 - 0.15 * i);
          device.tempC = *gt.tempC + i * 2.0;
          device.hotspotC = *device.tempC + 8;
          device.throttled = *device.tempC > 88;
          device.memoryTempC = *device.tempC + 4;
          // Exercise both video layouts in simulated GPUs.
          if (i == 1) {
            device.encoderUtilPct.reset();
            device.decoderUtilPct.reset();
          }
          device.videoActivityPct = *device.utilPct * 0.4;
          device.vramUsedGiB = *gt.vramUsedGiB * (1.0 - 0.12 * i);
          device.gpuClockMHz = *gt.gpuClockMHz - i * 100;
          pcieRx->value += *device.pcieRxMBps;
          pcieTx->value += *device.pcieTxMBps;
          simulateEngines(device);
          gpuTel[i] = device;
        }
      } else {
        cpu = cpuCol.sample();
        cpuCores = cpuCoreCol.sample();
        diskRead = diskReadCol.sample();
        diskWrite = diskWriteCol.sample();
        netRx = netRxCol.sample();
        netTx = netTxCol.sample();
        ram = readRamUsage();
        if (ram) ramPct = Sample{ram->usedPct, "%", "os"};

        std::optional<ncurses::GpuPcieThroughput> pcie;
        gpuSampler.snapshot(gpuTel, pcie);

        if (pcie) {
          pcieRx = Sample{pcie->rxMBps, "MB/s", pcie->source};
          pcieTx = Sample{pcie->txMBps, "MB/s", pcie->source};
        }
      }
      
      // Share one CPU process snapshot across the GPU, CPU and RAM tables.
      const bool readGpuProcesses = showProcesses || gpuProcessTable;
      std::vector<CpuProcessInfo> processes, cpuProcesses, ramProcesses;
      if (cpuProcessRows || ramProcessRows || readGpuProcesses) {
        const auto limit = ramProcessRows || readGpuProcesses ? std::numeric_limits<std::size_t>::max()
                                                              : static_cast<std::size_t>(cpuProcessRows);
        processes = debugMode ? demoProcesses() : procSampler.sampleTop(limit);
      }

      // Read /proc outside the render lock. Keep a separate row per (PID, GPU).
      std::vector<ProcessEntry> procRows;
#if defined(AI_Z_PLATFORM_LINUX)
      if (!readGpuProcesses) amdProcesses.reset();
#endif
      if (readGpuProcesses) {
        std::unordered_map<int, std::size_t> cpuRows;
        for (const auto& p : processes) {
          cpuRows.emplace(p.pid, procRows.size());
          ProcessEntry entry;
          entry.pid = p.pid;
          entry.name = p.name;
          entry.cmdline = p.cmdline;
          entry.cpuPct = p.cpuPct;
          entry.ramBytes = p.ramBytes;
          procRows.push_back(std::move(entry));
        }
        const auto attach = [&](int pid, unsigned int gpu, std::optional<double> load,
                                std::optional<double> vram, std::optional<double> gtt) {
          auto it = cpuRows.find(pid);
          if (it == cpuRows.end()) return;
          auto index = it->second;
          if (procRows[index].gpuIndex) {
            procRows.push_back(procRows[index]);
            index = procRows.size() - 1;
          }
          auto& entry = procRows[index];
          entry.gpuIndex = static_cast<int>(gpu);
          entry.gpuUtilPct = load;
          entry.vramUsedGiB = vram;
          entry.gttUsedGiB = gtt;
        };
        if (debugMode) {
          procRows.front().cmdline = "llama-server --model demo-8b.gguf --ctx-size 32768 --port 8080";
          for (unsigned int i = 0; i < 8; ++i) {
            const auto& device = *gpuTel[i % gpuCount];
            const double share = i < gpuCount ? 0.75 : 0.1;
            attach(1000 + i, i % gpuCount, *device.utilPct * share, *device.vramUsedGiB * share, std::nullopt);
          }
        } else {
          for (const auto& gp : readNvmlProcessInfo()) {
            attach(static_cast<int>(gp.pid), gp.gpuIndex, gp.gpuUtilPct,
                   gp.vramUsedGiB > 0 ? std::optional{gp.vramUsedGiB} : std::nullopt, std::nullopt);
          }
#if defined(AI_Z_PLATFORM_LINUX)
          for (const auto& gp : amdProcesses.sample(processes))
            attach(gp.pid, gp.gpuIndex, gp.gpuUtilPct, gp.vramGiB, gp.gttGiB);
#endif
        }
      }

      if (gpuProcessTable) {
        std::erase_if(procRows, [](const auto& row) { return !row.gpuIndex; });
      }
      if (cpuProcessRows || ramProcessRows) {
        const auto cpuCount = std::min(processes.size(), static_cast<std::size_t>(cpuProcessRows));
        cpuProcesses.assign(processes.begin(), processes.begin() + cpuCount);
        if (ramProcessRows) {
          const auto ramCount = std::min(processes.size(), static_cast<std::size_t>(ramProcessRows));
          const auto end = processes.begin() + ramCount;
          std::partial_sort(processes.begin(), end, processes.end(), [](const auto& a, const auto& b) {
            return a.ramBytes == b.ramBytes ? a.pid < b.pid : a.ramBytes > b.ramBytes;
          });
          ramProcesses.assign(processes.begin(), end);
        }
      }

      // Publish telemetry and histories together so rendering sees one sample.
      std::unique_lock stateLock(stateMutex);
      state.tick = uiTick;
      state.latest.cpu = cpu;
      if (cpuCores.empty()) {
        for (auto& core : state.latest.cpuCores) core.busyPct.reset();
      } else {
        state.latest.cpuCores = std::move(cpuCores);
      }
      state.latest.cpuMax = maxCpuCoreUsage(state.latest.cpuCores);
      state.latest.disk = disk;
      state.latest.diskRead = diskRead;
      state.latest.diskWrite = diskWrite;
      state.latest.netRx = netRx;
      state.latest.netTx = netTx;
      state.latest.pcieRx = pcieRx;
      state.latest.pcieTx = pcieTx;
      state.latest.ram = ram;
      state.latest.ramPct = ramPct;
      state.latest.ramText = formatRamText(ram);
      state.latest.cpuTempsC = debugMode ? std::vector<double>{dbgGpuTemp.next()} : metrics::readCpuTemperatures();
      
      state.latest.gpus.clear();
      state.latest.gpus.reserve(gpuTel.size());
      for (std::size_t i = 0; i < gpuTel.size(); ++i) {
        GpuTelemetrySnapshot gs;
        if (gpuTel[i]) {
          state.customGpuCount = gpuCount;
          const auto& gt = *gpuTel[i];
          gs = gt;
          if (debugMode || gt.source == "nvml") gs.memActivityPct = gt.memUtilPct;
          if (!gt.name.empty()) {
            if (state.gpuDeviceNames.size() <= i) state.gpuDeviceNames.resize(i + 1);
            state.gpuDeviceNames[i] = gt.name;
          }
        }
        state.latest.gpus.push_back(std::move(gs));
      }
      if (!state.customGpuCount) state.latest.gpus.clear();  // No device behind the fallback probe slot.
      if (!cfg.inference.enabled) state.latest.inference.clear();
      else if (debugMode) {
        InferenceTelemetry demo;
        demo.id = "demo";
        demo.engine = "llama.cpp";
        demo.model = "Demo 8B";
        demo.pid = 1000;
        demo.address = ":8080";
        demo.source = "simulated";
        demo.generation = 45.0 + 6 * std::sin(uiTick * 0.25);
        demo.prompt = uiTick % 40 < 4 ? 924.8 : 0.0;
        demo.lastGeneration = 46.3;
        demo.lastPrompt = 924.8;
        demo.active = 1;
        demo.queued = uiTick % 40 < 4 ? 2 : 0;
        demo.contextUsed = 9200 + uiTick % 1000;
        demo.contextSize = 32768;
        demo.kvPct = 43 + 12 * std::sin(uiTick * 0.035);
        demo.prefixHitPct = 78.6;
        demo.draftAcceptedPct = 56.3;
        demo.meanFirstMs = 194;
        demo.meanTokenMs = 21.5;
        demo.meanQueueMs = 12;
        demo.meanRequestMs = 5680;
        demo.requests = 82 + uiTick / 40;
        demo.promptTokens = 186142 + (uiTick / 40) * 1200;
        demo.outputTokens = 21034 + uiTick * 23;
        demo.preemptions = 0;
        state.latest.inference = {std::move(demo)};
      }
      updateDashboardHistory(state, cfg);
      state.customCpuProcesses = std::move(cpuProcesses);
      state.customRamProcesses = std::move(ramProcesses);
      
      if (gpuProcessTable) state.customGpuProcesses = std::move(procRows);
      if (showProcesses && state.screen == Screen::Processes)
        updateProcesses(state, std::move(procRows));

      consumeProbe();
      
      const long targetMs = static_cast<long>(cfg.refreshMs);
      stateLock.unlock();
      // Request screen refresh
      screen.PostEvent(ftxui::Event::Custom);
      
      // Frame timing
      auto frameEnd = std::chrono::steady_clock::now();
      auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(frameEnd - frameStart);
      if (elapsed.count() < targetMs) {
        std::this_thread::sleep_for(std::chrono::milliseconds(targetMs - elapsed.count()));
      }
    }
  });

  screen.Loop(component);
  
  // Cleanup
  benchThread.request_stop();
  stopUpdate = true;
  inferenceWorker.request_stop();
  cancelImport.store(true);
  if (viewImport.valid()) viewImport.wait();
  if (updateThread.joinable()) {
    updateThread.join();
  }
  
  gpuSampler.stop();
  bootProbe.stop();
  if (benchThread.joinable()) benchThread.join();
  
  return 0;
}

// Factory function - this replaces makeUi()
std::unique_ptr<Ui> makeUi() {
  return std::make_unique<FtxuiUi>();
}

}  // namespace aiz
