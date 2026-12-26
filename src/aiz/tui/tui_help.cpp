#include "tui_widgets.h"

#include "../cli_help.h"
#include <aiz/version.h>

#include <algorithm>
#include <initializer_list>

namespace aiz {
namespace {

// At 80 columns, leave room for both labeled URLs and the full --agent syntax.
constexpr int kMinPageWidth = 35;
constexpr int kMinParamWidth = 42;
constexpr int kMinGap = 3;

struct Run {
  int x, y;
  std::wstring text;
  Style style;
};

// Measure and paint the same wrapped rows so scrolling also works after a resize.
struct Column {
  explicit Column(int width) : width(width) {}

  int width;
  int height = 0;
  std::vector<Run> runs;

  void heading(std::wstring title, bool spaceAbove = true) {
    if (height && spaceAbove) ++height;
    const int gap = width - static_cast<int>(textWidth(title)) - 1;
    if (gap > 0) title += L" " + std::wstring(gap, L'─');
    runs.push_back({0, height++, clipToWidth(title, width), Style::Section});
  }

  void wrap(std::wstring_view text, Style style) {
    while (!text.empty()) runs.push_back({0, height++, takeWrappedLine(text, width), style});
  }

  void info(const std::wstring& label, std::wstring_view value) {
    const int offset = width >= kMinPageWidth ? 7 : 5;
    if (width <= offset) {
      wrap(label, Style::Section);
      wrap(value, Style::Default);
      return;
    }
    runs.push_back({0, height, label, Style::Section});
    while (!value.empty()) runs.push_back({offset, height++, takeWrappedLine(value, width - offset), Style::Default});
  }

  void link(const std::wstring& label, const std::wstring& url) {
    const int offset = width >= kMinPageWidth ? 7 : 0;
    if (offset) runs.push_back({0, height, label, Style::Hot});
    // Never make a truncated URL a clickable destination.
    const bool fits = offset + static_cast<int>(url.size()) <= width;
    runs.push_back({offset, height++, clipToWidth(url, width - offset), fits ? Style::Link : Style::Default});
  }

  // The first word of each shortcut is its key. Keep the key and action together.
  void keys(int tab, std::initializer_list<std::wstring_view> shortcuts) {
    int x = 0;
    for (const auto shortcut : shortcuts) {
      const int size = static_cast<int>(textWidth(shortcut));
      if (x && x + size > width) {
        ++height;
        x = 0;
      }
      if (size > width) {
        wrap(shortcut, Style::Default);
        continue;
      }
      const auto space = shortcut.find(L' ');
      const auto key = shortcut.substr(0, space);
      runs.push_back({x, height, std::wstring(key), Style::Hot});
      runs.push_back({x + static_cast<int>(textWidth(key)), height, std::wstring(shortcut.substr(key.size())), Style::Default});
      x = std::max(tab, x + size + 2);
    }
    if (x) ++height;
  }

  void addPages() {
    wrap(wideText("AI-Z " AIZ_VERSION), Style::Header);
    wrap(L"Monitor CPU, GPU and NPU activity.", Style::Default);
    wrap(L"Run AI and memory benchmarks.", Style::Default);
    ++height;
    info(L"GPUs", L"NVIDIA, AMD and Intel");
    info(L"UI", L"English, Simplified Chinese");
    ++height;
    link(L"Docs", L"https://www.ai-z.org/docs/");
    link(L"GitHub", L"https://github.com/ai-z/ai-z");

    heading(L"Pages:");
    keys(20, {L"1 System Overview", L"2 Timelines"});
    keys(20, {L"3 DMON", L"4 Custom"});
    keys(20, {L"Enter Open view", L"I Import"});
    keys(0, {L"5 Cycle views", L"6 LLM", L"Tab GPU/all"});
    keys(0, {L"V Edit view", L"S Save", L"Esc Cancel"});
    heading(L"Timelines & H. Bars (Custom)");
    keys(14, {L"↑↓ Device", L"Enter Fold / expand"});
    keys(0, {L"←→ Fold or inspect while paused"});
    if (width >= 58)
      keys(0, {L"T Activity/Saved/Inference/Training/Thermal", L"+/- Poll rate"});
    else
      keys(0, {L"T Cycle presets", L"+/- Poll rate"});
    keys(0, {L"Space Pause", L"[] Zoom", L"0 Reset"});
    keys(14, {L"M CPU mode", L"PgUp/PgDn CPU pages"});
    heading(L"DMON");
    keys(14, {L"←→ Columns", L"↑↓ History", L"PgUp/PgDn Page"});
    heading(L"LLM");
    keys(0, {L"←→ Server", L"Space Pause", L"V Sources"});
    heading(L"Tools");
    keys(16, {L"F2 Hardware", L"D Details/summary"});
    keys(16, {L"Space Fold", L"R Refresh"});
    keys(16, {L"F3 Benchmarks", L"1 Run all", L"2 HTML"});
    keys(16, {L"F4 Config", L"P Copy AI prompt"});
    heading(L"F5 / P  Processes");
    keys(16, {L"G GPU only", L"Tab Select GPU"});
    keys(16, {L"/ Search", L"1-5 Sort"});
    keys(16, {L"Enter Details", L"P Pin", L"Space Pause"});
  }

  void param(const cli::Param& item) {
    const int offset = std::max(22, static_cast<int>(item.syntax.size()) + 2);
    if (offset + static_cast<int>(item.hint.size()) > width) {
      auto syntax = wideText(item.syntax);
      if (static_cast<int>(syntax.size()) > width) std::replace(syntax.begin(), syntax.end(), L'|', L' ');
      wrap(syntax, Style::Hot);
      // The --agent choices already fill a line in a standard 80-column window.
      if (width < kMinParamWidth) wrap(wideText(item.hint), Style::Default);
      return;
    }
    runs.push_back({0, height, wideText(item.syntax), Style::Hot});
    const auto text = offset + static_cast<int>(item.description.size()) <= width ? item.description : item.hint;
    runs.push_back({offset, height++, wideText(text), Style::Default});
  }

  void addParams() {
    heading(L"Params:");
    for (const auto& item : cli::params) param(item);
    for (const auto& item : cli::reports) param(item);
    heading(L"Windows diagnostics:", false);
    for (const auto& item : cli::windowsDiagnostics) param(item);
  }
};

struct HelpLayout {
  int span;
  bool split;
  int left, gap, room;
  Column pages, params;
  int limit, first;

  HelpLayout(const Viewport& vp, const TuiState& state)
      : span(std::clamp(vp.width, 1, 140)), split(span >= kMinPageWidth + kMinGap + kMinParamWidth),
        left((vp.width - span) / 2), gap(split ? std::min(8, span - kMinPageWidth - kMinParamWidth) : 0),
        room(std::max(0, vp.height - 2)),
        pages{split ? std::min((span - gap) / 2, span - gap - kMinParamWidth) : span},
        params{split ? span - gap - pages.width : span} {
    if (split || !state.helpParams) pages.addPages();
    if (split || state.helpParams) params.addParams();
    limit = std::max(0, std::max(pages.height, params.height) - room);
    first = std::clamp(state.helpScroll, 0, limit);
  }

  int paramsX() const { return split ? left + pages.width + gap : left; }
};

}  // namespace

void handleHelpCommand(TuiState& state, Command cmd, const Viewport& vp) {
  const HelpLayout layout(vp, state);
  if (!layout.split && cmd == Command::NextSection) {
    state.helpParams = !state.helpParams;
    state.helpScroll = 0;
    return;
  }
  const int step = cmd == Command::HelpPageUp ? -layout.room : cmd == Command::HelpPageDown ? layout.room :
                   cmd == Command::Up ? -1 : cmd == Command::Down ? 1 : 0;
  state.helpScroll = std::clamp(layout.first + step, 0, layout.limit);
}

void renderHelp(Frame& out, const TuiState& state) {
  const HelpLayout layout({out.width, out.height}, state);
  const auto draw = [&](const Column& column, int x) {
    // A column that already fits stays in place while the other column scrolls.
    const int first = std::min(layout.first, std::max(0, column.height - layout.room));
    for (const auto& run : column.runs) {
      const int row = run.y - first;
      if (row >= 0 && row < layout.room) drawText(out, x + run.x, row, run.text, run.style);
    }
  };
  draw(layout.pages, layout.left);
  draw(layout.params, layout.paramsX());
  std::wstring keys = L"Esc: back";
  if (!layout.split) keys += state.helpParams ? L"  Tab Pages" : L"  Tab Params";
  appendIfFits(keys, L"Q Quit", layout.span);
  if (layout.limit && layout.room) {
    if (!appendIfFits(keys, L"↑↓ PgUp/PgDn Scroll", layout.span))
      appendIfFits(keys, L"↑↓", layout.span);
    const auto range = std::to_wstring(layout.first + 1) + L"-" + std::to_wstring(layout.first + layout.room) +
                       L"/" + std::to_wstring(layout.limit + layout.room);
    appendIfFits(keys, range, layout.span);
  }
  drawText(out, layout.left, out.height - 1, keys, Style::FooterKey);
}

}  // namespace aiz
