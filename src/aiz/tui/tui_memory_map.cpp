#include "tui_widgets.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace aiz {
namespace {
using i18n::MsgId;
using Kind = ModelMemory::Kind;
using Value = std::optional<double>;

std::wstring label(MsgId id) { return std::wstring(i18n::tr(id)); }
int width(std::wstring_view text) { return static_cast<int>(textWidth(text)); }

std::wstring number(double value, int digits = 1) {
  std::wostringstream out;
  out << std::fixed << std::setprecision(digits) << value;
  return out.str();
}

std::wstring amount(double gib) {
  if (gib >= 1) return number(gib, 2) + L" GiB";
  return number(gib * 1024, gib < 0.01 ? 2 : 0) + L" MiB";
}

struct Part {
  Kind kind;
  MsgId name;
  Style style;
  wchar_t glyph;
};

constexpr Part parts[] = {
  {Kind::Weights, MsgId::MemoryWeights, Style::Inference, L'█'},
  {Kind::Kv, MsgId::LlmCache, Style::Memory, L'▓'},
  {Kind::Compute, MsgId::MemoryCompute, Style::Incoming, L'▒'},
  {Kind::Output, MsgId::MemoryOutput, Style::Outgoing, L'░'},
};

// Lay out the same rows for scrolling and drawing. Keep the title, server
// identity and footer fixed even if the source reports many layer ranges.
struct Page {
  struct Run {
    int x, y;
    std::wstring text;
    Style style;
  };
  int span, y = 0;
  std::vector<Run> runs;

  explicit Page(int w) : span(std::max(1, w - 2 * padding(w))) {}
  static int padding(int w) { return w >= 44 ? 2 : w >= 4 ? 1 : 0; }
  int last(int height) const { return std::max(0, y - std::max(1, height - 3)); }

  void put(int x, const std::wstring& text, Style style) {
    if (x < 0 || x >= span || text.empty()) return;
    runs.push_back({x, y, clipToWidth(text, span - x), style});
  }

  void right(int end, const std::wstring& text, Style style) {
    put(end - width(text), text, style);
  }

  void line(const std::wstring& text, Style style = Style::Muted) {
    put(0, text, style);
    ++y;
  }

  void hint(MsgId id) {
    auto text = i18n::tr(id);
    while (!text.empty()) line(takeWrappedLine(text, span));
  }

  void heading(const std::wstring& title, const std::wstring& detail = {}) {
    if (y) ++y;
    const int left = width(title) + 1;
    const int end = span - width(detail);
    put(0, title, Style::Section);
    if (end > left) {
      put(left, std::wstring(end - left - 1, L'─'), Style::Track);
      put(end, detail, Style::Muted);
    } else if (!detail.empty()) {
      ++y;
      put(0, detail, Style::Muted);
    }
    ++y;
  }

  void meter(int x, int size, double pct, Style style) {
    if (size < 1 || !std::isfinite(pct)) return;
    const int n = static_cast<int>(std::round(std::clamp(pct, 0.0, 100.0) * size / 100));
    put(x, std::wstring(n, L'█') + std::wstring(size - n, L'░'), style);
  }

  void local(const TuiState& state, const DashboardSample& data, const InferenceTelemetry* server) {
    const auto& live = data.latest;
    const auto& history = data.customHistory;
    const auto pid = server ? server->pid : 0;
    const auto it = pid ? data.serverMemory.find({pid, server->startTicks}) : data.serverMemory.end();
    const auto* usage = it == data.serverMemory.end() ? nullptr : &it->second;
    const int plot = span >= 66 ? std::min(32, span / 6) : 0;
    const int pidEnd = span - (plot ? plot + 2 : 0);
    const int freeEnd = pidEnd - (pid && span >= 43 ? 13 : 0);
    const int edge = freeEnd - (freeEnd >= 45 ? 12 : 0);
    const int barStart = edge >= 65 ? 28 : 7;
    put(0, label(MsgId::MemoryLocal), Style::Section);
    if (edge >= 30) right(edge, label(MsgId::MemoryUsage), Style::Muted);
    if (freeEnd > edge) right(freeEnd, label(MsgId::MemoryFree), Style::Muted);
    if (pidEnd > freeEnd) right(pidEnd, L"PID " + std::to_wstring(pid), Style::Inference);
    if (plot) right(span, label(MsgId::LlmHistory), Style::Muted);
    ++y;
    const auto row = [&](const std::wstring& name, Value used, Value total, Value process,
                         const DashboardSeries* series, Style style) {
      const bool valid = used && total && *total > 0 && *used >= 0 && *used <= *total;
      const auto values = (used ? number(*used) : L"—") + L" / " + (total ? number(*total) : L"—") + L" GiB";
      const int end = edge - width(values);
      put(0, name, style);
      if (valid) meter(barStart, std::min(edge - 19, end - 1) - barStart, 100 * (*used / *total), style);
      if (end <= width(name)) ++y;
      put(std::max(0, end), values, Style::Value);
      if (freeEnd > edge) right(freeEnd, valid ? number(*total - *used) + L" GiB" : L"—", Style::Muted);
      if (pidEnd > freeEnd) right(pidEnd, process ? amount(*process) : L"—", Style::Inference);
      if (plot && series) put(span - plot, sparkline(*series, plot, 100), style);
      ++y;
      if (pid && pidEnd == freeEnd && process)
        line(L"  PID " + std::to_wstring(pid) + L"  " + amount(*process), Style::Inference);
    };
    row(L"RAM", live.ram ? Value{live.ram->usedGiB} : Value{}, live.ram ? Value{live.ram->totalGiB} : Value{},
        usage ? Value{usage->ramGiB} : Value{}, &history.ram, Style::Cpu);
    const auto focus = state.selectedGpu();
    for (std::size_t i = 0; i < live.gpus.size(); ++i) {
      if (focus && i != *focus) continue;
      const auto& gpu = live.gpus[i];
      Value process;
      if (usage) {
        const auto found = usage->vramGiB.find(static_cast<unsigned>(i));
        if (found != usage->vramGiB.end()) process = found->second;
      }
      auto name = L"GPU " + std::to_wstring(i);
      if (barStart > 7 && i < state.gpuDeviceNames.size())
        name = clipToWidth(name + L"  " + wideText(state.gpuDeviceNames[i]), barStart - 1);
      row(name, gpu.vramUsedGiB, gpu.vramTotalGiB, process,
          i < history.gpus.size() ? &history.gpus[i].vram : nullptr, Style::Gpu);
    }
  }

  void cache(const InferenceTelemetry& server) {
    if (!server.kvPct && !server.kvMaxGiB && !server.kvMaxTokens && !server.contextUsed) return;
    ++y;
    if (server.kvPct) {
      const auto name = label(MsgId::LlmCache) + (server.kvType.empty() ? L"" : L" · " + wideText(server.kvType));
      const auto pct = number(*server.kvPct) + L"%";
      put(0, clipToWidth(name, std::max(0, span - width(pct) - 1)), Style::Memory);
      meter(width(name) + 1, span - width(name) - width(pct) - 2, *server.kvPct, Style::Memory);
      right(span, pct, Style::Value);
      ++y;
    }
    if (server.kvMaxGiB) line(label(MsgId::LlmKvMemory) + L"  " + amount(*server.kvMaxGiB), Style::Memory);
    if (server.kvMaxTokens)
      line(label(MsgId::LlmKvTokens) + L"  " + number(*server.kvMaxTokens, 0) + L" " + label(MsgId::LlmTokens));
    if (server.contextUsed && server.contextSize)
      line(label(MsgId::ProcContext) + L"  " + number(*server.contextUsed, 0) + L" / " +
           number(*server.contextSize, 0) + L" " + label(MsgId::LlmTokens));
  }

  void scaledHeading(MsgId id, double maximum) {
    const auto scale = label(MsgId::MonScale) + L"  " + amount(maximum);
    heading(label(id), maximum > 0 && width(scale) + width(label(id)) + 2 < span ? scale : L"");
  }

  void models(const std::vector<ModelMemory::Footprint>& models) {
    if (models.empty()) return;
    double maximum = 0;
    for (const auto& m : models)
      maximum = std::max({maximum, m.vramPerGpuGiB.value_or(0), m.hostWeightsGiB.value_or(0)});
    scaledHeading(MsgId::MemoryModels, maximum);
    const auto size = [&](MsgId id, Value gib, Style style) {
      if (!gib) return;
      const auto value = amount(*gib);
      put(0, label(id), style);
      if (maximum > 0) meter(14, span - 26, 100 * (*gib / maximum), style);
      if (width(value) + width(label(id)) >= span) ++y;
      right(span, value, Style::Value);
      ++y;
    };
    for (const auto& m : models) {
      std::wstring details;
      if (m.parked && *m.parked) details = label(MsgId::MemoryParked);
      else if (m.serving) details = label(*m.serving ? MsgId::MemoryServing : MsgId::MemoryInactive);
      if (m.loads) details += L"   " + label(MsgId::MemoryLoads) + L" " + number(*m.loads, 0);
      if (m.unloads) details += L"   " + label(MsgId::MemoryUnloads) + L" " + number(*m.unloads, 0);
      const auto name = wideText(m.name);
      put(0, name, Style::Default);
      if (width(name) + width(details) < span) {
        right(span, details, Style::Muted);
        ++y;
      } else {
        ++y;
        std::wstring_view remaining(details);
        while (!remaining.empty()) line(takeWrappedLine(remaining, span));
      }
      size(MsgId::MemoryCard, m.vramPerGpuGiB, Style::Gpu);
      size(MsgId::MemoryHost, m.hostWeightsGiB, Style::Cpu);
    }
  }

  void buffers(const ModelMemory& memory) {
    if (memory.buffers.empty()) return;
    // Table and stacked bars use the same ordered categories. All backends
    // share one scale so the lengths compare reported sizes, not percentages.
    int nameWidth = 0;
    double maximum = 0;
    for (const auto& [name, sizes] : memory.buffers) {
      nameWidth = std::max(nameWidth, static_cast<int>(name.size()));
      double total = 0;
      for (const auto& [_, size] : sizes) total += size;
      maximum = std::max(maximum, total);
    }
    scaledHeading(MsgId::MemoryBuffers, maximum);
    constexpr int column = 12;
    constexpr int columnsWidth = std::size(parts) * column;
    const int start = nameWidth + 1;
    const bool table = span >= columnsWidth + start + 8;
    const int chart = std::max(0, span - start - (table ? columnsWidth : 0));
    if (table) {
      int x = span - columnsWidth;
      for (const auto& part : parts) {
        x += column;
        right(x, std::wstring(1, part.glyph) + L" " + label(part.name), part.style);
      }
      ++y;
    }
    for (const auto& [name, sizes] : memory.buffers) {
      put(0, wideText(name), Style::Default);
      int previous = 0, x = span - columnsWidth;
      double cumulative = 0;
      for (const auto& part : parts) {
        x += column;
        const auto it = sizes.find(part.kind);
        if (it == sizes.end()) {
          if (table) right(x, L"—", Style::Muted);
          continue;
        }
        cumulative += it->second;
        const int end = maximum > 0 ? static_cast<int>(std::round(cumulative / maximum * chart)) : 0;
        put(start + previous, std::wstring(end - previous, part.glyph), part.style);
        previous = end;
        if (table) right(x, amount(it->second), part.style);
      }
      ++y;
      if (!table) {
        for (const auto& part : parts) {
          if (const auto it = sizes.find(part.kind); it != sizes.end()) {
            line(std::wstring(1, part.glyph) + L" " + label(part.name) + L"  " + amount(it->second), part.style);
          }
        }
      }
    }
  }

  void layers(const ModelMemory& memory) {
    if (memory.layers.empty() && !memory.offloaded) return;
    std::wstring count;
    if (memory.offloaded) {
      const auto [gpu, total] = *memory.offloaded;
      count = label(MsgId::MemoryOffload) + L"  " + std::to_wstring(gpu) + L" / " + std::to_wstring(total);
    }
    heading(label(MsgId::MemoryLayers), count);
    if (memory.layers.empty()) {
      hint(MsgId::MemoryVerbose);
      return;
    }
    // Only join explicitly consecutive assignments. Missing layer numbers
    // are gaps, including when we attached in the middle of a load.
    const unsigned n = std::max(memory.layers.rbegin()->first + 1,
                                memory.offloaded ? memory.offloaded->second : 0u);
    for (auto it = memory.layers.begin(); it != memory.layers.end();) {
      const auto& [first, backend] = *it;
      auto last = first;
      while (++it != memory.layers.end() && it->first == last + 1 && it->second == backend) ++last;
      const auto range = std::to_wstring(first) + (first == last ? L"" : L"–" + std::to_wstring(last));
      const auto style = backend == "CPU" ? Style::Cpu : Style::Gpu;
      put(0, wideText(backend), style);
      const int size = span - 25;
      if (size >= 6) {
        const int start = static_cast<int>(first * size / n);
        const int end = std::max(start + 1, static_cast<int>((last + 1) * size / n));
        put(14, std::wstring(size, L'·'), Style::Track);
        put(14 + start, std::wstring(end - start, L'█'), style);
      }
      right(span, range, Style::Value);
      ++y;
    }
  }

  void events(const ModelMemory& memory) {
    if (memory.events.empty()) return;
    heading(label(MsgId::MemoryReports));
    for (auto it = memory.events.rbegin(); it != memory.events.rend(); ++it) {
      if (it->kind == Kind::Loading) line(label(MsgId::MemoryLoading), Style::Hot);
      else if (it->kind == Kind::Ready) line(label(MsgId::MemoryReady), Style::Gpu);
      else if (it->kind == Kind::Unloaded) line(label(MsgId::MemoryUnloaded), Style::Warning);
      else {
        for (const auto& part : parts) {
          if (part.kind != it->kind) continue;
          const auto value = amount(it->gib);
          const auto name = label(part.name);
          put(0, wideText(it->backend), Style::Default);
          const int x = span >= 34 ? 15 : static_cast<int>(it->backend.size()) + 1;
          put(x, name, part.style);
          if (x + width(name) + width(value) >= span) ++y;
          right(span, value, Style::Value);
          ++y;
        }
      }
    }
  }

  void layout(const TuiState& state, const Config& cfg, const DashboardSample& data, const InferenceTelemetry* server) {
    local(state, data, server);
    if (!cfg.inference.enabled) {
      ++y;
      line(label(MsgId::LlmDisabled));
      hint(MsgId::LlmSetup);
      return;
    }
    if (server) cache(*server);
    if (!server || server->memory.empty()) {
      ++y;
      hint(cfg.inference.logs ? MsgId::MemorySetup : MsgId::MemoryLogsOff);
      if (cfg.inference.logs) hint(MsgId::MemoryVerbose);
      return;
    }
    models(server->memory.models);
    buffers(server->memory);
    layers(server->memory);
    events(server->memory);
  }
};
}  // namespace

int memoryMapMaxScroll(const TuiState& state, const Config& cfg, const DashboardSample& data,
                       const InferenceTelemetry* server, const Viewport& vp) {
  Page page(vp.width);
  page.layout(state, cfg, data, server);
  return page.last(vp.height);
}

void renderMemoryMap(Frame& out, const TuiState& state, const Config& cfg, const DashboardSample& data,
                     const InferenceTelemetry* server) {
  Page page(out.width);
  page.layout(state, cfg, data, server);
  const int pad = Page::padding(out.width);
  const int last = page.last(out.height);
  const int scroll = std::min(state.llmScroll, last);
  std::wstring hint;
  if (last && page.span >= 32) {
    hint = label(MsgId::MonScroll) + L"  " + std::to_wstring(scroll + 1) + L"–" +
           std::to_wstring(scroll + out.height - 3) + L"/" + std::to_wstring(page.y);
  } else if (last && page.span >= 14) hint = L"↑↓";
  const int room = hint.empty() ? page.span : page.span - width(hint) - 1;
  std::wstring identity;
  if (server) {
    identity = wideText(server->engine);
    if (!server->model.empty()) identity += L"  " + wideText(server->model);
    if (server->pid) appendIfFits(identity, L"PID " + std::to_wstring(server->pid), room);
    if (!server->address.empty()) appendIfFits(identity, wideText(server->address), room);
    appendIfFits(identity, wideText(server->source), room);
  } else if (cfg.inference.enabled) identity = label(MsgId::MonNoServer);
  if (room > 0) drawText(out, pad, 1, clipToWidth(identity, room), Style::Default);
  if (!hint.empty() && room >= 0) drawText(out, pad + room + 1, 1, hint, Style::Muted);
  for (const auto& run : page.runs) {
    const int row = 2 + run.y - scroll;
    if (row >= 2 && row < out.height - 1) drawText(out, pad + run.x, row, run.text, run.style);
  }
}

}  // namespace aiz
