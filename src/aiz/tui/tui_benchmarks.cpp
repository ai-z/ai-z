#include "tui_widgets.h"
#include "../bench/benchmark_metric.h"

#include <aiz/i18n.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace aiz {
namespace {
using i18n::MsgId;
using i18n::tr;

std::wstring label(MsgId id) { return std::wstring(tr(id)); }

std::wstring categoryName(BenchCategory category) {
  switch (category) {
    case BenchCategory::Basic: return label(MsgId::BenchBasic);
    case BenchCategory::Inference: return label(MsgId::BenchInference);
    case BenchCategory::Memory: return label(MsgId::BenchMemoryScaling);
  }
  return {};
}

// Navigation and rendering share the same visible rows. A PCIe row paints
// two lines but has a single cursor and a single benchmark per backend.
struct Row {
  int device;
  std::vector<int> cells;  // Test indices in column order. Empty for a device header.

  bool contains(BenchCursor cursor) const {
    if (device != cursor.device) return false;
    if (cells.empty()) return cursor.test < 0;
    return std::find(cells.begin(), cells.end(), cursor.test) != cells.end();
  }
};

// Reference one visible test per backend so versions stay local to this GPU.
using Columns = std::vector<const BenchSpec*>;

struct Table {
  std::vector<Row> rows;
  std::vector<Columns> columns;
  int available = 0;
  int hidden = 0;
  bool emulated = false;

  explicit Table(const BenchmarkView& view) : columns(view.devices.size()) {
    for (int d = 0; d < static_cast<int>(view.devices.size()); ++d) {
      const auto& device = view.devices[d];
      if (device.category != view.category) continue;
      auto& apis = columns[d];
      for (const auto& test : device.tests) {
        if (test.result && test.result->emulated) emulated = true;
        if (test.available) ++available;
        else if (!view.details) {
          ++hidden;
          continue;
        }
        if (std::ranges::find(apis, test.spec.backend, &BenchSpec::backend) == apis.end())
          apis.push_back(&test.spec);
      }
      if (apis.empty()) continue;
      rows.push_back({d, {}});
      if (device.collapsed) continue;

      const auto& tests = device.tests;
      const auto firstRow = rows.size();
      for (int i = 0; i < static_cast<int>(tests.size()); ++i) {
        const auto& test = tests[i];
        if (!view.details && !test.available) continue;
        if (rows.back().cells.empty() || tests[rows.back().cells.front()].spec.metric != test.spec.metric)
          rows.push_back({d, {}});
        rows.back().cells.push_back(i);
      }
      // A device's first available test can differ by API.
      auto column = [&](int i) { return std::ranges::find(apis, tests[i].spec.backend, &BenchSpec::backend); };
      for (auto i = firstRow; i < rows.size(); ++i) {
        auto& cells = rows[i].cells;
        std::sort(cells.begin(), cells.end(), [&](int a, int b) { return column(a) < column(b); });
      }
    }
  }

  int find(BenchCursor cursor) const {
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
      if (rows[i].contains(cursor)) return i;
    }
    return -1;
  }
};

struct Measurement {
  std::wstring name;
  std::wstring unit;
  double divisor = 1;
};

Measurement measurement(BenchMetric metric, bool tx, bool narrow) {
  const auto descriptor = bench::describe(metric);
  auto name = wideText(descriptor.name);
  if (descriptor.bidirectional() && descriptor.bytes)
    name += narrow ? (tx ? L" ↓" : L" ↑") : (tx ? L" download" : L" upload");
  else if (descriptor.bidirectional()) name = tx ? L"GPU to host" : L"Host to GPU";
  else if (narrow && metric == BenchMetric::PrefillProjection) name = L"Prefill 128";
  else if (narrow && metric == BenchMetric::DecodeProjection) name = L"Decode 1";
  else if (metric == BenchMetric::Memory) name = narrow ? L"Memory" : label(MsgId::BenchMemory);
  else if (metric == BenchMetric::MatMul) name = narrow ? L"MatMul" : label(MsgId::BenchMatMul);
  else if (narrow && name.starts_with(L"VRAM ")) name.resize(6);
  else if (narrow && name.ends_with(L" GEMM")) name.replace(name.size() - 4, 4, L"\u00d7");

  // Keep the established terminal scale for FP64 and CPU MatMul.
  const bool scale = descriptor.category == BenchCategory::Basic && !descriptor.memory() &&
                     metric != BenchMetric::Fp64 && metric != BenchMetric::MatMul;
  auto unit = wideText(descriptor.unit());
  if (scale) unit.front() = L'T';
  return {name, unit, scale ? 1000.0 : 1.0};
}

std::wstring valueText(const BenchEntry& test, double divisor, bool tx) {
  if (!test.available) return L"n/a";
  if (!test.result) return L"\u00b7";
  const auto& result = *test.result;
  if (!result.ok) return label(MsgId::BenchFailed);
  const auto rate = tx ? result.txGBps : result.rate;
  if (!rate || !std::isfinite(*rate)) return L"\u2014";
  const double value = *rate / divisor;
  std::wostringstream out;
  if (value > 0 && value < 0.005) out << L"<0.01";
  else out << std::fixed << std::setprecision(2) << value;
  if (result.emulated) out << L"*";
  return out.str();
}

void right(Frame& out, int end, int y, int width, std::wstring_view text, Style style) {
  const auto clipped = clipToWidth(text, std::max(0, width));
  drawText(out, end - static_cast<int>(textWidth(clipped)), y, clipped, style);
}

void drawDevice(Frame& out, int y, const BenchDevice& device, bool focused) {
  int completed = 0, total = 0;
  for (const auto& test : device.tests) {
    if (test.available) ++total;
    if (test.result) ++completed;
  }
  const auto count = total ? std::to_wstring(completed) + L"/" + std::to_wstring(total)
                           : label(MsgId::BenchUnavailable);
  const int end = out.width - 1;
  const int countX = end - static_cast<int>(textWidth(count));
  const auto title = (device.collapsed ? L"\u25b8 " : L"\u25be ") + wideText(device.label) +
                     (device.name.empty() ? L"" : L"  " + wideText(device.name));
  const auto visible = clipToWidth(title, std::max(1, countX - 3));
  drawText(out, 1, y, visible, focused ? Style::FooterBlock : Style::Section);
  const int x = 2 + static_cast<int>(textWidth(visible));
  if (countX > x) {
    drawText(out, x, y, std::wstring(countX - x - 1, L'\u2500'), Style::Muted);
    drawText(out, countX, y, count, total && completed == total ? Style::Value : Style::Muted);
  }
}

struct Grid {
  static constexpr int minColumnWidth = 9;
  static constexpr int wideThreshold = 60;
  static constexpr int unitWidth = 7;
  static constexpr int wideUnitX = 23;
  bool narrow;
  int unitX, start, count, end, width;

  static int minWidth(const Columns& apis) {
    return wideUnitX + unitWidth + minColumnWidth * static_cast<int>(apis.size()) + 1;
  }

  Grid(int columns, const Columns& apis)
      : narrow(columns < wideThreshold), unitX(columns < 30 ? 10 : narrow ? 12 : wideUnitX), start(unitX + unitWidth),
        count(static_cast<int>(apis.size())), end(std::min(columns - 1, start + 18 * count)),
        width((end - start) / count) {}

  bool compact() const { return width < minColumnWidth; }
  bool splitVersions(const Columns& apis) const {
    return std::ranges::any_of(apis, [&](const auto* api) {
      return !api->version.empty() && int(api->backend.size() + 1 + api->version.size()) >= width;
    });
  }
  int edge(int column) const { return end - width * (count - 1 - column); }
};

enum class LineKind { Main, Headings, Versions, Tx };

void drawRow(Frame& out, int y, const BenchmarkView& view, const Table& table, const Row& row,
             BenchCursor focus, LineKind kind) {
  const auto& device = view.devices[row.device];
  const auto& apis = table.columns[row.device];
  const Grid grid(out.width, apis);
  const bool focused = row.contains(focus);
  if (kind == LineKind::Headings || kind == LineKind::Versions) {
    const bool versions = kind == LineKind::Versions;
    const bool split = grid.splitVersions(apis);
    if (!versions) {
      drawText(out, 3, y, label(MsgId::BenchMetric), Style::Muted);
      drawText(out, grid.unitX, y, label(MsgId::BenchUnit), Style::Muted);
    }
    for (int i = 0; i < grid.count; ++i) {
      const auto& api = *apis[i];
      auto text = wideText(versions ? api.version : api.backend);
      if (!split && !api.version.empty()) text += L" " + wideText(api.version);
      if (versions && textWidth(text) >= static_cast<std::size_t>(grid.width)) continue;
      right(out, grid.edge(i), y, grid.width - 1, text, versions ? Style::Muted : Style::Section);
    }
    return;
  }
  if (row.cells.empty()) return drawDevice(out, y, device, focused);

  const auto& tests = device.tests;
  const bool tx = kind == LineKind::Tx;
  const auto metric = measurement(tests[row.cells.front()].spec.metric, tx, grid.narrow);
  if (focused && !tx) drawText(out, 1, y, L">", Style::Hot);
  drawText(out, 3, y, metric.name, focused ? Style::Hot : Style::Default);
  if (out.width >= 26) drawText(out, grid.unitX, y, metric.unit, Style::Muted);

  auto cell = [&](int i, int edge, int size) {
    const auto& test = tests[i];
    const bool selected = focused && i == focus.test;
    const bool running = view.active == BenchCursor{row.device, i};
    std::wstring value = running ? L"..." : valueText(test, metric.divisor, tx);
    Style style = !test.result ? Style::Muted : test.result->ok ? Style::Value : Style::Warning;
    if (selected) {
      style = running ? Style::Hot : Style::FooterBlock;
      if (textWidth(value) < static_cast<std::size_t>(size))
        value.insert(0, std::min<int>(size - static_cast<int>(textWidth(value)), 2), L' ');
    }
    right(out, edge, y, size, value, style);
  };
  if (grid.compact()) {
    // Keep one backend visible for the whole device. A missing cell
    // must not silently switch to another API's measurement.
    const auto& previous = device.selectedBackend;
    const auto& fallback = std::ranges::find(apis, previous, &BenchSpec::backend) != apis.end()
                               ? previous : apis.front()->backend;
    const auto& api = focus.device == row.device && focus.test >= 0 ? tests[focus.test].spec.backend : fallback;
    const auto it = std::find_if(row.cells.begin(), row.cells.end(),
                                 [&](int i) { return tests[i].spec.backend == api; });
    int start = out.width >= 26 ? grid.start : grid.unitX;
    if (out.width >= start + 16) {
      drawText(out, start, y, wideText(api), Style::Section);
      start += 7;
    }
    const int width = std::max(1, out.width - start - 1);
    if (it == row.cells.end()) right(out, out.width - 1, y, width, L"\u2014", Style::Muted);
    else cell(*it, out.width - 1, width);
    return;
  }
  for (int c = 0; c < grid.count; ++c) {
    const auto it = std::find_if(row.cells.begin(), row.cells.end(),
                                 [&](int i) { return tests[i].spec.backend == apis[c]->backend; });
    if (it == row.cells.end()) right(out, grid.edge(c), y, grid.width, L"\u2014", Style::Muted);
    else cell(*it, grid.edge(c), grid.width - 1);
  }
}

}  // namespace

bool handleBenchCommand(BenchmarkView& view, Command cmd) {
  std::lock_guard lock(view.mutex);
  if (view.active) {
    if (cmd == Command::Back) view.stopping = true;
    return true;
  }
  if (cmd == Command::Back) return false;
  view.notice.clear();
  if (cmd == Command::NextSection) {
    view.categoryFocus = !view.categoryFocus;
    return true;
  }
  if (view.categoryFocus) {
    if (cmd == Command::Right || cmd == Command::Activate) {
      view.categoryFocus = false;
      return true;
    }
    if (cmd == Command::Up || cmd == Command::Down) {
      const int next = std::clamp(static_cast<int>(view.category) + (cmd == Command::Up ? -1 : 1),
                                  0, static_cast<int>(bench::categories.size()) - 1);
      view.categorySelections[view.category] = view.selected;
      view.category = bench::categories[next];
      view.selected = view.categorySelections[view.category];
      cmd = Command::None;
    } else if (cmd != Command::BenchDetails && cmd != Command::None) return true;
  }
  if (cmd == Command::BenchDetails) view.details = !view.details;
  const Table table(view);
  const int row = table.find(view.selected);
  if (row < 0) {
    // Hiding an unavailable API should keep the same measurement if possible.
    const auto previous = view.selected;
    view.selected = {};
    for (const auto& r : table.rows) {
      if (r.cells.empty()) continue;
      if (view.selected.test < 0 || (r.device == previous.device && view.selected.device != r.device))
        view.selected = {r.device, r.cells.front()};
      if (r.device != previous.device || previous.test < 0) continue;
      const auto& tests = view.devices[r.device].tests;
      if (previous.test >= static_cast<int>(tests.size())) continue;
      if (tests[r.cells.front()].spec.metric != tests[previous.test].spec.metric) continue;
      view.selected = {r.device, r.cells.front()};
      break;
    }
    if (view.selected.device < 0 && !table.rows.empty()) view.selected = {table.rows.front().device, -1};
    return true;
  }
  auto& cursor = view.selected;
  auto& device = view.devices[cursor.device];
  if (cursor.test >= 0) device.selectedBackend = device.tests[cursor.test].spec.backend;
  if (cmd == Command::Toggle || (cursor.test < 0 && (cmd == Command::Left || cmd == Command::Right))) {
    device.collapsed = cmd == Command::Toggle ? !device.collapsed : cmd == Command::Left;
    cursor.test = -1;
  } else if (cmd == Command::Up || cmd == Command::Down) {
    const int next = row + (cmd == Command::Up ? -1 : 1);
    if (next < 0 || next >= static_cast<int>(table.rows.size())) return true;
    const auto& target = table.rows[next];
    int test = target.cells.empty() ? -1 : target.cells.front();
    const auto& nextDevice = view.devices[target.device];
    for (int i : target.cells) {
      if (nextDevice.tests[i].spec.backend == nextDevice.selectedBackend) test = i;
    }
    cursor = {target.device, test};
  } else if (cmd == Command::Left || cmd == Command::Right) {
    const auto& cells = table.rows[row].cells;
    const auto pos = std::find(cells.begin(), cells.end(), cursor.test);
    if (cmd == Command::Left && pos == cells.begin()) view.categoryFocus = true;
    if (cmd == Command::Left && pos != cells.begin()) cursor.test = *std::prev(pos);
    if (cmd == Command::Right && std::next(pos) != cells.end()) cursor.test = *std::next(pos);
  }
  return true;
}

namespace {

void actions(Frame& out, const BenchmarkView& view, const Table& table) {
  const bool small = out.width < 46;
  const auto run = label(small ? MsgId::BenchRun : MsgId::BenchRunAll);
  const auto save = small ? L"HTML" : label(MsgId::BenchExport);
  const auto details = label(view.details ? MsgId::BenchSummary : MsgId::BenchDetails);
  const int gap = small ? 2 : 3;
  const int controls = 3 * (small ? 2 : 4) + 2 * gap + static_cast<int>(textWidth(run) + textWidth(save) + textWidth(details));
  const auto title = label(MsgId::ScreenBenchmarksTitle);
  int x = 1;
  if (out.width >= 66 && out.width >= controls + 10 + static_cast<int>(textWidth(title))) {
    drawText(out, x, 0, L"AI-Z", Style::Hot);
    drawText(out, x + 6, 0, title, Style::Section);
    x = out.width - controls - 1;
  }
  auto action = [&](wchar_t key, const std::wstring& name, bool enabled) {
    const auto keyText = small ? std::wstring(1, key) : L"[" + std::wstring(1, key) + L"]";
    drawText(out, x, 0, keyText, enabled ? Style::Hot : Style::Muted);
    x += static_cast<int>(keyText.size()) + 1;
    drawText(out, x, 0, name, enabled ? Style::Default : Style::Muted);
    x += static_cast<int>(textWidth(name)) + gap;
  };
  action(L'1', run, !view.active && table.available);
  action(L'2', save, view.canExport());
  action(L'D', details, !view.active);
}

void footer(Frame& out, const BenchmarkView& view, const Table& table) {
  const int y = out.height - 1;
  const int gap = out.width < 70 ? 2 : 4;
  int x = 1;
  int limit = out.width;
  auto key = [&](std::wstring text, std::wstring name) {
    const int width = static_cast<int>(textWidth(text) + textWidth(name)) + 1;
    if (x + width > limit) return;
    drawText(out, x, y, text, Style::Hot);
    drawText(out, x + static_cast<int>(textWidth(text)) + 1, y, name, Style::Default);
    x += width + gap;
  };
  if (view.active) {
    if (!view.stopping) key(L"Esc", label(MsgId::BenchStop));
    else drawText(out, 1, y, label(MsgId::BenchStopping), Style::Hot);
    return;
  }
  if (view.categoryFocus) {
    key(L"↑↓", label(MsgId::BenchCategories));
    key(L"Tab/→", label(MsgId::BenchTests));
    key(L"Esc", label(MsgId::BenchBack));
    return;
  }
  if (table.rows.empty()) {
    key(L"Tab", label(MsgId::BenchCategories));
    key(L"Esc", label(MsgId::BenchBack));
    return;
  }
  const auto back = label(MsgId::BenchBack);
  limit -= gap + 4 + static_cast<int>(textWidth(back));
  const auto& device = view.devices[view.selected.device];
  const bool header = view.selected.test < 0;
  const auto fold = device.collapsed ? MsgId::BenchExpand : MsgId::BenchFold;
  key(L"Tab", label(MsgId::BenchCategories));
  if (out.width >= 76) key(L"\u2191\u2193", label(MsgId::BenchSelect));
  if (!header && out.width >= 30 && table.columns[view.selected.device].size() > 1) key(L"\u2190\u2192", L"API");
  if (header || device.tests[view.selected.test].available) key(L"Enter", label(header ? fold : MsgId::BenchRun));
  if (!header && out.width >= 61) key(L"Space", label(fold));
  limit = out.width;
  key(L"Esc", back);
}

std::wstring runningCount(const BenchmarkView& view) {
  return label(MsgId::BenchRunning) + L"  " + std::to_wstring(view.completed + 1) +
         L"/" + std::to_wstring(view.total);
}

std::wstring runningTest(const BenchmarkView& view) {
  const auto cursor = *view.active;
  const auto& device = view.devices[cursor.device];
  const auto& title = device.tests[cursor.test].title;
  if (title.starts_with(device.label + " ")) return wideText(title);
  return wideText(device.label + "  " + title);
}

void progress(Frame& out, const BenchmarkView& view, int y) {
  const auto prefix = runningCount(view);
  const int left = static_cast<int>(textWidth(prefix)) + 3;
  const int width = std::clamp(out.width - left - 7, 0, 40);
  const int filled = width * view.completed / view.total;
  drawText(out, 1, y, prefix, Style::Hot);
  drawText(out, left, y, std::wstring(filled, L'\u2588'), Style::Value);
  drawText(out, left + filled, y, std::wstring(width - filled, L'\u2591'), Style::Muted);
  drawText(out, left + width + 2, y, std::to_wstring(view.completed * 100 / view.total) + L"%", Style::Value);
  drawText(out, 1, y + 1, runningTest(view), Style::Section);
}

void status(Frame& out, const BenchmarkView& view, const Table& table) {
  const int y = out.height - 2;
  if (view.active) {
    progress(out, view, y - 1);
    return;
  }
  const auto room = static_cast<std::size_t>(std::max(0, out.width - 2));
  if (!view.notice.empty()) {
    const auto first = clipToWidth(view.notice, room);
    if (first.size() < view.notice.size()) {
      // Keep the filename together when a save path needs both lines.
      const auto slash = first.rfind(L'/');
      const auto split = slash == std::wstring::npos ? first.size() : slash + 1;
      drawText(out, 1, y - 1, view.notice.substr(0, split), Style::Hot);
      drawText(out, 1, y, view.notice.substr(split), Style::Hot);
      return;
    }
    drawText(out, 1, y - 1, view.notice, Style::Hot);
  }
  const auto cursor = view.selected;
  const auto& device = view.devices[cursor.device];
  std::wstring info;
  Style style = Style::Muted;
  bool showLegend = table.emulated;
  if (cursor.test >= 0) {
    const auto& test = device.tests[cursor.test];
    info = wideText(test.title);
    std::wstring detail;
    if (!test.available) {
      detail = wideText(test.unavailableReason);
      if (detail.empty()) detail = label(MsgId::BenchUnavailable);
    } else if (test.result) {
      if (view.details || !test.result->ok) detail = wideText(test.result->summary);
      if (test.result->emulated) {
        if (!view.details) detail = L"* " + label(MsgId::BenchEmulated);
        showLegend = false;
      }
      if (!test.result->ok) style = Style::Warning;
    } else if (bench::describe(test.spec.metric).bidirectional()) detail = label(MsgId::BenchBoth);
    else if (view.details) detail = label(MsgId::BenchNotRun);

    if (!detail.empty()) {
      if (textWidth(info) + 3 + textWidth(detail) <= room) info += L"   " + detail;
      else if (view.details || test.result) {
        if (view.notice.empty()) drawText(out, 1, y - 1, info, style);
        info = detail;
      }
    }
  }
  drawText(out, 1, y, info, style);
  std::wstring note;
  if (showLegend) note = L"* " + label(MsgId::BenchEmulated);
  if (table.hidden) {
    const auto hidden = std::to_wstring(table.hidden) + L" " + label(MsgId::BenchHidden);
    if (note.empty()) note = hidden;
    else if (textWidth(info) + textWidth(note) + textWidth(hidden) + 5 <= room) note += L"   " + hidden;
  }
  if (textWidth(info) + textWidth(note) + 2 <= room)
    right(out, out.width - 1, y, out.width, note, Style::Muted);
}

struct Line { int row; LineKind kind = LineKind::Main; };
struct Layout {
  std::vector<Line> lines;
  int selected = 0, header = 0, headingHeight = 0;
};

Layout layoutTable(const BenchmarkView& view, const Table& table, int width, bool gaps, BenchCursor focus = {}) {
  Layout layout;
  auto& [lines, selected, header, headingHeight] = layout;
  for (int i = 0; i < static_cast<int>(table.rows.size()); ++i) {
    const auto& row = table.rows[i];
    const auto& device = view.devices[row.device];
    if (row.cells.empty() && !lines.empty() && gaps) lines.push_back({-1});
    if (row.contains(focus)) selected = static_cast<int>(lines.size());
    if (row.cells.empty()) {
      const auto& apis = table.columns[row.device];
      const Grid grid(width, apis);
      const bool headings = !device.collapsed && !grid.compact();
      const bool versions = headings && grid.splitVersions(apis);
      if (row.device == focus.device) {
        header = static_cast<int>(lines.size());
        headingHeight = 1 + headings + versions;
      }
      lines.push_back({i});
      if (headings) lines.push_back({i, LineKind::Headings});
      if (versions) lines.push_back({i, LineKind::Versions});
    } else {
      lines.push_back({i});
      if (bench::describe(device.tests[row.cells.front()].spec.metric).bidirectional()) lines.push_back({i, LineKind::Tx});
    }
  }
  return layout;
}

}  // namespace

std::wstring benchmarkProgressText(const BenchmarkView& view) {
  std::lock_guard lock(view.mutex);
  if (!view.active) return {};
  return runningCount(view) + L"   " + runningTest(view);
}

std::wstring benchmarkResultsText(const BenchmarkView& view, int columns) {
  std::lock_guard lock(view.mutex);
  const Table table(view);
  // Print every device and backend without the page's cursor, scrolling or key bindings.
  int width = std::max(columns, Grid::wideThreshold);
  for (const auto& apis : table.columns) width = std::max(width, Grid::minWidth(apis));
  Frame row;
  row.resize(width, 1);
  std::wstring text = L"AI-Z  " + label(MsgId::ScreenBenchmarksTitle) + L"\n\n";
  if (view.category != BenchCategory::Basic) text += categoryName(view.category) + L"\n\n";
  for (const auto& line : layoutTable(view, table, width, true).lines) {
    if (line.row >= 0) {
      row.clear();
      drawRow(row, 0, view, table, table.rows[line.row], {}, line.kind);
      for (const auto& cell : row.cells) {
        if (cell.ch != kWideContinuation) text += cell.ch;
      }
      while (text.back() == L' ') text.pop_back();
    }
    text += L'\n';
  }
  text += L"\n " + view.notice;
  if (table.emulated) text += L"   * " + label(MsgId::BenchEmulated);
  if (table.hidden) text += L"   " + std::to_wstring(table.hidden) + L" " + label(MsgId::BenchHidden);
  return text + L'\n';
}

static void renderTestRows(Frame& out, const BenchmarkView& view, const Table& table) {
  if (table.rows.empty()) {
    drawText(out, 1, std::min(2, out.height - 2), label(view.detecting ? MsgId::BenchDetecting : MsgId::BenchEmpty), Style::Muted);
    return;
  }

  // Keep the focused device and API names in view even when the full list
  // exceeds the terminal height. Progress and controls never scroll.
  auto focus = view.active.value_or(view.selected);
  if (focus.device < 0) focus = {table.rows.front().device, -1};
  if (view.devices[focus.device].collapsed) focus.test = -1;
  const int top = out.height >= 14 ? 2 : 1;
  const int bottom = out.height - (out.height >= 7 ? 3 : 1);
  const int room = bottom - top;
  const auto [lines, selected, header, headingHeight] = layoutTable(view, table, out.width, out.height >= 14, focus);

  int first = std::clamp(selected - room / 2, 0, std::max(0, static_cast<int>(lines.size()) - room));
  if (first > header && selected - header < room) first = header;
  int y = top;
  auto drawLine = [&](const Line& line) {
    if (line.row >= 0) drawRow(out, y, view, table, table.rows[line.row],
                               view.categoryFocus && !view.active ? BenchCursor{} : focus, line.kind);
    ++y;
  };
  if (first > header && room > headingHeight) {
    for (int i = 0; i < headingHeight; ++i) drawLine(lines[header + i]);
    first = std::max(header + headingHeight, selected - (bottom - y) / 2);
    first = std::min(first, static_cast<int>(lines.size()) - (bottom - y));
  }
  for (int l = first; l < static_cast<int>(lines.size()) && y < bottom; ++l) drawLine(lines[l]);
}

void renderBenchmarks(Frame& out, const BenchmarkView& view) {
  std::lock_guard lock(view.mutex);
  const Table table(view);
  actions(out, view, table);
  if (out.height < 2) return;
  footer(out, view, table);
  if (out.height < 3) return;
  const bool split = out.width >= 68;
  const bool picker = !split && view.categoryFocus && !view.active;
  const int pane = split ? (out.width >= 90 ? 22 : 20) : picker ? out.width : 0;
  const int bottom = out.height - (out.height >= 7 ? 3 : 1);
  if (pane) {
    int y = 1;
    if (bottom >= 5) drawText(out, 1, y++, label(MsgId::BenchCategories), Style::Section);
    const int first = std::max(0, static_cast<int>(view.category) + 1 - (bottom - y));
    for (int i = first; i < static_cast<int>(bench::categories.size()); ++i) {
      if (y >= bottom) break;
      const auto category = bench::categories[i];
      const bool current = view.category == category;
      const auto name = (current ? L"› " : L"  ") + categoryName(category);
      drawText(out, 1, y++, clipToWidth(name, pane - 2),
               current ? (view.categoryFocus ? Style::FooterBlock : Style::Hot) : Style::Default);
    }
    if (split) for (int row = 1; row < bottom; ++row) drawText(out, pane - 1, row, L"│", Style::Muted);
  }
  if (split) {
    Frame results;
    results.resize(out.width - pane, out.height);
    renderTestRows(results, view, table);
    for (int y = 1; y < bottom; ++y)
      std::copy_n(results.cells.begin() + y * results.width, results.width, out.cells.begin() + y * out.width + pane);
  } else if (!picker) {
    renderTestRows(out, view, table);
  }
  if (out.height >= 7 && (view.active || view.selected.device >= 0)) status(out, view, table);
}

}  // namespace aiz
