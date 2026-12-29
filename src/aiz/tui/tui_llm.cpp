#include "tui_widgets.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace aiz {
namespace {
using i18n::MsgId;
using Value = std::optional<double>;
std::wstring label(MsgId id) { return std::wstring(i18n::tr(id)); }
int width(std::wstring_view text) { return static_cast<int>(textWidth(text)); }

std::wstring number(double value, int digits = 0) {
  std::wostringstream out;
  out << std::fixed << std::setprecision(digits) << value;
  auto text = out.str();
  if (!digits) {
    for (int at = static_cast<int>(text.size()) - 3; at > 0; at -= 3) text.insert(at, 1, L',');
  }
  return text;
}

std::wstring rate(Value value) {
  return value ? number(*value, *value >= 1000 ? 0 : 1) + L" tok/s" : L"—";
}

std::wstring duration(double ms) {
  return ms >= 1000 ? number(ms / 1000, 2) + L" s" : number(ms, ms < 10 ? 2 : 1) + L" ms";
}

const DashboardSample& sample(const TuiState& state) {
  return state.llmFrozen ? *state.llmFrozen : static_cast<const DashboardSample&>(state);
}

std::size_t selected(const TuiState& state) {
  const auto& servers = sample(state).latest.inference;
  const auto it = std::find_if(servers.begin(), servers.end(), [&](const auto& s) { return s.id == state.llmServer; });
  return it == servers.end() ? 0 : static_cast<std::size_t>(it - servers.begin());
}

struct Column {
  Frame& frame;
  const CustomViewHistory& history;
  int x, span;

  void text(int y, const std::wstring& s, Style style = Style::Default) const {
    drawText(frame, x, y, clipToWidth(s, span), style);
  }

  // Keep the value and its unit together even if the label needs clipping.
  void pair(int y, const std::wstring& name, const std::wstring& value,
            Style style = Style::Value, bool section = false) const {
    const int room = span - width(value);
    if (room < 0) {
      text(y, name, Style::Muted);
      return;
    }
    const auto title = clipToWidth(name, std::max(0, room - 1));
    drawText(frame, x, y, title, section ? Style::Section : Style::Default);
    const int line = room - width(title) - 2;
    if (section && line > 0) drawText(frame, x + width(title) + 1, y, std::wstring(line, L'─'), Style::Track);
    drawText(frame, x + room, y, value, style);
  }

  void meter(int y, const std::wstring& name, Value percent, Style style,
             const std::wstring& value = {}) const {
    const auto amount = !value.empty() ? value : percent ? number(*percent, 1) + L"%" : L"—";
    pair(y, name, amount, style);
    const int start = name.empty() ? 0 : width(name) + 1;
    const int size = span - start - width(amount) - 1;
    if (size < 4 || !percent) return;
    drawText(frame, x + start, y, std::wstring(size, L'░'), Style::Track);
    drawHorizontalBarNoClear(frame, y, x + start, size, *percent, 100, style);
  }

  Value plot(int y, int height, const DashboardSeries* series, double scale, Style style, const Config& cfg) const {
    if (!series || height <= 0) return {};
    return drawDashboardHistory({frame, x, y, span, height}, history, cfg, *series, scale,
                                cfg.timelineGraphStyle, style);
  }

  void throughput(int y, int height, MsgId title, Value live, const DashboardSeries* series,
                  Style style, const Config& cfg) const {
    pair(y, label(title), rate(live), style, true);
    const double scale = dashboardRateScale(series ? series->maximumSeen : 0);
    const auto peak = plot(y + 1, height, series, scale, style, cfg);
    const auto window = label(MsgId::LlmHistory) + L" " +
                        number(cfg.timelineSamples * cfg.refreshMs / 1000.0) + L" s";
    const auto maximum = peak ? label(MsgId::LlmPeak) + L" " + rate(peak) : L"";
    pair(y + height + 1, window, maximum, Style::Muted);
  }
};

bool modelOnly(const InferenceTelemetry& s) {
  return s.source == "models" || s.source == "unavailable";
}

bool logOnly(const InferenceTelemetry& s) {
  return s.source == "file" || s.source == "journal";
}

// The same layout drives scrolling and rendering. A narrow terminal stacks
// cache data below throughput and totals below latency.
struct Layout {
  int pad, span, left, right, chart, cacheY, latencyY, totalsY, gpuY, gpuChart, gpuRows, end;
  bool split, stats;

  Layout(const TuiState& state, const InferenceTelemetry& s, Viewport vp) {
    pad = vp.width >= 44 ? 2 : 1;
    span = std::max(1, vp.width - 2 * pad);
    split = span >= 68;
    left = split ? (span - 3) / 2 : span;
    // Use the same time intervals in both columns, including at even widths.
    right = left;
    stats = s.meanFirstMs || s.meanTokenMs || s.meanQueueMs || s.meanRequestMs || s.requests ||
            s.promptTokens || s.outputTokens || s.preemptions;
    chart = split ? std::clamp((vp.height - (stats ? 18 : 12)) / 3, 2, 14) : 2;
    cacheY = split ? 0 : 2 * chart + 5;
    latencyY = cacheY + 2 * chart + 5;
    totalsY = latencyY + (split ? 0 : 6);
    gpuY = stats ? totalsY + 6 : latencyY;
    if (modelOnly(s) || logOnly(s)) gpuY = 4;
    const auto count = sample(state).latest.gpus.size();
    const auto focus = state.selectedGpu();
    const int devices = focus && *focus < count ? 1 : static_cast<int>(count);
    gpuChart = split ? std::clamp((vp.height - gpuY - 4) / std::max(1, devices) - 3, 0, 8) : 0;
    gpuRows = (split ? 3 : 5) + gpuChart;
    end = devices ? gpuY + devices * gpuRows - 1 : gpuY - 1;
  }

  int maxScroll(int height) const { return std::max(0, end - std::max(1, height - 4)); }
};

void cache(const Column& c, int y, int rows, const InferenceTelemetry& s, const InferenceHistory* history,
           const Config& cfg) {
  // llama.cpp can expose active slot buffers without a KV utilization gauge.
  // These are distinct quantities and must never share a history.
  const bool slots = !s.kvPct && s.contextUsed && s.contextSize && *s.contextSize > 0;
  const auto title = slots ? label(MsgId::ProcContext) :
      label(MsgId::LlmCache) + (s.kvType.empty() ? L"" : L" · " + wideText(s.kvType));
  const Value usage = slots ? Value{100 * *s.contextUsed / *s.contextSize} : s.kvPct;
  const Style accent = usage && *usage >= 95 ? Style::Warning : Style::Memory;
  c.pair(y, title, usage ? number(*usage, 1) + L"%" : L"—", accent, true);
  if (usage) {
    drawText(c.frame, c.x, y + 1, std::wstring(c.span, L'░'), Style::Track);
    drawHorizontalBarNoClear(c.frame, y + 1, c.x, c.span, *usage, 100, accent);
  }
  const int graph = slots ? 0 : rows - 8;
  c.plot(y + 2, graph, history ? &history->kv : nullptr, 100, Style::Memory, cfg);
  int line = y + graph + 2;
  int end = y + rows;
  if (s.draftAcceptedPct) c.meter(--end, label(MsgId::LlmDraft), s.draftAcceptedPct, Style::Inference);
  if (s.prefixHitPct) c.meter(--end, label(MsgId::LlmPrefix), s.prefixHitPct, Style::Incoming);
  const auto detail = [&](MsgId name, const std::wstring& value) {
    if (line < end) c.pair(line++, label(name), value);
  };
  if (s.kvMaxTokens) detail(MsgId::LlmKvTokens, number(*s.kvMaxTokens) + L" " + label(MsgId::LlmTokens));
  if (s.kvMaxGiB) detail(MsgId::LlmKvMemory, number(*s.kvMaxGiB, 2) + L" GiB");
  if (s.modelLimit) detail(MsgId::LlmLimit, number(*s.modelLimit));
  if (s.contextUsed && s.contextSize)
    detail(slots ? MsgId::LlmTokens : MsgId::ProcContext, number(*s.contextUsed) + L" / " + number(*s.contextSize));
  if (s.lastGeneration) detail(s.engine == "vLLM" ? MsgId::LlmLogAvg : MsgId::LlmDecode, rate(s.lastGeneration));
  if (s.lastPrompt) detail(MsgId::LlmLastPrompt, rate(s.lastPrompt));
}

void statistics(const Column& a, const Column& b, const Layout& l, const InferenceTelemetry& s) {
  int y = l.latencyY;
  a.pair(y++, label(MsgId::LlmMeans), L"", Style::Muted, true);
  const auto mean = [&](MsgId id, Value value) {
    a.pair(y++, label(id), value ? duration(*value) : L"—");
  };
  mean(MsgId::LlmFirst, s.meanFirstMs);
  mean(MsgId::LlmToken, s.meanTokenMs);
  mean(MsgId::LlmWait, s.meanQueueMs);
  mean(MsgId::LlmRequest, s.meanRequestMs);
  y = l.totalsY;
  b.pair(y++, label(MsgId::LlmTotals), L"", Style::Muted, true);
  const auto total = [&](MsgId id, Value value) {
    b.pair(y++, label(id), value ? number(*value) : L"—");
  };
  total(MsgId::LlmFinished, s.requests);
  total(MsgId::LlmInput, s.promptTokens);
  total(MsgId::LlmOutput, s.outputTokens);
  total(MsgId::LlmPreemptions, s.preemptions);
}

void localGpus(const Column& a, const Column& b, const Layout& l, const TuiState& state, const Config& cfg) {
  const auto& data = sample(state);
  const Column full{a.frame, data.customHistory, l.pad, l.span};
  const auto focus = state.selectedGpu();
  int y = l.gpuY;
  for (std::size_t i = 0; i < data.latest.gpus.size(); ++i) {
    if (focus && *focus < data.latest.gpus.size() && *focus != i) continue;
    const auto& gpu = data.latest.gpus[i];
    auto title = label(MsgId::LlmLocal) + L" " + std::to_wstring(i);
    if (i < state.gpuDeviceNames.size()) title += L"  " + wideText(state.gpuDeviceNames[i]);
    std::wstring detail;
    if (gpu.watts) detail = number(*gpu.watts) + L" W";
    if (gpu.tempC) appendIfFits(detail, number(displayTemperature(*gpu.tempC, cfg)) + (cfg.fahrenheit ? L"°F" : L"°C"), l.span);
    if (gpu.gpuClockMHz) appendIfFits(detail, std::to_wstring(*gpu.gpuClockMHz) + L" MHz", l.span);
    full.pair(y, title, l.split ? detail : L"", Style::Thermal, true);
    const bool clients = !gpu.utilPct && gpu.clientBusyPct.has_value();
    a.meter(y + 1, clients ? L"GPU clients" : L"GPU", clients ? gpu.clientBusyPct : gpu.utilPct, Style::Gpu);
    std::wstring memory;
    if (gpu.vramUsedGiB && gpu.vramTotalGiB)
      memory = number(*gpu.vramUsedGiB, 1) + L" / " + number(*gpu.vramTotalGiB, 1) + L" GiB";
    b.meter(y + (l.split ? 1 : 2), L"VRAM", gpu.vramPercent(), Style::Memory, memory);
    if (!l.split) full.text(y + 3, detail, Style::Thermal);
    if (l.gpuChart && i < data.customHistory.gpus.size()) {
      const auto& history = data.customHistory.gpus[i];
      a.plot(y + 2, l.gpuChart, &history.usage, 100, Style::Gpu, cfg);
      b.plot(y + 2, l.gpuChart, &history.vram, 100, Style::Memory, cfg);
    }
    y += l.gpuRows;
  }
}

}  // namespace

void handleLlmCommand(TuiState& state, const Config& cfg, Command cmd, const Viewport& vp) {
  const bool memory = state.screen == Screen::MemoryMap;
  if (cmd == Command::Toggle) {
    if (state.llmFrozen) state.llmFrozen.reset();
    else if (memory || !state.latest.inference.empty()) state.llmFrozen = static_cast<const DashboardSample&>(state);
    return;
  }
  const auto& servers = sample(state).latest.inference;
  if (servers.empty() && !memory) return;
  const auto index = selected(state);
  if (!servers.empty() && (cmd == Command::Left || cmd == Command::Right)) {
    const auto next = (index + (cmd == Command::Right ? 1 : servers.size() - 1)) % servers.size();
    state.llmServer = servers[next].id;
    state.llmScroll = 0;
    return;
  }
  const int page = std::max(1, vp.height - 5);
  const int step = cmd == Command::Up ? -1 : cmd == Command::Down ? 1 :
                   cmd == Command::CustomPageUp ? -page : cmd == Command::CustomPageDown ? page : 0;
  if (!step) return;
  const int last = memory ? memoryMapMaxScroll(state, cfg, sample(state), servers.empty() ? nullptr : &servers[index], vp)
                          : Layout(state, servers[index], vp).maxScroll(vp.height);
  state.llmScroll = std::clamp(std::min(last, state.llmScroll) + step, 0, last);
}

void renderLlm(Frame& out, const TuiState& state, const Config& cfg) {
  const auto& data = sample(state);
  const auto& servers = data.latest.inference;
  const auto index = selected(state);
  const int w = out.width, h = out.height;
  const int pad = w >= 44 ? 2 : 1;
  const Column full{out, data.customHistory, pad, std::max(1, w - 2 * pad)};
  const bool ready = cfg.inference.enabled && !servers.empty();
  const bool memory = state.dashboard() == Screen::MemoryMap;
  auto title = memory ? label(MsgId::MemoryMap) : L"LLM";
  if (w >= 34) title = L"AI-Z  " + title;
  if (state.llmFrozen) title += L"  " + label(MsgId::ProcPaused);
  full.text(0, title, state.llmFrozen ? Style::Warning : Style::Hot);
  int right = w - pad;
  const auto action = [&](const std::wstring& shortcut) {
    const int start = right - width(shortcut) - 2;
    if (start < pad + width(title) + 1) return;
    drawText(out, start, 0, L" " + shortcut + L" ", Style::FooterBlock);
    right = start - 1;
  };
  if (!state.editingSettings()) {
    action(w < 32 ? L"V" : L"V " + label(MsgId::LlmSources));
    if (ready && servers.size() > 1)
      action(L"←→ " + label(MsgId::LlmServers) + L" " + std::to_wstring(index + 1) + L"/" + std::to_wstring(servers.size()));
    if ((ready || memory) && data.latest.gpus.size() > 1) action(L"Tab GPU");
    if (ready || memory) action(L"Space " + label(state.llmFrozen ? MsgId::ProcResume : MsgId::ProcPause));
  }
  if (memory) {
    renderMemoryMap(out, state, cfg, data, ready ? &servers[index] : nullptr);
    return;
  }
  if (!ready) {
    full.text(2, label(cfg.inference.enabled ? MsgId::MonNoServer : MsgId::LlmDisabled), Style::Section);
    full.text(4, label(MsgId::LlmSetup));
    full.text(5, label(MsgId::LlmSupported), Style::Muted);
    return;
  }

  const auto& s = servers[index];
  const Layout l(state, s, {w, h});
  const auto it = data.customHistory.inference.find(s.id);
  const auto* history = it == data.customHistory.inference.end() ? nullptr : &it->second;
  std::wstring identity = wideText(s.model.empty() ? s.engine : s.model);
  std::wstring work;
  if (s.active) work = label(MsgId::LlmActive) + L" " + number(*s.active);
  if (s.queued) appendIfFits(work, label(MsgId::LlmQueued) + L" " + number(*s.queued), full.span);
  const int room = full.span - width(work) - 1;
  if (!s.model.empty() && !appendIfFits(identity, wideText(s.engine), room))
    full.text(2, wideText(s.engine), Style::Muted);
  if (s.pid) appendIfFits(identity, L"PID " + std::to_wstring(s.pid), room);
  if (!s.address.empty()) appendIfFits(identity, wideText(s.address), room);
  full.pair(1, identity, work, s.queued && *s.queued > 0 ? Style::Hot : Style::Value);

  Frame body;
  body.resize(w, l.end);
  const Column a{body, data.customHistory, l.pad, l.left};
  const Column b{body, data.customHistory, l.pad + l.span - l.right, l.right};
  const Column row{body, data.customHistory, l.pad, l.span};
  if (modelOnly(s)) {
    row.text(1, label(s.source == "models" ? MsgId::LlmModelOnly : MsgId::LlmOffline), Style::Muted);
    if (s.source == "unavailable") row.text(2, label(MsgId::LlmSetup));
  } else if (logOnly(s)) {
    row.pair(1, label(s.engine == "vLLM" ? MsgId::LlmLogAvg : MsgId::LlmDecode), rate(s.lastGeneration));
    row.pair(2, label(MsgId::LlmLastPrompt), rate(s.lastPrompt));
  } else {
    a.throughput(0, l.chart, MsgId::LlmGeneration, s.generation, history ? &history->generation : nullptr,
                 Style::Inference, cfg);
    a.throughput(l.chart + 2, l.chart, MsgId::LlmPrefill, s.prompt, history ? &history->prompt : nullptr,
                 Style::Incoming, cfg);
    cache(b, l.cacheY, 2 * l.chart + 4, s, history, cfg);
    if (l.stats) statistics(a, b, l, s);
  }
  localGpus(a, b, l, state, cfg);
  const int scroll = std::min(l.maxScroll(h), state.llmScroll);
  for (int y = 0; y < h - 4 && y + scroll < body.height; ++y)
    std::copy_n(&body.at(0, y + scroll), w, &out.at(0, 3 + y));
  if (l.maxScroll(h) && h >= 5) {
    const auto hint = label(MsgId::MonScroll) + L"  " + std::to_wstring(scroll + 1) + L"–" +
                      std::to_wstring(scroll + h - 4) + L"/" + std::to_wstring(l.end);
    drawText(out, std::max(0, w - pad - width(hint)), 2, hint, Style::Muted);
  }
}

}  // namespace aiz
