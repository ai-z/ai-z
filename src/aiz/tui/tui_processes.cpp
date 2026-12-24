#include "tui_widgets.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>

namespace aiz {
namespace {

using i18n::MsgId;
std::wstring label(MsgId id) { return std::wstring(i18n::tr(id)); }
int width(std::wstring_view s) { return static_cast<int>(textWidth(s)); }

constexpr std::array sortKeys{Command::SortProcessName, Command::SortCpu, Command::SortGpu,
                              Command::SortRam, Command::SortVram};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

const InferenceTelemetry* server(const ProcessView& view, const ProcessEntry& row) {
  const auto it = view.inference.find(row.pid);
  return it != view.inference.end() ? &it->second : nullptr;
}

bool matches(const ProcessView& view, const ProcessEntry& row) {
  if (view.gpuOnly && !row.gpuIndex) return false;
  if (view.device && view.device != row.gpuIndex) return false;
  if (view.query.empty()) return true;
  auto contains = [&](std::string_view value) {
    return std::search(value.begin(), value.end(), view.query.begin(), view.query.end(),
                       [](char a, char b) { return lower(a) == lower(b); }) != value.end();
  };
  if (contains(row.name) || contains(std::to_string(row.pid)) || contains(row.cmdline)) return true;
  const auto* llm = server(view, row);
  return llm && (contains(llm->model) || contains(llm->engine));
}

bool before(const ProcessView& view, const ProcessEntry& a, const ProcessEntry& b) {
  if ((a.pid == view.pinnedPid) != (b.pid == view.pinnedPid)) return a.pid == view.pinnedPid;
  auto numeric = [&](auto x, auto y) {
    if (x == y) return a.key() < b.key();
    return view.descending ? x > y : x < y;
  };
  // Missing readings always come last, even when sorting from low to high.
  auto optional = [&](auto x, auto y) {
    if (x.has_value() != y.has_value()) return x.has_value();
    return numeric(x, y);
  };
  switch (view.sort) {
    case Command::SortProcessName: {
      const auto cmp = std::lexicographical_compare_three_way(
          a.name.begin(), a.name.end(), b.name.begin(), b.name.end(),
          [](char x, char y) { return lower(x) <=> lower(y); });
      if (cmp == 0) return a.key() < b.key();
      return view.descending ? cmp > 0 : cmp < 0;
    }
    case Command::SortCpu: return numeric(a.cpuPct, b.cpuPct);
    case Command::SortRam:
      if ((a.ramBytes == 0) != (b.ramBytes == 0)) return a.ramBytes != 0;
      return numeric(a.ramBytes, b.ramBytes);
    case Command::SortGpu: return optional(a.gpuUtilPct, b.gpuUtilPct);
    default: return optional(a.vramUsedGiB, b.vramUsedGiB);
  }
}

const ProcessEntry* selection(const ProcessView& view) {
  return view.visible.empty() ? nullptr : &view.rows[view.visible[view.selected]];
}

void refreshOrder(ProcessView& view, std::optional<ProcessKey> follow = {}) {
  view.visible.clear();
  std::set<int> pids;
  for (std::size_t i = 0; i < view.rows.size(); ++i) {
    if (!matches(view, view.rows[i])) continue;
    view.visible.push_back(i);
    pids.insert(view.rows[i].pid);
  }
  view.visiblePids = pids.size();
  std::sort(view.visible.begin(), view.visible.end(), [&](auto a, auto b) {
    return before(view, view.rows[a], view.rows[b]);
  });
  view.selected = 0;
  if (follow) {
    const auto it = std::find_if(view.visible.begin(), view.visible.end(),
                                 [&](auto i) { return view.rows[i].key() == *follow; });
    if (it != view.visible.end()) view.selected = static_cast<int>(it - view.visible.begin());
    else {
      view.followSelection = false;
      view.details = false;
      view.detailScroll = 0;
    }
  }
}

struct DetailLine {
  std::wstring text;
  Style style;
};

struct Layout {
  int x, span, table, header, end, room, detailHeight;
  bool side;
  std::vector<DetailLine> lines;
  Layout(const ProcessView& view, const Viewport& vp);
  int lastDetail() const { return std::max(0, static_cast<int>(lines.size()) - (detailHeight - 2)); }
};

}  // namespace

Command processKey(char key) {
  if (key >= '1' && key <= '5') return sortKeys[key - '1'];
  switch (lower(key)) {
    case 'n': return Command::SortProcessName;
    case 'm': return Command::SortRam;
    case 'v': return Command::SortVram;
    case 'g':
    case 'o': return Command::ToggleGpuOnly;
    case 'p': return Command::PinProcess;
    case '/': return Command::SearchProcesses;
    default: return Command::None;
  }
}

void filterProcesses(ProcessView& view) {
  const auto* selected = selection(view);
  view.followSelection = false;
  view.detailScroll = 0;
  refreshOrder(view, view.details && selected ? std::optional{selected->key()} : std::nullopt);
}

void updateProcesses(TuiState& state, std::vector<ProcessEntry> rows) {
  auto& view = state.processes;
  if (view.paused) return;
  const auto* selected = selection(view);
  const auto follow = (selected && (view.followSelection || view.details))
      ? std::optional{selected->key()} : std::nullopt;
  view.sampled = true;
  view.devices.clear();
  view.devices.resize(state.customGpuCount);
  for (std::size_t i = 0; i < view.devices.size(); ++i) {
    auto& device = view.devices[i];
    if (i < state.gpuDeviceNames.size()) device.name = state.gpuDeviceNames[i];
    if (i < state.latest.gpus.size()) {
      device.usedGiB = state.latest.gpus[i].vramUsedGiB;
      device.totalGiB = state.latest.gpus[i].vramTotalGiB;
    }
  }
  view.inference.clear();
  for (const auto& llm : state.latest.inference)
    if (llm.pid > 0) view.inference.emplace(llm.pid, llm);

  // Retain history only across consecutive observations of the same PID and adapter.
  auto previous = std::move(view.history);
  view.history.clear();
  bool pinned = false;
  for (const auto& row : rows) {
    if (row.pid == view.pinnedPid) pinned = true;
    if (row.gpuIndex && *row.gpuIndex >= static_cast<int>(view.devices.size()))
      view.devices.resize(*row.gpuIndex + 1);
    if (auto node = previous.extract(row.key())) view.history.insert(std::move(node));
    auto& history = view.history[row.key()];
    constexpr auto gap = std::numeric_limits<double>::quiet_NaN();
    history.utilization.push(row.gpuIndex ? row.gpuUtilPct.value_or(gap) : row.cpuPct);
    history.memory.push(row.gpuIndex ? row.vramUsedGiB.value_or(gap) : row.ramBytes / 1073741824.0);
  }
  if (!pinned) view.pinnedPid.reset();
  if (view.device && (view.devices.size() < 2 || *view.device >= static_cast<int>(view.devices.size())))
    view.device.reset();
  view.rows = std::move(rows);
  refreshOrder(view, follow);
}

void cycleGpu(ProcessView& view, std::size_t count) {
  if (count < 2) return;
  const int next = view.device.value_or(-1) + 1;
  if (static_cast<std::size_t>(next) < count) view.device = next;
  else view.device.reset();
  if (!view.explicitSort) view.sort = view.onlyGpuProcesses() ? Command::SortVram : Command::SortCpu;
  filterProcesses(view);
}

bool handleProcessCommand(ProcessView& view, Command cmd, const Viewport& vp) {
  const auto* row = selection(view);
  if (std::find(sortKeys.begin(), sortKeys.end(), cmd) != sortKeys.end()) {
    view.descending = cmd == view.sort ? !view.descending : cmd != Command::SortProcessName;
    view.sort = cmd;
    view.explicitSort = true;
    filterProcesses(view);
    return true;
  }
  switch (cmd) {
    case Command::ToggleGpuOnly:
      view.gpuOnly = !view.onlyGpuProcesses();
      view.device.reset();
      if (!view.explicitSort) view.sort = view.onlyGpuProcesses() ? Command::SortVram : Command::SortCpu;
      filterProcesses(view);
      break;
    case Command::SearchProcesses:
      view.searching = true;
      view.cursor = static_cast<int>(view.query.size());
      view.details = false;
      break;
    case Command::PinProcess:
      if (row) {
        const auto key = row->key();
        if (view.pinnedPid == row->pid) view.pinnedPid.reset();
        else view.pinnedPid = row->pid;
        refreshOrder(view, key);
        view.followSelection = true;
      }
      break;
    case Command::Toggle:
      if (view.sampled) view.paused = !view.paused;
      break;
    case Command::Activate:
      if (row) {
        view.details = !view.details;
        view.detailScroll = 0;
        view.followSelection = true;
      }
      break;
    case Command::Left:
    case Command::Right:
      if (view.details) {
        const int last = Layout(view, vp).lastDetail();
        view.detailScroll = std::clamp(std::min(view.detailScroll, last) + (cmd == Command::Left ? -1 : 1), 0, last);
      }
      break;
    case Command::Up:
    case Command::Down:
    case Command::ProcessPageUp:
    case Command::ProcessPageDown:
      if (row) {
        const int page = std::max(1, Layout(view, vp).room);
        const int delta = cmd == Command::Up ? -1 : cmd == Command::Down ? 1 :
                          cmd == Command::ProcessPageUp ? -page : page;
        view.selected = std::clamp(view.selected + delta, 0, static_cast<int>(view.visible.size()) - 1);
        view.followSelection = true;
        view.detailScroll = 0;
      }
      break;
    case Command::Back:
      if (view.details) view.details = false;
      else if (!view.query.empty() || view.searching) {
        view.query.clear();
        view.cursor = 0;
        view.searching = false;
        filterProcesses(view);
      } else return false;
      break;
    default: return false;
  }
  return true;
}

namespace {

std::wstring number(double value, int decimals = 1) {
  char text[48]{};
  std::snprintf(text, sizeof(text), "%.*f", decimals, value);
  return wideText(text);
}

std::wstring percent(std::optional<double> value) {
  return value ? number(*value, *value < 10 ? 1 : 0) + L"%" : L"—";
}

std::wstring memory(std::optional<double> gib) {
  if (!gib) return L"—";
  if (*gib >= 1024) return number(*gib / 1024) + L" TiB";
  if (*gib >= 1) return number(*gib, *gib >= 100 ? 0 : 1) + L" GiB";
  if (*gib > 0 && *gib * 1024 < 1) return number(*gib * 1048576, 0) + L" KiB";
  return number(*gib * 1024, 0) + L" MiB";
}

std::wstring ram(const ProcessEntry& row) {
  return row.ramBytes ? memory(row.ramBytes / 1073741824.0) : L"—";
}

std::wstring deviceLabel(const ProcessEntry& row) {
  return row.gpuIndex ? L"GPU " + std::to_wstring(*row.gpuIndex) : L"CPU";
}

Style accent(const Config& cfg, ViewMetric metric) {
  const auto style = metricAccent(cfg, metric);
  return style == Style::Default ? Style::Value : style;
}

void put(Frame& out, int x, int y, int available, std::wstring_view value, Style style, bool right = false) {
  if (available <= 0) return;
  auto text = clipToWidth(value, available);
  if (text.size() < value.size()) text = clipToWidth(value, available - 1) + L"…";
  drawText(out, right ? x + available - width(text) : x, y, text, style);
}

std::wstring sparkline(const Timeline& history, int space, double scale) {
  const auto values = history.values();
  std::wstring result;
  for (int i = static_cast<int>(values.size()) - space; i < static_cast<int>(values.size()); ++i) {
    if (i < 0 || !std::isfinite(values[i])) result += L' ';
    else if (values[i] <= 0 || scale <= 0) result += L'·';
    else result += L"▁▂▃▄▅▆▇█"[std::clamp(static_cast<int>(std::ceil(8 * values[i] / scale)), 1, 8) - 1];
  }
  return result;
}

Layout::Layout(const ProcessView& view, const Viewport& vp) {
  const bool details = view.details && !view.visible.empty() && vp.height >= 9;
  side = details && vp.width >= 114;
  span = std::min(side ? 148 : 120, vp.width - (vp.width >= 76 ? 2 : 0));
  x = (vp.width - span) / 2;
  header = vp.height >= 8 ? 3 : 1;
  end = vp.height - (vp.height >= 10 ? 2 : 1);
  room = std::max(0, end - header - 1);
  table = side ? span - std::clamp(span / 3, 40, 52) - 1 : span;
  detailHeight = 0;
  if (!details || span < 5) return;
  const int space = span - (side ? table + 1 : 0) - 4;
  const auto& row = *selection(view);
  auto add = [&](std::wstring text, Style style = Style::Default) {
    std::wstring_view rest = text;
    while (!rest.empty()) lines.push_back({takeWrappedLine(rest, space), style});
  };
  add(wideText(row.name) + L"    PID " + std::to_wstring(row.pid), Style::Header);
  if (row.gpuIndex) {
    const auto& device = view.devices[*row.gpuIndex];
    add(deviceLabel(row) + L"  " + wideText(device.name), Style::Section);
  }
  const auto& history = view.history.at(row.key());
  auto series = [&](std::wstring name, std::wstring value, const Timeline& data, double scale, Style style) {
    const int size = std::clamp(space - width(name) - 12, 0, 36);
    add(name + L"  " + sparkline(data, size, scale) + L"  " + value, style);
  };
  if (row.gpuIndex) {
    series(L"GPU ", percent(row.gpuUtilPct), history.utilization, 100, Style::Gpu);
    series(L"VRAM", memory(row.vramUsedGiB), history.memory, history.memory.max(), Style::Memory);
    if (row.gttUsedGiB) add(L"GTT   " + memory(row.gttUsedGiB));
    add(L"CPU   " + percent(row.cpuPct) + L"     RAM   " + ram(row));
  } else {
    series(L"CPU", percent(row.cpuPct), history.utilization, 100, Style::Cpu);
    series(L"RAM", ram(row), history.memory, history.memory.max(), Style::Memory);
  }
  if (const auto* llm = server(view, row)) {
    add(label(MsgId::SettingsInference) + L"   " + wideText(llm->engine) + L"  " + wideText(llm->model),
        Style::Inference);
    std::wstring stats;
    if (llm->generation) stats = number(*llm->generation) + L" tok/s";
    else if (llm->lastGeneration) stats = label(MsgId::ProcLast) + L" " + number(*llm->lastGeneration) + L" tok/s";
    if (llm->contextUsed) {
      if (!stats.empty()) stats += L"   ";
      stats += label(MsgId::ProcContext) + L" " + number(*llm->contextUsed, 0);
      if (llm->contextSize) stats += L"/" + number(*llm->contextSize, 0);
    }
    add(stats);
  }
  if (!row.cmdline.empty()) {
    add(label(MsgId::ProcCommand), Style::Section);
    // Bound wrapping cost for very long arguments such as embedded scripts.
    const auto limit = 4096u;
    add(wideText(std::string_view(row.cmdline).substr(0, limit)) + (row.cmdline.size() > limit ? L"…" : L""));
  }
  const int desired = static_cast<int>(lines.size()) + 2;
  detailHeight = std::min(desired, side ? room + 1 : std::min(14, room - 1));
  if (!side) room -= detailHeight;
}

void details(Frame& out, const ProcessView& view, const Layout& layout, int top, const Config& cfg) {
  const int offset = layout.side ? layout.table + 1 : 0;
  const int x = layout.x + offset;
  const int span = layout.span - offset;
  if (span < 5 || layout.detailHeight < 3) return;
  const int room = layout.detailHeight - 2;
  const auto& lines = layout.lines;
  const int last = layout.lastDetail();
  const int first = std::min(view.detailScroll, last);
  const std::wstring rule(span - 2, L'─');
  drawText(out, x, top, L"╭" + rule + L"╮", Style::Section);
  drawText(out, x, top + room + 1, L"╰" + rule + L"╯", Style::Section);
  put(out, x + 2, top, span - 4, L" " + label(MsgId::BenchDetails) + L" ", Style::Section);
  if (last) {
    auto hint = L" ←→ " + label(MsgId::ProcScroll) + L" " + std::to_wstring(first + 1) +
                L"/" + std::to_wstring(last + 1) + L" ";
    put(out, x + 2, top + room + 1, span - 4, hint, Style::Hot);
  }
  for (int i = 0; i < room; ++i) {
    const int y = top + 1 + i;
    drawText(out, x, y, L"│", Style::Section);
    drawText(out, x + span - 1, y, L"│", Style::Section);
    if (first + i >= static_cast<int>(lines.size())) continue;
    const auto& line = lines[first + i];
    auto style = line.style;
    if (cfg.colorTheme == ColorTheme::Classic) {
      if (style == Style::Gpu || style == Style::Cpu || style == Style::Memory) style = Style::Value;
      if (style == Style::Inference) style = Style::Hot;
    }
    put(out, x + 2, y, span - 4, line.text, style);
  }
}

void title(Frame& out, const ProcessView& view, const Layout& layout) {
  const bool compact = layout.span < 66;
  const auto device = view.device ? L"GPU " + std::to_wstring(*view.device) : label(MsgId::ProcAll);
  const auto filter = (compact ? L"GPU" : label(MsgId::ProcGpuOnly)) + L" " +
                      label(view.onlyGpuProcesses() ? MsgId::ConfigToggleOn : MsgId::ConfigToggleOff);
  int end = layout.x + layout.span;
  auto action = [&](const std::wstring& key, const std::wstring& value) {
    const int start = end - width(key) - 1 - width(value);
    if (start < layout.x) return;
    drawText(out, start, 0, key, Style::Hot);
    drawText(out, start + width(key) + 1, 0, value, Style::Default);
    end = start - (compact ? 1 : 3);
  };
  if (layout.span >= 42) action(L"[/]", layout.span >= 52 ? label(MsgId::ProcSearch) : L"");
  if (layout.span >= 34 && view.devices.size() > 1)
    action(L"[Tab]", !compact && !view.device ? device + L" GPUs" : device);
  action(L"[G]", filter);
  int x = layout.x;
  if (end - x >= 16 && !view.paused) {
    drawText(out, x, 0, L"AI-Z", Style::Hot);
    x += 6;
  }
  if (view.paused) {
    const auto paused = label(MsgId::ProcPaused);
    put(out, x, 0, end - x, paused, Style::Hot);
    x += width(paused) + 2;
  }
  put(out, x, 0, end - x, label(MsgId::ScreenProcessesTitle), Style::Header);
}

void summary(Frame& out, const ProcessView& view, const Layout& layout, const Config& cfg) {
  const int x = layout.x;
  const int span = layout.span;
  const auto count = std::to_wstring(view.visiblePids) + L" " +
                     label(view.visiblePids == 1 ? MsgId::ProcSingle : MsgId::ProcCount);
  auto position = std::to_wstring(view.visible.empty() ? 0 : view.selected + 1) + L"/" +
                  std::to_wstring(view.visible.size());
  const int end = span - width(position) - 2;
  put(out, x, 1, span, position, Style::Muted, true);
  put(out, x, 1, end, count, Style::Default);
  int offset = width(count) + 3;
  if (!view.device && view.devices.size() > 1) {
    const auto devices = std::to_wstring(view.devices.size()) + L" GPUs";
    if (offset + width(devices) <= end) {
      drawText(out, x + offset, 1, devices, Style::Section);
      offset += width(devices) + 3;
    }
  }
  bool firstGpu = true;
  for (int i = 0; i < static_cast<int>(view.devices.size()); ++i) {
    if (view.device && i != *view.device) continue;
    const auto& gpu = view.devices[i];
    if (!gpu.usedGiB) continue;
    const auto name = (firstGpu && span >= 52 ? L"VRAM   GPU " : L"GPU ") + std::to_wstring(i) + L" ";
    firstGpu = false;
    auto amount = number(*gpu.usedGiB);
    if (gpu.totalGiB) amount += L"/" + number(*gpu.totalGiB, 0);
    amount += L" GiB";
    if (offset + width(name) + width(amount) > end) {
      if (offset < end) drawText(out, x + offset, 1, L"…", Style::Muted);
      break;
    }
    drawText(out, x + offset, 1, name, Style::Muted);
    drawText(out, x + offset + width(name), 1, amount, accent(cfg, ViewMetric::GpuVramUsed));
    offset += width(name) + width(amount) + 3;
  }
  if (!view.searching && view.query.empty()) {
    drawText(out, x, 2, std::wstring(span, L'─'), Style::Muted);
    return;
  }
  const auto prefix = L"/ " + label(MsgId::ProcSearch) + L"  ";
  put(out, x, 2, span, prefix, Style::Hot);
  const int available = span - width(prefix);
  if (available <= 0) return;
  auto text = wideText(view.query);
  if (view.searching) {
    const auto left = wideText(std::string_view(view.query).substr(0, view.cursor));
    text.insert(left.size(), 1, L'▏');
    int remaining = width(left);
    while (remaining >= available) {
      remaining -= width(std::wstring_view(text).substr(0, 1));
      text.erase(0, 1);
    }
  }
  drawText(out, x + width(prefix), 2, clipToWidth(text, available), Style::Default);
}

struct Columns {
  int name, pid = 0, device = 0, gpu = 0, vram = 0, gtt = 0, cpu = 0, ram = 0;
  int gpuBar = 0, cpuBar = 0;
  Columns(const ProcessView& view, int span) : name(span - 2) {
    auto reserve = [&](int& field, int size) {
      if (!field && name >= size + 11) {
        field = size;
        name -= size + 1;
      }
    };
    // Keep the active metric visible on compact screens.
    if (view.sort == Command::SortCpu) reserve(cpu, 6);
    if (view.sort == Command::SortGpu) reserve(gpu, 6);
    if (view.sort == Command::SortRam) reserve(ram, 8);
    if (view.sort == Command::SortVram) reserve(vram, 8);
    if (view.onlyGpuProcesses()) {
      reserve(vram, 8);
      reserve(gpu, 6);
    } else {
      reserve(cpu, 6);
      reserve(ram, 8);
    }
    reserve(pid, 7);
    reserve(device, 6);
    reserve(gpu, 6);
    reserve(vram, 8);
    reserve(cpu, 6);
    reserve(ram, 8);
    if (std::any_of(view.rows.begin(), view.rows.end(), [](const auto& r) { return r.gttUsedGiB.has_value(); }))
      reserve(gtt, 8);
    if (name >= 22) reserve(gpuBar, std::clamp(name - 22, 5, 14));
    if (name >= 32) reserve(cpuBar, std::min(12, name - 24));
  }
};

void tableLine(Frame& out, const Layout& layout, const Columns& columns, const ProcessView& view,
               const Config& cfg, int y, const ProcessEntry* row, bool selected = false) {
  int x = layout.x;
  const auto header = [&](std::wstring name, int size, Command sort, bool right = true) {
    const bool active = view.sort == sort;
    if (active) name += view.descending ? L" ↓" : L" ↑";
    put(out, x, y, size, name, active ? Style::Hot : Style::Section, right);
  };
  if (row) {
    if (selected) drawText(out, x, y, L">", Style::Hot);
    if (view.pinnedPid == row->pid) drawText(out, x + 1, y, L"*", Style::Hot);
  }
  x += 2;
  if (!row) header(label(MsgId::CustomProcessName), columns.name, Command::SortProcessName, false);
  else {
    auto name = row->name.empty() ? L"?" : wideText(row->name);
    if (const auto* llm = server(view, *row)) {
      const auto model = wideText(llm->model.empty() ? llm->engine : llm->model);
      if (!model.empty()) name += L" · " + model;
    }
    put(out, x, y, columns.name, name, selected ? Style::FooterActive : Style::Default);
  }
  x += columns.name + 1;
  const auto field = [&](int size, std::wstring title, Command cmd, const std::wstring& value, Style style) {
    if (size <= 0) return;
    if (!row) header(title, size, cmd);
    else put(out, x, y, size, value, value == L"—" ? Style::Muted : style, true);
    x += size + 1;
  };
  const auto bar = [&](int size, std::optional<double> value, Style style) {
    if (!size) return;
    if (row && value && std::isfinite(*value)) {
      drawText(out, x, y, std::wstring(size, L'░'), cfg.colorTheme == ColorTheme::Classic ? Style::Muted : Style::Track);
      const auto eighths = static_cast<int>(std::round(size * 8 * std::clamp(*value, 0.0, 100.0) / 100));
      auto fill = std::wstring(eighths / 8, L'█');
      if (eighths % 8) fill += L" ▏▎▍▌▋▊▉"[eighths % 8];
      drawText(out, x, y, fill, style);
    }
    x += size + 1;
  };
  const Style gpu = accent(cfg, ViewMetric::GpuUsage);
  const Style cpu = accent(cfg, ViewMetric::CpuUsage);
  const Style mem = accent(cfg, ViewMetric::GpuVramUsed);
  field(columns.pid, L"PID", Command::None, row ? std::to_wstring(row->pid) : L"", Style::Muted);
  field(columns.device, label(MsgId::ProcDevice), Command::None, row ? deviceLabel(*row) : L"", Style::Default);
  bar(columns.gpuBar, row ? row->gpuUtilPct : std::nullopt, gpu);
  field(columns.gpu, L"GPU", Command::SortGpu, row ? percent(row->gpuUtilPct) : L"", gpu);
  field(columns.vram, L"VRAM", Command::SortVram, row ? memory(row->vramUsedGiB) : L"", mem);
  field(columns.gtt, L"GTT", Command::None, row ? memory(row->gttUsedGiB) : L"", mem);
  bar(columns.cpuBar, row ? row->cpuPct : 0, cpu);
  field(columns.cpu, L"CPU", Command::SortCpu, row ? percent(row->cpuPct) : L"", cpu);
  field(columns.ram, L"RAM", Command::SortRam, row ? ram(*row) : L"", mem);
}

void footer(Frame& out, const ProcessView& view, const Layout& layout) {
  int x = layout.x;
  const int end = layout.x + layout.span;
  const int bottom = out.height - 1;
  if (layout.end < bottom) {
    const std::array<std::wstring, 5> names{label(MsgId::ProcName), L"CPU", L"GPU", L"RAM", L"VRAM"};
    for (int i = 0; i < 5; ++i) {
      const auto text = std::to_wstring(i + 1) + L" " + names[i];
      if (x + width(text) > end) break;
      drawText(out, x, bottom - 1, text, view.sort == sortKeys[i] ? Style::Hot : Style::Muted);
      x += width(text) + (layout.span >= 48 ? 2 : 1);
    }
    if (layout.span >= 56) {
      const auto hint = L"↑↓ " + label(MsgId::BenchSelect) + L"   PgUp/PgDn";
      if (end - width(hint) > x) drawText(out, end - width(hint), bottom - 1, hint, Style::Muted);
    }
    x = layout.x;
  }
  if (view.searching) {
    put(out, x, bottom, layout.span, label(MsgId::ProcSearchKeys), Style::FooterBlock);
    return;
  }
  const auto item = [&](std::wstring key, MsgId message) {
    auto value = L" " + label(message) + L" ";
    if (x + width(key) + width(value) > end) return;
    drawText(out, x, bottom, key, Style::Default);
    x += width(key);
    drawText(out, x, bottom, value, Style::FooterBlock);
    x += width(value) + (layout.span >= 60 ? 3 : 1);
  };
  const auto* row = selection(view);
  if (row) {
    item(L"Enter", view.details ? MsgId::BenchSummary : MsgId::BenchDetails);
    item(L"P", view.pinnedPid == row->pid ? MsgId::ProcUnpin : MsgId::ProcPin);
  }
  if (view.sampled) item(L"Space", view.paused ? MsgId::ProcResume : MsgId::ProcPause);
  item(L"Esc", !view.details && !view.query.empty() ? MsgId::ProcClear : MsgId::BenchBack);
}

}  // namespace

void renderProcesses(Frame& out, const ProcessView& view, const Config& cfg) {
  const Layout layout(view, {out.width, out.height});
  title(out, view, layout);
  if (out.height < 2) return;
  footer(out, view, layout);
  if (layout.header == 3) summary(out, view, layout, cfg);
  else if (view.searching && layout.end > 1)
    put(out, layout.x, 1, layout.span, L"/ " + wideText(view.query) + L"▏", Style::Hot);
  if (!layout.room) return;
  const Columns columns(view, layout.table);
  if (!view.searching || layout.header == 3) tableLine(out, layout, columns, view, cfg, layout.header, nullptr);
  if (view.visible.empty()) {
    const auto message = !view.sampled ? MsgId::ProcWaiting : !view.query.empty() ? MsgId::ProcNoMatch :
                         view.onlyGpuProcesses() ? MsgId::ProcEmpty : MsgId::ProcNoData;
    put(out, layout.x, layout.header + 1, layout.table, label(message), Style::Muted);
    return;
  }
  const int count = static_cast<int>(view.visible.size());
  const int first = std::clamp(view.selected - layout.room / 2, 0, std::max(0, count - layout.room));
  int y = layout.header + 1;
  for (int i = first; i < std::min(count, first + layout.room); ++i) {
    const bool selected = view.selected == i;
    tableLine(out, layout, columns, view, cfg, y++, &view.rows[view.visible[i]], selected);
    if (selected && layout.detailHeight) {
      details(out, view, layout, layout.side ? layout.header : y, cfg);
      if (!layout.side) y += layout.detailHeight;
    }
  }
}

}  // namespace aiz
