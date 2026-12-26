#include <aiz/tui/tui_core.h>

#include "tui_widgets.h"

#include <aiz/i18n.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <wchar.h>

#if defined(_WIN32)
static int wcwidth_compat(wchar_t ch) {
  if (ch == 0) return 0;
  if (iswcntrl(ch)) return -1;
  return 1;
}
#define wcwidth wcwidth_compat
#endif

namespace aiz {

void Frame::resize(int w, int h) {
  width = std::max(0, w);
  height = std::max(0, h);
  cells.assign(static_cast<std::size_t>(width * height), Cell{});
}

void Frame::clear(Cell fill) {
  std::fill(cells.begin(), cells.end(), fill);
}

Cell& Frame::at(int x, int y) {
  return cells[static_cast<std::size_t>(y * width + x)];
}

const Cell& Frame::at(int x, int y) const {
  return cells[static_cast<std::size_t>(y * width + x)];
}

void drawText(Frame& f, int x, int y, const std::wstring& s, Style style) {
  if (y < 0 || y >= f.height) return;
  int cx = x;
  for (wchar_t ch : s) {
    if (cx < 0) {
      ++cx;
      continue;
    }
    if (cx >= f.width) break;
    auto& c = f.at(cx, y);
    c.ch = ch;
    c.style = static_cast<std::uint16_t>(style);

    int w = 1;
    if (ch != 0 && ch != L' ' && ch != kWideContinuation) {
      const int ww = ::wcwidth(ch);
      if (ww > 0) w = ww;
    }

    // Mark any extra columns covered by this glyph so backends avoid drawing
    // into them (CJK characters are typically width 2).
    for (int i = 1; i < w; ++i) {
      if (cx + i >= f.width) break;
      auto& cc = f.at(cx + i, y);
      cc.ch = kWideContinuation;
      cc.style = static_cast<std::uint16_t>(style);
    }

    cx += w;
  }
}

std::size_t textWidth(std::wstring_view s) {
  std::size_t w = 0;
  for (wchar_t ch : s) {
    if (ch == kWideContinuation) continue;
    int ww = 1;
    if (ch != 0 && ch != L' ') {
      const int wcw = ::wcwidth(ch);
      if (wcw > 0) ww = wcw;
    }
    w += static_cast<std::size_t>(ww);
  }
  return w;
}

std::wstring clipToWidth(std::wstring_view s, std::size_t maxW) {
  std::wstring out;
  out.reserve(s.size());
  std::size_t w = 0;
  for (wchar_t ch : s) {
    if (ch == kWideContinuation) continue;
    int ww = 1;
    if (ch != 0 && ch != L' ') {
      const int wcw = ::wcwidth(ch);
      if (wcw > 0) ww = wcw;
    }
    if (w + static_cast<std::size_t>(ww) > maxW) break;
    out.push_back(ch);
    w += static_cast<std::size_t>(ww);
  }
  return out;
}

bool appendIfFits(std::wstring& line, const std::wstring& part, int width) {
  if (part.empty()) return false;
  const auto next = line.empty() ? part : line + L"   " + part;
  if (static_cast<int>(textWidth(next)) > width) return false;
  line = next;
  return true;
}

std::wstring takeWrappedLine(std::wstring_view& text, int available) {
  auto part = clipToWidth(text, available);
  if (part.empty()) part = text.substr(0, 1);
  if (part.size() < text.size() && text[part.size()] != L' ') {
    const auto space = part.rfind(L' ');
    if (space != part.npos && space > 0) part.resize(space);
  }
  text.remove_prefix(part.size());
  while (text.starts_with(L' ')) text.remove_prefix(1);
  return part;
}


static void openCustomMenu(TuiState& state, const Config& cfg) {
  state.customViewSel = static_cast<int>(selectedCustomView(state, cfg).value_or(0));
  state.customImportDone = false;
  state.customImportError.clear();
  state.promptNotice.reset();
  state.screen = Screen::CustomPicker;
  state.resetCustomScroll();
}

static void openCustomView(TuiState& state, const ViewEntry& entry) {
  state.activeCustomId = entry.id;
  state.metricOffset = 0;
  state.resetCustomScroll();
  state.screen = Screen::Custom;
}

static std::optional<std::size_t> adjacentCustomView(const TuiState& state, std::size_t cursor, bool forward) {
  const auto count = state.customViews.size();
  for (std::size_t i = 0; i < count; ++i) {
    cursor = forward ? (cursor + 1) % count : (cursor + count - 1) % count;
    if (state.customViews[cursor].available()) return cursor;
  }
  return std::nullopt;
}

void applyCommand(TuiState& state, Config& cfg, Command cmd, const Viewport& vp) {
  if (state.editingSettings()) {
    handleSettingsCommand(state, cfg, cmd);
    return;
  }

  const bool monitoring = state.screen == Screen::Timelines || isBarsView(state, cfg);
  if (cmd == Command::CycleGpu && (state.screen == Screen::Overview || state.screen == Screen::Dmon ||
      monitoring || state.screen == Screen::Processes)) {
    const auto count = state.screen == Screen::Processes && state.processes.sampled
        ? state.processes.devices.size() : state.latest.gpus.size();
    if (count < 2) return;
    cycleGpu(state.processes, count);
    if (monitoring) handleMonitoringCommand(state, cfg, cmd, vp);
    if (state.screen == Screen::Overview) state.resetCustomScroll();
    if (state.screen == Screen::Dmon) state.customScroll = state.dmon.rowsBack = 0;
    return;
  }

  if (state.screen == Screen::Processes && handleProcessCommand(state.processes, cmd, vp)) return;

  switch (cmd) {
    case Command::Quit: return;
    case Command::NavHelp:
      state.screen = Screen::Help;
      state.helpScroll = 0;
      state.helpParams = false;
      return;
    case Command::NavHardware: state.screen = Screen::Hardware; return;
    case Command::NavBenchmarks: state.screen = Screen::Benchmarks; return;
    case Command::NavProcesses: state.screen = Screen::Processes; return;
    case Command::ConfigureView:
    case Command::NavConfig:
      if (cmd == Command::ConfigureView && state.screen != Screen::Timelines &&
          state.screen != Screen::Overview && state.screen != Screen::Dmon && state.screen != Screen::Custom) return;
      state.draft = cfg;
      state.settingsFrom = state.screen;
      state.configSel = 0;
      state.settingsSaveFailed = false;
      state.promptNotice.reset();
      state.screen = cmd == Command::NavConfig ? Screen::Config : Screen::ViewSettings;
      return;
    case Command::Back:
      if (state.screen == Screen::Benchmarks && handleBenchCommand(state.benchmarks, cmd)) return;
      if (state.screen == Screen::CustomPreview) state.screen = Screen::CustomPicker;
      else if (state.screen == Screen::Custom && !state.overrideView &&
               !customViewIndex(state, cfg.customView)) openCustomMenu(state, cfg);
      else state.screen = Screen::Overview;
      state.resetCustomScroll();
      return;
    case Command::ChooseCustomView:
      openCustomMenu(state, cfg);
      return;
    case Command::ViewCustom:
      if (state.screen == Screen::CustomPicker) {
        if (!highlightedCustomView(state)) return;
        state.screen = Screen::CustomPreview;
        state.resetCustomScroll();
      } else if (state.screen == Screen::Custom || state.screen == Screen::CustomPreview) {
        openCustomMenu(state, cfg);
      } else if (state.overrideView) {
        state.activeCustomId.clear();
        state.screen = Screen::Custom;
        state.resetCustomScroll();
      } else if (const auto index = customViewIndex(state, cfg.customView)) {
        openCustomView(state, state.customViews[*index]);
      } else {
        openCustomMenu(state, cfg);
      }
      return;
    default: break;
  }

  // Screen-local actions.
  if (state.screen == Screen::Help) {
    handleHelpCommand(state, cmd, vp);
    return;
  }

  if (state.screen == Screen::Hardware) {
    handleHardwareCommand(state, cmd, vp);
    return;
  }

  if (state.screen == Screen::Benchmarks) {
    handleBenchCommand(state.benchmarks, cmd);
    return;
  }

  if (state.screen == Screen::CustomPicker && cmd != Command::ViewOverview && cmd != Command::ViewTimelines &&
      cmd != Command::ViewDmon && cmd != Command::CycleCustomViews) {
    state.promptNotice.reset();
    const int count = static_cast<int>(state.customViews.size());
    if (!count) return;
    const int page = customMenuPageSize(vp);
    if (cmd == Command::Up || cmd == Command::Down ||
        cmd == Command::CustomPageUp || cmd == Command::CustomPageDown) {
      const int delta = cmd == Command::Up ? -1 : cmd == Command::Down ? 1 :
                        cmd == Command::CustomPageUp ? -page : page;
      state.customViewSel = std::clamp(state.customViewSel + delta, 0, count - 1);
    }
    if (cmd == Command::Activate || cmd == Command::Toggle) {
      if (const auto* entry = highlightedCustomView(state)) openCustomView(state, *entry);
    }
    return;
  }

  if (state.screen == Screen::CustomPreview) {
    if (cmd == Command::Activate) {
      if (const auto* entry = highlightedCustomView(state)) openCustomView(state, *entry);
      return;
    }
    if (cmd == Command::Left || cmd == Command::Right || cmd == Command::CycleCustomViews) {
      if (const auto next = adjacentCustomView(state, static_cast<std::size_t>(state.customViewSel),
                                               cmd != Command::Left)) {
        state.customViewSel = static_cast<int>(*next);
        state.resetCustomScroll();
      }
      return;
    }
    if (monitoring && cmd == Command::CustomPageUp) cmd = Command::CpuBarsPageUp;
    if (monitoring && cmd == Command::CustomPageDown) cmd = Command::CpuBarsPageDown;
  }
  if (!monitoring && isCustomDashboard(state.screen) && (cmd == Command::Up || cmd == Command::Down ||
      cmd == Command::Left || cmd == Command::Right ||
      cmd == Command::CustomPageUp || cmd == Command::CustomPageDown)) {
    scrollCustomView(state, cfg, cmd, vp);
    return;
  }

  if (state.screen == Screen::Timelines || isCustomDashboard(state.screen) || state.screen == Screen::CustomPicker) {
    if (cmd == Command::CycleCustomViews) {
      auto next = selectedCustomView(state, cfg);
      if (state.screen == Screen::Custom && next && (!state.overrideView || !state.activeCustomId.empty()))
        next = adjacentCustomView(state, *next, true);
      if (next) openCustomView(state, state.customViews[*next]);
      return;
    }
    if (cmd == Command::ViewOverview || cmd == Command::ViewDmon) {
      state.screen = cmd == Command::ViewOverview ? Screen::Overview : Screen::Dmon;
      state.resetCustomScroll();
      return;
    }
    if (cmd == Command::ViewTimelines) {
      state.screen = Screen::Timelines;
      state.metricOffset = 0;
      return;
    }
    if (monitoring) handleMonitoringCommand(state, cfg, cmd, vp);
    return;
  }
}

std::string pcieLinkText(const GpuTelemetrySnapshot& gpu) {
  if (!gpu.pcieLinkGen || !gpu.pcieLinkWidth) return {};
  return "Gen" + std::to_string(*gpu.pcieLinkGen) + " x" + std::to_string(*gpu.pcieLinkWidth);
}

// Use the same colors for a metric in built-in and user-authored layouts.
Style metricAccent(const Config& cfg, ViewMetric metric) {
  if (cfg.colorTheme == ColorTheme::Classic) return Style::Default;
  switch (metric) {
    case ViewMetric::CpuUsage:
    case ViewMetric::CpuCoreUsage:
    case ViewMetric::CpuCoreId:
    case ViewMetric::CpuName: return Style::Cpu;
    case ViewMetric::CpuHottestCore:
    case ViewMetric::CpuTemperature:
    case ViewMetric::GpuPower:
    case ViewMetric::GpuPowerLimit:
    case ViewMetric::GpuTemperature:
    case ViewMetric::GpuHotspot:
    case ViewMetric::GpuMemTemp: return Style::Thermal;
    case ViewMetric::RamUsage:
    case ViewMetric::RamSummary:
    case ViewMetric::GpuVramUsage:
    case ViewMetric::GpuVramUsed:
    case ViewMetric::GpuVramTotal:
    case ViewMetric::GpuGttUsed:
    case ViewMetric::GpuGttTotal:
    case ViewMetric::GpuMemoryActivity:
    case ViewMetric::GpuMemoryClock: return Style::Memory;
    case ViewMetric::DiskRead:
    case ViewMetric::NetworkRx:
    case ViewMetric::GpuPcieRx:
    case ViewMetric::GpuPcieTotal: return Style::Incoming;
    case ViewMetric::DiskWrite:
    case ViewMetric::NetworkTx:
    case ViewMetric::GpuPcieTx: return Style::Outgoing;
    case ViewMetric::LlmEngine:
    case ViewMetric::LlmModel:
    case ViewMetric::LlmSource:
    case ViewMetric::LlmGeneration:
    case ViewMetric::LlmPrompt:
    case ViewMetric::LlmLastGeneration:
    case ViewMetric::LlmLastPrompt:
    case ViewMetric::LlmActive:
    case ViewMetric::LlmQueued:
    case ViewMetric::LlmKv:
    case ViewMetric::LlmTtft:
    case ViewMetric::LlmContextUsed:
    case ViewMetric::LlmContextSize: return Style::Inference;
    default: return Style::Gpu;
  }
}

Style metricNameStyle(const Config& cfg) {
  switch (cfg.metricNameColor) {
    case MetricNameColor::White:
      return Style::Default;
    case MetricNameColor::Green:
      return Style::Value;
    case MetricNameColor::Yellow:
      return Style::Hot;
    case MetricNameColor::Cyan:
    default:
      return Style::Section;
  }
}

void drawScrollingBars(
    Frame& out,
    int topY,
    int leftX,
    int height,
    int width,
    const Timeline& tl,
    double maxV,
    int sampleWindow,
    TimelineAgg agg,
    TimelineGraphStyle graphStyle,
    Style accent,
    bool preserveGaps) {
  if (height <= 0 || width <= 0) return;

  auto vals = tl.values();
  const auto window = static_cast<std::size_t>(std::max(sampleWindow, 1));
  if (vals.size() > window) vals.erase(vals.begin(), vals.end() - static_cast<std::ptrdiff_t>(window));
  const int colsToDraw = width;
  const int available = static_cast<int>(vals.size());

  // Clear region.
  for (int r = 0; r < height; ++r) {
    const int y = topY + r;
    if (y < 0 || y >= out.height) continue;
    for (int x = 0; x < colsToDraw; ++x) {
      const int xx = leftX + x;
      if (xx < 0 || xx >= out.width) continue;
      auto& c = out.at(xx, y);
      c.ch = L' ';
      c.style = static_cast<std::uint16_t>(Style::Default);
    }
  }

  if (available <= 0 || maxV <= 0.0) return;

  const double gap = preserveGaps ? std::numeric_limits<double>::quiet_NaN() : 0.0;
  // Helper to compute value for a column, handling bucketing and aggregation.
  auto computeColumnValue = [&](int col, int cols, int totalSamples) -> double {
    const int missing = totalSamples - available;
    const bool needsBucketing = totalSamples > cols;

    if (!needsBucketing) {
      // 1:1 mapping for the most recent samples, right-aligned.
      const int count = std::min(cols, available);
      const int xOffset = cols - count;
      const int idx = col - xOffset;
      if (idx < 0 || idx >= available) return gap;
      const int sampleIdx = std::max(0, available - count) + idx;
      if (sampleIdx < 0 || sampleIdx >= available) return gap;
      double v = vals[static_cast<std::size_t>(sampleIdx)];
      if (!std::isfinite(v)) return gap;
      return std::clamp(v, 0.0, maxV);
    }

    const int start = static_cast<int>((static_cast<long long>(col) * totalSamples) / cols);
    const int end = static_cast<int>((static_cast<long long>(col + 1) * totalSamples) / cols);
    if (start >= end) return gap;

    int dataStart = start - missing;
    int dataEnd = end - missing;
    if (dataEnd <= 0 || dataStart >= available) return gap;
    dataStart = std::max(0, dataStart);
    dataEnd = std::min(available, dataEnd);
    if (dataStart >= dataEnd) return gap;

    double v = 0.0;
    if (agg == TimelineAgg::Avg) {
      double sum = 0.0;
      int n = 0;
      for (int j = dataStart; j < dataEnd; ++j) {
        double s = vals[static_cast<std::size_t>(j)];
        if (!std::isfinite(s)) continue;
        sum += s;
        ++n;
      }
      v = (n > 0) ? (sum / static_cast<double>(n)) : gap;
    } else {
      double maxBucket = -std::numeric_limits<double>::infinity();
      for (int j = dataStart; j < dataEnd; ++j) {
        double s = vals[static_cast<std::size_t>(j)];
        if (!std::isfinite(s)) continue;
        maxBucket = std::max(maxBucket, s);
      }
      if (!std::isfinite(maxBucket)) maxBucket = gap;
      v = maxBucket;
    }
    if (!std::isfinite(v)) return gap;
    return std::clamp(v, 0.0, maxV);
  };

  const int cols = colsToDraw;
  const int totalSamples = std::max(available, std::max(sampleWindow, width));
  const auto drawBaseline = [&](int x, double value) {
    const int y = topY + height - 1;
    if (preserveGaps && value >= 0.0 && y >= 0 && y < out.height) {
      out.at(x, y) = Cell{L'\u00B7', static_cast<std::uint16_t>(Style::Section)};
    }
  };

  if (graphStyle == TimelineGraphStyle::Braille) {
    // Braille characters give 2x4 resolution per cell (2 columns × 4 rows of dots).
    // Each cell represents 2 horizontal samples and 4 vertical dots.
    // Unicode braille: 0x2800 + dot pattern bits.
    // Dot numbering: 
    //   1 4
    //   2 5
    //   3 6
    //   7 8
    // Bits: 1=0x01, 2=0x02, 3=0x04, 4=0x08, 5=0x10, 6=0x20, 7=0x40, 8=0x80

    // We use 1 sample per column (not 2) for simplicity and better time resolution.
    // Each cell height represents 4 vertical dots.
    const int dotsPerCellV = 4;
    const int totalDotsV = height * dotsPerCellV;

    for (int i = 0; i < cols; ++i) {
      const int x = leftX + i;
      if (x < 0 || x >= out.width) continue;

      double v = computeColumnValue(i, cols, totalSamples);
      if (!std::isfinite(v)) continue;
      const int dotHeight = static_cast<int>(std::round((v / maxV) * static_cast<double>(totalDotsV)));
      const int clampedDotH = std::clamp(dotHeight, preserveGaps && v > 0 ? 1 : 0, totalDotsV);
      if (clampedDotH == 0) drawBaseline(x, v);

      // Fill from bottom up.
      for (int cellY = 0; cellY < height; ++cellY) {
        const int y = topY + (height - 1 - cellY);
        if (y < 0 || y >= out.height) continue;

        // Calculate which dots in this cell should be lit.
        const int cellDotStart = cellY * dotsPerCellV;  // bottom dot index of this cell

        wchar_t pattern = 0x2800;  // empty braille
        // Dot bits: row 0 (bottom) = bits 7,8; row 1 = bits 3,6; row 2 = bits 2,5; row 3 (top) = bits 1,4
        // But we're using single-column, so only left dots: 1,2,3,7 (bits 0x01, 0x02, 0x04, 0x40)
        const int dotBits[4] = {0x40, 0x04, 0x02, 0x01};  // from bottom to top

        for (int d = 0; d < dotsPerCellV; ++d) {
          const int dotIdx = cellDotStart + d;
          if (dotIdx < clampedDotH) {
            pattern |= static_cast<wchar_t>(dotBits[d]);
          }
        }

        if (pattern != 0x2800) {
          auto& c = out.at(x, y);
          c.ch = pattern;
          c.style = static_cast<std::uint16_t>(accent == Style::Default ? Style::Value : accent);
        }
      }
    }
    return;
  }

  if (graphStyle == TimelineGraphStyle::Smooth) {
    // Use half-block characters for 2x vertical resolution.
    // ▀ (0x2580) = upper half, ▄ (0x2584) = lower half, █ (0x2588) = full block
    const int halfRows = height * 2;  // 2 half-rows per cell

    for (int i = 0; i < cols; ++i) {
      const int x = leftX + i;
      if (x < 0 || x >= out.width) continue;

      double v = computeColumnValue(i, cols, totalSamples);
      if (!std::isfinite(v)) continue;
      const int halfH = static_cast<int>(std::round((v / maxV) * static_cast<double>(halfRows)));
      const int clampedHalfH = std::clamp(halfH, preserveGaps && v > 0 ? 1 : 0, halfRows);
      if (clampedHalfH == 0) drawBaseline(x, v);

      // Fill from bottom up in half-cell increments.
      int remainingHalves = clampedHalfH;
      for (int cellY = 0; cellY < height && remainingHalves > 0; ++cellY) {
        const int y = topY + (height - 1 - cellY);
        if (y < 0 || y >= out.height) continue;

        auto& c = out.at(x, y);
        if (remainingHalves >= 2) {
          c.ch = 0x2588;  // full block █
          remainingHalves -= 2;
        } else {
          c.ch = 0x2584;  // lower half ▄
          remainingHalves -= 1;
        }
        c.style = static_cast<std::uint16_t>(accent);
      }
    }
    return;
  }

  // Default: Block style (original implementation)
  for (int i = 0; i < cols; ++i) {
    const int x = leftX + i;
    if (x < 0 || x >= out.width) continue;

    double v = computeColumnValue(i, cols, totalSamples);
    if (!std::isfinite(v)) continue;
    const int barH = static_cast<int>(std::round((v / maxV) * static_cast<double>(height)));
    const int clampedH = std::clamp(barH, preserveGaps && v > 0 ? 1 : 0, height);
    if (clampedH == 0) drawBaseline(x, v);

    for (int r = 0; r < clampedH; ++r) {
      const int y = topY + (height - 1 - r);
      if (y < 0 || y >= out.height) continue;
      auto& c = out.at(x, y);
      c.ch = 0x2593;  // dark shade block
      c.style = static_cast<std::uint16_t>(accent);
    }
  }
}

void drawHorizontalBarNoClear(Frame& out, int y, int leftX, int width, double value, double maxV, Style accent, bool segmented) {
  if (width <= 0) return;
  if (y < 0 || y >= out.height) return;
  if (!std::isfinite(value) || maxV <= 0.0) return;

  double v = std::clamp(value, 0.0, maxV);
  const int filled = std::clamp(static_cast<int>(std::round((v / maxV) * static_cast<double>(width))), 0, width);

  for (int x = 0; x < filled; ++x) {
    const int xx = leftX + x;
    if (xx < 0 || xx >= out.width) continue;
    auto& c = out.at(xx, y);
    c.ch = segmented ? L'\u258C' : L'\u2588';
    c.style = static_cast<std::uint16_t>(accent);
  }
}

// Draw shortcuts from the right and return the space left for the title.
static int renderViewActions(Frame& out, const TuiState& state, bool bars) {
  using i18n::MsgId;
  using i18n::tr;
  const bool custom = state.screen == Screen::Custom;
  const bool selector = (!custom || bars) && state.latest.gpus.size() > 1;
  const bool compact = out.width < (custom || selector ? 62 : 40);
  const bool keysOnly = out.width < (custom ? 24 : 10);
  int right = out.width;
  const auto action = [&](wchar_t key, MsgId label) {
    std::wstring text(1, key);
    if (!keysOnly) text += L" " + std::wstring(tr(label)) + L" ";
    if (right > 1) text = L" " + text;
    right = std::max(0, right - static_cast<int>(textWidth(text)));
    drawText(out, right, 0, text, Style::FooterBlock);
  };
  if (!selector || out.width >= 25) action(L'V', compact ? MsgId::Edit : MsgId::ConfigureView);
  if (selector) {
    const auto index = state.selectedGpu();
    const auto device = index ? L"GPU " + std::to_wstring(*index) : std::wstring(tr(MsgId::ProcAll)) + L" GPUs";
    const auto text = L" [Tab] " + device + L" ";
    right = std::max(0, right - static_cast<int>(textWidth(text)));
    drawText(out, right, 0, text, Style::FooterActive);
  }
  const auto valid = [](const ViewEntry& view) { return view.available(); };
  if (custom && right > (selector ? 20 : 1) && ((state.overrideView && state.activeCustomId.empty()) ||
      std::count_if(state.customViews.begin(), state.customViews.end(), valid) > 1)) {
    --right;
    action(L'5', compact ? MsgId::CycleShort : MsgId::CycleViews);
  }
  return right;
}

void renderDashboard(Frame& out, const TuiState& state, const Config& cfg) {
  const bool actions = !state.editingSettings() && state.screen != Screen::CustomPreview;
  const bool bars = isBarsView(state, cfg);
  const int width = actions ? renderViewActions(out, state, bars) : out.width;
  if (state.dashboard() == Screen::Timelines || bars) renderMonitoring(out, width, state, cfg);
  else renderCustomView(out, state, cfg, width);
}

static void renderFooter(Frame& out, const TuiState& state) {
  using i18n::MsgId;
  using i18n::tr;
  const int y = out.height - 1;
  int x = 0;
  const auto item = [&](std::wstring_view key, std::wstring_view label, bool active = false) {
    const int end = x + static_cast<int>(textWidth(key) + textWidth(label));
    if (end > out.width) return;
    drawText(out, x, y, std::wstring(key), Style::Default);
    drawText(out, x + static_cast<int>(textWidth(key)), y, std::wstring(label),
             active ? Style::FooterActive : Style::FooterBlock);
    x = end + 1;
  };
  if (out.width < 45) {
    drawText(out, 0, y, L"ESC 1 2 3 4 F4 F5", Style::FooterBlock);
    return;
  }
  const bool shortNames = out.width < 65;
  item(L"1", tr(shortNames ? MsgId::OverviewShort : MsgId::Overview), state.screen == Screen::Overview);
  item(L"2", tr(MsgId::FooterViewTimelines), state.screen == Screen::Timelines);
  item(L"3", L"DMON", state.screen == Screen::Dmon);
  item(L"4", tr(MsgId::FooterViewCustom), state.screen == Screen::Custom || state.screen == Screen::CustomPicker);
  item(L"F5", tr(MsgId::ScreenProcessesTitle), state.screen == Screen::Processes);
  item(L"F4", tr(MsgId::ConfigTitle));
  item(L"F1", tr(MsgId::ScreenHelpTitle), state.screen == Screen::Help);
  item(L"F2", tr(out.width < 98 ? MsgId::HardwareShort : MsgId::ScreenHardwareTitle));
  item(L"F3", tr(out.width < 98 ? MsgId::BenchShort : MsgId::ScreenBenchmarksTitle));
  item(L"F10", tr(MsgId::Quit));
}

void renderFrame(Frame& out, const Viewport& vp, const TuiState& state, const Config& cfg, bool /*debugMode*/) {
  out.resize(vp.width, vp.height);
  out.clear(Cell{L' ', static_cast<std::uint16_t>(Style::Default)});
  if (out.width <= 0 || out.height <= 0) return;

  switch (state.screen) {
    case Screen::Hardware: renderHardware(out, state); return;
    case Screen::Benchmarks: renderBenchmarks(out, state.benchmarks); return;
    case Screen::ViewSettings:
    case Screen::Config: renderSettings(out, state); return;
    case Screen::CustomPicker: renderCustomViewPicker(out, state, cfg); break;
    case Screen::Help: renderHelp(out, state); return;
    case Screen::Processes: renderProcesses(out, state.processes, cfg); return;
    default: renderDashboard(out, state, cfg); break;
  }
  if (out.height >= 2) renderFooter(out, state);
}

}  // namespace aiz
