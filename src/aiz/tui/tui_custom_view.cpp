#include "tui_widgets.h"

#include <aiz/i18n.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace aiz {
std::wstring wideText(std::string_view text) {
  std::wstring out;
  for (std::size_t i = 0; i < text.size();) {
    const auto first = static_cast<unsigned char>(text[i++]);
    unsigned int ch = first;
    int extra = 0;
    if (first >= 0xC2 && first <= 0xF4) {
      extra = first < 0xE0 ? 1 : (first < 0xF0 ? 2 : 3);
      ch &= (1u << (6 - extra)) - 1;
    } else if (first >= 0x80) {
      ch = 0xFFFD;
    }
    for (int j = 0; j < extra; ++j) {
      if (i == text.size() || (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
        ch = 0xFFFD;
        break;
      }
      ch = (ch << 6) | (static_cast<unsigned char>(text[i++]) & 0x3F);
    }
    if (ch < 32 || (ch >= 127 && ch <= 159)) ch = ' ';
    if (ch > 0x10FFFF || ch == kWideContinuation || (ch >= 0xD800 && ch <= 0xDFFF) ||
        ch > static_cast<unsigned int>(std::numeric_limits<wchar_t>::max())) ch = 0xFFFD;
    out.push_back(static_cast<wchar_t>(ch));
  }
  return out;
}

namespace {

namespace msg = i18n;
using msg::MsgId;

void line(Frame& frame, int x, int y, int width, std::wstring_view text, Style style = Style::Value) {
  if (width > 0) drawText(frame, x, y, clipToWidth(text, static_cast<std::size_t>(width)), style);
}

std::wstring numberText(double value, std::string_view unit = {}) {
  char number[64]{};
  std::snprintf(number, sizeof(number), "%.1f", value);
  return wideText(std::string(number) + ((unit.empty() || unit == "%") ? "" : " ") + std::string(unit));
}

struct Binding {
  std::size_t gpu = 0;
  std::size_t core = 0;
  std::size_t llm = 0;
};

struct Reading {
  std::optional<double> number;
  std::string_view unit;
  std::string text;
};

Reading readMetric(const TuiState& state, ViewMetric metric, Binding binding) {
  const auto& latest = state.latest;
  const auto* gpu = binding.gpu < latest.gpus.size() && binding.gpu < state.customGpuCount
      ? &latest.gpus[binding.gpu] : nullptr;
  const auto* llm = binding.llm < latest.inference.size() ? &latest.inference[binding.llm] : nullptr;
  const auto* core = binding.core < latest.cpuCores.size() ? &latest.cpuCores[binding.core] : nullptr;
  const auto number = [](std::optional<double> value, std::string_view unit) -> Reading {
    return {value, unit, {}};
  };
  const auto sample = [&](const std::optional<Sample>& value) -> Reading {
    return value ? number(value->value, value->unit) : Reading{};
  };
  const auto text = [](std::string value) -> Reading { return {{}, {}, std::move(value)}; };
  constexpr std::string_view degreesC = "\xC2\xB0" "C";
  switch (metric) {
    case ViewMetric::LlmEngine: return llm ? text(llm->engine) : Reading{};
    case ViewMetric::LlmModel: return llm ? text(llm->model) : Reading{};
    case ViewMetric::LlmSource: return llm ? text(llm->source) : Reading{};
    case ViewMetric::LlmGeneration: return llm ? number(llm->generation, "tok/s") : Reading{};
    case ViewMetric::LlmPrompt: return llm ? number(llm->prompt, "tok/s") : Reading{};
    case ViewMetric::LlmLastGeneration: return llm ? number(llm->lastGeneration, "tok/s") : Reading{};
    case ViewMetric::LlmLastPrompt: return llm ? number(llm->lastPrompt, "tok/s") : Reading{};
    case ViewMetric::LlmActive: return llm ? number(llm->active, "") : Reading{};
    case ViewMetric::LlmQueued: return llm ? number(llm->queued, "") : Reading{};
    case ViewMetric::LlmKv: return llm ? number(llm->kvPct, "%") : Reading{};
    case ViewMetric::LlmTtft: return llm ? number(llm->ttftMs, "ms") : Reading{};
    case ViewMetric::LlmContextUsed: return llm ? number(llm->contextUsed, "tokens") : Reading{};
    case ViewMetric::LlmContextSize: return llm ? number(llm->contextSize, "tokens") : Reading{};
    case ViewMetric::CpuUsage: return sample(latest.cpu);
    case ViewMetric::CpuHottestCore: return sample(latest.cpuMax);
    case ViewMetric::CpuCoreUsage: return core ? number(core->busyPct, "%") : Reading{};
    case ViewMetric::CpuCoreId:
      return core ? text((core->group ? std::to_string(core->group) + "," : "") + std::to_string(core->index))
                  : Reading{};
    case ViewMetric::CpuName: return text(state.cpuDevice);
    case ViewMetric::CpuTemperature:
      return latest.cpuTempsC.empty() ? Reading{} : number(latest.cpuTempsC.front(), degreesC);
    case ViewMetric::RamUsage: return sample(latest.ramPct);
    case ViewMetric::RamSummary: return latest.ramPct ? text(latest.ramText) : Reading{};
    case ViewMetric::GpuUsage: return gpu ? number(gpu->utilPct, "%") : Reading{};
    case ViewMetric::GpuPower: return gpu ? number(gpu->watts, "W") : Reading{};
    case ViewMetric::GpuVramUsage: return gpu ? number(gpu->vramPercent(), "%") : Reading{};
    case ViewMetric::GpuVramUsed: return gpu ? number(gpu->vramUsedGiB, "GiB") : Reading{};
    case ViewMetric::GpuVramTotal: return gpu ? number(gpu->vramTotalGiB, "GiB") : Reading{};
    case ViewMetric::GpuIndex:
      return binding.gpu < state.customGpuCount ? text(std::to_string(binding.gpu)) : Reading{};
    case ViewMetric::GpuName:
      return binding.gpu < state.customGpuCount && binding.gpu < state.gpuDeviceNames.size()
          ? text(state.gpuDeviceNames[binding.gpu]) : Reading{};
    case ViewMetric::GpuTemperature: return gpu ? number(gpu->tempC, degreesC) : Reading{};
    case ViewMetric::GpuClock: return gpu ? number(gpu->gpuClockMHz, "MHz") : Reading{};
    case ViewMetric::GpuMemoryActivity: return gpu ? number(gpu->memActivityPct, "%") : Reading{};
    case ViewMetric::GpuEncoderUsage: return gpu ? number(gpu->encoderUtilPct, "%") : Reading{};
    case ViewMetric::GpuDecoderUsage: return gpu ? number(gpu->decoderUtilPct, "%") : Reading{};
    case ViewMetric::GpuMemoryClock: return gpu ? number(gpu->memClockMHz, "MHz") : Reading{};
    case ViewMetric::GpuHotspot: return gpu ? number(gpu->hotspotC, degreesC) : Reading{};
    case ViewMetric::GpuMemTemp: return gpu ? number(gpu->memoryTempC, degreesC) : Reading{};
    case ViewMetric::GpuPowerLimit: return gpu ? number(gpu->powerLimitWatts, "W") : Reading{};
    case ViewMetric::GpuVoltage: return gpu ? number(gpu->voltageMv, "mV") : Reading{};
    case ViewMetric::GpuFanRpm: return gpu ? number(gpu->fanRpm, "RPM") : Reading{};
    case ViewMetric::GpuFanPct: return gpu ? number(gpu->fanPct, "%") : Reading{};
    case ViewMetric::GpuGttUsed: return gpu ? number(gpu->gttUsedGiB, "GiB") : Reading{};
    case ViewMetric::GpuGttTotal: return gpu ? number(gpu->gttTotalGiB, "GiB") : Reading{};
    case ViewMetric::GpuVideo: return gpu ? number(gpu->videoActivityPct, "%") : Reading{};
    case ViewMetric::GpuThrottled:
      return gpu && gpu->throttled ? text(*gpu->throttled ? "Yes" : "No") : Reading{};
    case ViewMetric::GpuEccCorrected:
      return gpu && gpu->eccCorrectable ? text(std::to_string(*gpu->eccCorrectable)) : Reading{};
    case ViewMetric::GpuEccUncorrected:
      return gpu && gpu->eccUncorrectable ? text(std::to_string(*gpu->eccUncorrectable)) : Reading{};
    case ViewMetric::GpuEccDeferred:
      return gpu && gpu->eccDeferred ? text(std::to_string(*gpu->eccDeferred)) : Reading{};
    case ViewMetric::GpuPcieRx: return gpu ? number(gpu->pcieRxMBps, "MB/s") : Reading{};
    case ViewMetric::GpuPcieTx: return gpu ? number(gpu->pcieTxMBps, "MB/s") : Reading{};
    case ViewMetric::GpuPcieLink: return gpu ? text(pcieLinkText(*gpu)) : Reading{};
    case ViewMetric::GpuPcieCapacity: return gpu ? number(gpu->pcieCapacityGBps(), "GB/s") : Reading{};
    case ViewMetric::GpuPcieTotal: return gpu ? number(gpu->pcieTotalGBps(), "GB/s") : Reading{};
    case ViewMetric::GpuPcieStatus: return gpu ? text(gpu->pcieStatus()) : Reading{};
    case ViewMetric::DiskRead: return sample(latest.diskRead);
    case ViewMetric::DiskWrite: return sample(latest.diskWrite);
    case ViewMetric::NetworkRx: return sample(latest.netRx);
    case ViewMetric::NetworkTx: return sample(latest.netTx);
  }
  return {};
}

const DashboardSeries* timelineFor(const TuiState& state, ViewMetric metric, Binding binding) {
  const auto& history = state.customHistory;
  const auto* gpu = binding.gpu < state.customGpuCount && binding.gpu < history.gpus.size()
      ? &history.gpus[binding.gpu] : nullptr;
  switch (metric) {
    case ViewMetric::LlmGeneration:
    case ViewMetric::LlmPrompt: {
      if (binding.llm >= state.latest.inference.size()) return nullptr;
      auto it = history.inference.find(state.latest.inference[binding.llm].id);
      if (it == history.inference.end()) return nullptr;
      return metric == ViewMetric::LlmGeneration ? &it->second.generation : &it->second.prompt;
    }
    case ViewMetric::CpuUsage: return &history.cpu;
    case ViewMetric::CpuHottestCore: return &history.hottestCore;
    case ViewMetric::RamUsage: return &history.ram;
    case ViewMetric::GpuUsage: return gpu ? &gpu->usage : nullptr;
    case ViewMetric::GpuPower: return gpu ? &gpu->power : nullptr;
    case ViewMetric::GpuMemoryActivity: return gpu ? &gpu->memoryActivity : nullptr;
    case ViewMetric::GpuEncoderUsage: return gpu ? &gpu->encoderUsage : nullptr;
    case ViewMetric::GpuDecoderUsage: return gpu ? &gpu->decoderUsage : nullptr;
    case ViewMetric::GpuMemoryClock: return gpu ? &gpu->memoryClock : nullptr;
    case ViewMetric::GpuHotspot: return gpu ? &gpu->hotspotC : nullptr;
    case ViewMetric::GpuMemTemp: return gpu ? &gpu->memoryTempC : nullptr;
    case ViewMetric::GpuVoltage: return gpu ? &gpu->voltageMv : nullptr;
    case ViewMetric::GpuFanRpm: return gpu ? &gpu->fanRpm : nullptr;
    case ViewMetric::GpuFanPct: return gpu ? &gpu->fanPct : nullptr;
    case ViewMetric::GpuGttUsed: return gpu ? &gpu->gttUsedGiB : nullptr;
    case ViewMetric::GpuVideo: return gpu ? &gpu->videoActivityPct : nullptr;
    case ViewMetric::GpuPcieRx: return gpu ? &gpu->pcieRx : nullptr;
    case ViewMetric::GpuPcieTx: return gpu ? &gpu->pcieTx : nullptr;
    case ViewMetric::GpuPcieTotal: return gpu ? &gpu->pcieTotal : nullptr;
    case ViewMetric::DiskRead: return &history.diskRead;
    case ViewMetric::DiskWrite: return &history.diskWrite;
    case ViewMetric::NetworkRx: return &history.networkRx;
    case ViewMetric::NetworkTx: return &history.networkTx;
    default: return nullptr;
  }
}

struct CustomCanvas {
  Frame& frame;
  int first;
  int last;
  Style labelStyle;
  const CustomViewHistory* overviewHistory;

  bool visible(int y, int height = 1) const { return y < last && y + height > first; }
  int screenY(int y) const { return y - first + 1; }

  void text(int x, int y, int w, std::wstring_view content, Style style = Style::Value) const {
    if (visible(y)) line(frame, x, screenY(y), w, content, style);
  }

  bool showScale(int w, int height) const { return overviewHistory && w >= 36 && height >= 4; }

  void graph(int x, int y, int w, int height, const Timeline& history, double maxValue,
             const Config& cfg, TimelineGraphStyle style, Style accent, bool percent = false) const {
    if (!visible(y, height) || w <= 0) return;
    if (showScale(w, height)) {
      const auto upper = percent ? L"100%" : numberText(maxValue);
      const int axis = std::max(7, static_cast<int>(upper.size()) + 1);
      for (int row = 0; row < height; ++row) {
        std::wstring tick;
        if (row == 0) tick = upper;
        else if (row == height - 1) tick = percent ? L"0%" : L"0";
        else if (height >= 7 && row == height / 2 && height % 2 == 1)
          tick = percent ? L"50%" : numberText(maxValue / 2);
        const int length = static_cast<int>(tick.size());
        text(x + axis - length - 1, y + row, length, tick, Style::Muted);
        text(x + axis, y + row, 1, tick.empty() ? L"│" : L"┤", Style::Muted);
      }
      x += axis + 1;
      w -= axis + 1;
    }
    if (w <= 0) return;
    Frame chart;
    chart.resize(w, height);
    if (overviewHistory) {
      drawOverviewHistory(chart, *overviewHistory, cfg, history, maxValue, style, accent);
    } else {
      const int window = std::clamp(cfg.timelineSamples, 1u, 4096u);
      drawScrollingBars(chart, 0, 0, height, w, history, maxValue, window, cfg.timelineAgg, style, accent, true);
    }
    for (int row = 0; row < height; ++row) {
      if (!visible(y + row)) continue;
      for (int col = 0; col < w; ++col)
        frame.at(x + col, screenY(y + row)) = chart.at(col, row);
    }
  }

  void heading(int x, int y, int w, std::wstring_view content) const {
    if (!visible(y) || w <= 0) return;
    text(x, y, w, content, labelStyle);
    const auto size = textWidth(content) + 1;
    if (size < static_cast<std::size_t>(w)) {
      const auto offset = static_cast<int>(size);
      text(x + offset, y, w - offset, std::wstring(static_cast<std::size_t>(w - offset), L'\u2500'), Style::Section);
    }
  }
};

void paintWidget(const CustomCanvas& canvas, const TuiState& state, const Config& cfg, const ViewNode& node,
                 Binding binding, int x, int y, int w) {
  const auto label = wideText(node.label);
  if (node.type == ViewWidget::Text) {
    canvas.text(x, y, w, label, Style::Section);
    return;
  }
  if (node.type == ViewWidget::ProcessTable) {
    canvas.heading(x, y++, w, label);
    const auto& entries = node.sortByRam ? state.customRamProcesses : state.customCpuProcesses;
    if (entries.empty()) {
      canvas.text(x, y, w, msg::tr(MsgId::CustomUnavailable));
      return;
    }
    const bool showBoth = w >= 34;
    std::wstring header = node.sortByRam ? L"RAM MiB " : L"CPU %  ";
    if (showBoth) header += node.sortByRam ? L"CPU %  " : L"RAM MiB ";
    header += L"PID    ";
    header += msg::tr(MsgId::CustomProcessName);
    canvas.text(x, y++, w, header, Style::Section);
    const int count = std::min(node.processRows, static_cast<int>(entries.size()));
    for (int i = 0; i < count; ++i) {
      const auto& entry = entries[static_cast<std::size_t>(i)];
      const auto cpu = numberText(entry.cpuPct);
      const auto ram = numberText(static_cast<double>(entry.ramBytes) / (1024.0 * 1024.0));
      const auto pad = [](const std::wstring& value, std::size_t width) {
        const auto size = value.size();
        return value + std::wstring(size < width ? width - size : 1, L' ');
      };
      auto prefix = node.sortByRam ? pad(ram, 8) : pad(cpu, 7);
      if (showBoth) prefix += node.sortByRam ? pad(cpu, 7) : pad(ram, 8);
      canvas.text(x, y++, w, prefix + pad(std::to_wstring(entry.pid), 7) + wideText(entry.name));
    }
    return;
  }

  auto reading = readMetric(state, node.metric, binding);
  if (canvas.overviewHistory && node.metric == ViewMetric::RamSummary && state.latest.ram) {
    const auto& ram = *state.latest.ram;
    reading.text = ramAmount(ram.usedGiB, ram.totalGiB, w - static_cast<int>(textWidth(label)) - 2);
  }
  const bool convert = cfg.fahrenheit && reading.unit == "\xC2\xB0" "C";
  if (convert) {
    if (reading.number) reading.number = displayTemperature(*reading.number, cfg);
    reading.unit = "\xC2\xB0" "F";
  }
  const bool hasNumber = reading.number && std::isfinite(*reading.number);
  const auto value = hasNumber ? numberText(*reading.number, reading.unit)
      : reading.text.empty() ? std::wstring(msg::tr(MsgId::CustomUnavailable)) : wideText(reading.text);
  const auto title = label + L": " + value;
  const auto accent = metricAccent(cfg, node.metric);
  if (node.type == ViewWidget::Value || node.type == ViewWidget::Bar) {
    const auto valueStyle = accent == Style::Default ? Style::Value :
        hasNumber || !reading.text.empty() ? accent : Style::Muted;
    canvas.text(x, y, w, title, valueStyle);
    canvas.text(x, y, w, label, canvas.labelStyle);
    if (node.type == ViewWidget::Bar && hasNumber && canvas.visible(y)) {
      const auto titleWidth = static_cast<int>(textWidth(title));
      const int offset = titleWidth + 2;
      if (w - offset >= 2) {
        const auto track = accent == Style::Default ? Style::Section : Style::Track;
        for (int i = offset; i < w; ++i) {
          auto& cell = canvas.frame.at(x + i, canvas.screenY(y));
          cell = Cell{node.segmented ? L'\u2502' : L'\u2591', static_cast<std::uint16_t>(track)};
        }
        drawHorizontalBarNoClear(canvas.frame, canvas.screenY(y), x + offset, w - offset,
                                 *reading.number, 100.0, accent, node.segmented);
      }
    }
    return;
  }

  const auto* series = timelineFor(state, node.metric, binding);
  const Timeline* history = series;
  std::optional<Timeline> converted;
  if (history && convert) {
    converted.emplace(history->capacity());
    for (const auto sample : history->values()) converted->push(displayTemperature(sample, cfg));
    history = &*converted;
  }
  const bool percent = isPercentViewMetric(node.metric);
  const auto sampleWindow = std::clamp(cfg.timelineSamples, 1u, 4096u);
  const double peak = history && !percent ? history->maxLast(sampleWindow) : 0;
  double maxValue = percent ? 100.0 : std::max(1.0, peak);
  if (canvas.overviewHistory && series && !percent)
    maxValue = dashboardRateScale(series->maximumSeen);
  auto heading = title;
  if (state.dashboard() == Screen::Overview && node.metric == ViewMetric::CpuUsage) {
    const auto hottest = busiestCpu(state.latest);
    if (!hottest.empty()) {
      auto suffix = L"   " + std::wstring(msg::tr(MsgId::MonBusiest)) + L" " + hottest;
      if (textWidth(heading + suffix) > static_cast<std::size_t>(w)) suffix = L"  " + hottest;
      if (textWidth(heading + suffix) <= static_cast<std::size_t>(w)) heading += suffix;
    }
  }
  if (!percent && !canvas.showScale(w, node.height) && std::isfinite(peak) &&
      peak >= 0 && history && history->size() != 0) {
    const auto suffix = L" / " + numberText(maxValue, reading.unit);
    if (textWidth(heading) + textWidth(suffix) <= static_cast<std::size_t>(w)) heading += suffix;
  }
  canvas.heading(x, y, w, heading);
  if (accent != Style::Default) {
    const auto offset = static_cast<int>(textWidth(label));
    canvas.text(x + offset, y, w - offset, std::wstring_view(heading).substr(label.size()),
                hasNumber ? accent : Style::Muted);
  }
  int height = node.height;
  if (canvas.overviewHistory && node.metric == ViewMetric::CpuUsage && canvas.visible(y + height))
    height -= drawOverviewCores(canvas.frame, canvas.screenY(y + height), height - 3, state, cfg);
  if (history) canvas.graph(x, y + 1, w, height, *history, maxValue, cfg,
                            node.graphStyle.value_or(TimelineGraphStyle::Braille), accent, percent);
}

bool hasGenerationChart(const InferenceTelemetry& server) {
  return server.engine != "Ollama" && server.source != "unavailable" &&
         server.source != "file" && server.source != "journal";
}

int inferencePanel(const CustomCanvas* canvas, const TuiState& state, const Config& cfg,
                   int x, int top, int width, int graphHeight) {
  if (!cfg.inference.enabled) return 0;
  int y = top;
  for (std::size_t i = 0; i < state.latest.inference.size(); ++i) {
    const auto& server = state.latest.inference[i];
    std::wstring title = L"LLM  " + wideText(server.engine);
    if (server.pid) title += L"  PID " + std::to_wstring(server.pid);
    if (!server.model.empty()) title += L"  " + wideText(server.model);
    const auto detail = L"  " + wideText(server.address) + L"  [" + wideText(server.source) + L"]";
    if (textWidth(title + detail) <= static_cast<std::size_t>(width)) title += detail;
    if (canvas) canvas->heading(x, y, width, title);
    ++y;
    if (server.engine == "Ollama" || server.source == "unavailable") continue;

    std::wstring rates = L"Generation  ";
    rates += server.generation ? numberText(*server.generation, "tok/s") : L"N/A";
    // Keep units and numbers together. A partial token count or rate can be
    // mistaken for a much smaller reading on short lines.
    const auto append = [width](std::wstring& line, const std::wstring& part) {
      return appendIfFits(line, part, width);
    };
    if (server.prompt && (!server.lastPrompt || *server.prompt > 0))
      append(rates, L"Prompt  " + numberText(*server.prompt, "tok/s"));
    if (server.lastGeneration)
      append(rates, (server.engine == "vLLM" ? L"Log avg  " : L"Last  ") + numberText(*server.lastGeneration, "tok/s"));
    if (server.lastPrompt)
      append(rates, (server.engine == "vLLM" ? L"Log prompt  " : L"Last prompt  ") + numberText(*server.lastPrompt, "tok/s"));
    if (canvas) canvas->text(x, y, width, rates);
    ++y;
    std::wstring extra;
    const auto whole = [](double n) {
      char buffer[64]{};
      std::snprintf(buffer, sizeof(buffer), "%.0f", n);
      return wideText(buffer);
    };
    if (server.active) append(extra, L"Active  " + whole(*server.active));
    if (server.queued) append(extra, L"Queued  " + whole(*server.queued));
    if (server.kvPct) append(extra, L"KV cache  " + numberText(*server.kvPct, "%"));
    if (server.ttftMs) append(extra, L"TTFT  " + numberText(*server.ttftMs, "ms"));
    if (server.contextUsed && server.contextSize) {
      const auto used = whole(*server.contextUsed);
      const auto size = whole(*server.contextSize);
      if (!append(extra, L"Context  " + used + L" / " + size))
        append(extra, L"Ctx " + used + L"/" + size);
    }
    if (!extra.empty()) {
      if (canvas) canvas->text(x, y, width, extra);
      ++y;
    }
    const int height = state.dashboard() == Screen::Overview ? graphHeight : std::min(2, graphHeight);
    if (height <= 0 || !hasGenerationChart(server)) continue;
    if (canvas && canvas->visible(y, height) && width > 0) {
      const auto* history = timelineFor(state, ViewMetric::LlmGeneration, Binding{.llm = i});
      if (history) {
        const auto window = std::clamp(cfg.timelineSamples, 1u, 4096u);
        const auto maximum = canvas->overviewHistory ? dashboardRateScale(history->maximumSeen)
                                                     : std::max(1.0, history->maxLast(window));
        canvas->graph(x, y, width, height, *history, maximum, cfg, TimelineGraphStyle::Braille,
                      metricAccent(cfg, ViewMetric::LlmGeneration));
      }
    }
    y += height;
  }
  return y - top;
}

// Coordinates are in the unscrolled dashboard. Only paint visible rows.
int layout(const ViewNode& node, const TuiState& state, const Config& cfg, const CustomCanvas* canvas,
           Binding binding, int x, int y, int w) {
  constexpr int gap = 2;
  if (node.type == ViewWidget::InferencePanel)
    return inferencePanel(canvas, state, cfg, x, y, w, node.height);
  if (node.type == ViewWidget::GpuVideoBars) {
    // Keep explicitly requested encoder/decoder metrics independent. Only
    // this widget changes which bars it draws for the current adapter.
    static const ViewNode video{.type = ViewWidget::Bar, .label = "Video (VCN)", .metric = ViewMetric::GpuVideo};
    static const ViewNode encoder{.type = ViewWidget::Bar, .label = "Encoder", .metric = ViewMetric::GpuEncoderUsage};
    static const ViewNode decoder{.type = ViewWidget::Bar, .label = "Decoder", .metric = ViewMetric::GpuDecoderUsage};
    if (binding.gpu < state.customGpuCount && binding.gpu < state.latest.gpus.size() &&
        state.latest.gpus[binding.gpu].hasCombinedVideoOnly()) {
      return layout(video, state, cfg, canvas, binding, x, y, w);
    }
    const int first = layout(encoder, state, cfg, canvas, binding, x, y, w);
    return first + layout(decoder, state, cfg, canvas, binding, x, y + first, w);
  }
  if (node.type == ViewWidget::Row || node.type == ViewWidget::Column) {
    const int heading = node.label.empty() ? 0 : 1;
    if (canvas && heading) canvas->heading(x, y, w, wideText(node.label));
    const int count = static_cast<int>(node.children.size());
    const bool horizontal = node.type == ViewWidget::Row && count > 0 &&
        w >= std::max(node.stackBelow, count * 8 + (count - 1) * gap);
    int height = heading;
    if (horizontal) {
      const int space = w - (count - 1) * gap;
      for (int i = 0; i < count; ++i) {
        const int from = i * space / count;
        const int to = (i + 1) * space / count;
        height = std::max(height, heading + layout(node.children[i], state, cfg, canvas, binding,
                                                  x + from + i * gap, y + heading, to - from));
      }
    } else {
      for (const auto& child : node.children) height += layout(child, state, cfg, canvas, binding, x, y + height, w);
    }
    return height;
  }
  if (node.type == ViewWidget::Repeat) {
    const bool gpu = node.repeat == ViewRepeat::Gpus;
    const bool llm = node.repeat == ViewRepeat::Inference;
    const auto count = static_cast<int>(gpu ? state.customGpuCount :
        llm ? state.latest.inference.size() : state.latest.cpuCores.size());
    if (llm && count == 0) return 0;
    if (count == 0) {
      if (canvas) canvas->text(x, y, w, msg::tr(gpu ? MsgId::CustomNoGpus : MsgId::CpuMetersUnavailable));
      return 1;
    }
    const int columns = std::min({count, node.maxColumns, std::max(1, (w + gap) / (node.minItemWidth + gap))});
    const int cellWidth = (w - (columns - 1) * gap) / columns;
    // GPU cards can have different video counters. Reserve the tallest
    // card's height so a shorter first card never clips the next row.
    int height = 0;
    for (int i = 0; i < (gpu ? count : 1); ++i) {
      auto item = binding;
      if (gpu) item.gpu = static_cast<std::size_t>(i);
      height = std::max(height, layout(node.children.front(), state, cfg, nullptr, item, x, y, cellWidth));
    }
    const int padding = height > 1 ? 1 : 0;
    const int stride = height + padding;
    const int rows = (count + columns - 1) / columns;
    if (canvas && stride > 0) {
      const int begin = std::clamp((canvas->first - y) / stride, 0, rows);
      const int end = std::clamp((canvas->last - y + stride - 1) / stride, begin, rows);
      for (int row = begin; row < end; ++row) {
        for (int column = 0; column < columns; ++column) {
          const int i = row * columns + column;
          if (i >= count) break;
          auto item = binding;
          (gpu ? item.gpu : llm ? item.llm : item.core) = static_cast<std::size_t>(i);
          layout(node.children.front(), state, cfg, canvas, item, x + column * (cellWidth + gap),
                 y + row * stride, cellWidth);
        }
      }
    }
    return rows * stride - padding;
  }

  const int height = node.type == ViewWidget::Timeline ? 1 + node.height
                   : node.type == ViewWidget::ProcessTable ? 2 + node.processRows : 1;
  if (canvas && canvas->visible(y, height)) paintWidget(*canvas, state, cfg, node, binding, x, y, w);
  return height;
}

}  // namespace

std::optional<std::size_t> configuredCustomView(const TuiState& state, const Config& cfg) {
  const auto& id = state.cycledCustomView.empty() ? cfg.customView : state.cycledCustomView;
  for (std::size_t i = 0; i < state.customViews.size(); ++i) {
    const auto& entry = state.customViews[i];
    if (entry.id == id && entry.definition) return i;
  }
  return std::nullopt;
}

std::optional<std::size_t> selectedCustomView(const TuiState& state, const Config& cfg) {
  if (const auto selected = configuredCustomView(state, cfg)) return selected;
  for (std::size_t i = 0; i < state.customViews.size(); ++i) {
    if (state.customViews[i].definition) return i;
  }
  return std::nullopt;
}

const ViewEntry* highlightedCustomView(const TuiState& state) {
  const auto index = static_cast<std::size_t>(state.customViewSel);
  if (index >= state.customViews.size() || !state.customViews[index].definition) return nullptr;
  return &state.customViews[index];
}

const ViewEntry* currentCustomEntry(const TuiState& state, const Config& cfg) {
  if (state.dashboard() == Screen::Overview) return &systemOverview();
  if (state.dashboard() == Screen::CustomPreview) return highlightedCustomView(state);
  if (state.overrideView && state.cycledCustomView.empty()) return nullptr;
  const auto selected = selectedCustomView(state, cfg);
  return selected ? &state.customViews[*selected] : nullptr;
}

struct DashboardLayout {
  int rows = 0;
  int gpuCount = 0;
  int gpuHeight = 0;
};

static void drawDashboard(const DashboardLayout& fit, const ViewDefinition& view, const TuiState& state,
                          const Config& cfg, const CustomCanvas& canvas) {
  int top = 0;
  const int width = canvas.frame.width;
  for (int i = 0; i < fit.gpuCount; ++i) {
    if (canvas.visible(top)) drawGpuSummary(canvas.frame, canvas.screenY(top), i, state, cfg);
    ++top;
    if (fit.gpuHeight && i < static_cast<int>(state.customHistory.gpus.size())) {
      canvas.graph(0, top, width, fit.gpuHeight, state.customHistory.gpus[i].usage, 100, cfg,
                   TimelineGraphStyle::Braille, metricAccent(cfg, ViewMetric::GpuUsage), true);
    }
    top += fit.gpuHeight;
  }
  layout(view.layout, state, cfg, &canvas, {}, 0, top, width);
}

// Adapt a copy after applying the saved settings so resizing never changes
// the preset, saved row counts or the option keys used by the view editor.
static void compactOverview(ViewNode& node, bool shortScreen) {
  if (node.type == ViewWidget::Timeline) {
    if (node.metric == ViewMetric::NetworkRx || node.metric == ViewMetric::NetworkTx)
      node.type = ViewWidget::Value;
    else if (node.metric == ViewMetric::CpuUsage && shortScreen)
      node.height = 1;
  }
  if (node.type == ViewWidget::InferencePanel && shortScreen) node.height = 0;
  for (auto& child : node.children) compactOverview(child, shortScreen);
}

// Disk rates become charts only once all four I/O graphs can have two
// rows each. In smaller spaces give the available rows to RX and TX first.
static void fitIoCharts(ViewNode& io, int rows) {
  int available = rows - 1 - static_cast<int>(io.children.size());  // Section and reading labels.
  int charts = available >= 8 ? 4 : available >= 2 ? 2 : 0;
  const bool includeDisk = charts == 4;
  for (auto& child : io.children) {
    const bool network = child.metric == ViewMetric::NetworkRx || child.metric == ViewMetric::NetworkTx;
    const bool disk = child.metric == ViewMetric::DiskRead || child.metric == ViewMetric::DiskWrite;
    if (!charts || !(network || (includeDisk && disk))) continue;
    child.type = ViewWidget::Timeline;
    child.height = available / charts;
    available -= child.height;
    --charts;
  }
}

static DashboardLayout fitDashboard(ViewDefinition& view, const TuiState& state, const Config& cfg,
                                    int width, int room) {
  DashboardLayout fit;
  const auto measure = [&](const ViewNode& node) {
    return layout(node, state, cfg, nullptr, {}, 0, 0, width);
  };
  if (state.dashboard() != Screen::Overview) {
    fit.rows = measure(view.layout);
    return fit;
  }

  const auto options = cfg.viewOptions.find(kSystemOverview);
  if (options == cfg.viewOptions.end() || !options->second.contains("hideGpus") || options->second.at("hideGpus") != 1)
    fit.gpuCount = static_cast<int>(state.latest.gpus.size());

  // Locate the enabled sections of the built-in preset after applying V.
  // User-authored views keep their original widget heights and row counts.
  ViewNode *cpu = nullptr, *inference = nullptr, *io = nullptr, *table = nullptr;
  bool stacked = false;
  for (auto& section : view.layout.children) {
    if (section.type == ViewWidget::Timeline && section.metric == ViewMetric::CpuUsage) cpu = &section;
    if (section.type == ViewWidget::InferencePanel) {
      inference = &section;
      inference->height = 2;
    }
    if (section.type != ViewWidget::Row) continue;
    stacked = width < section.stackBelow;
    for (auto& child : section.children) {
      if (child.type == ViewWidget::Column) io = &child;
      if (child.type == ViewWidget::ProcessTable) table = &child;
    }
  }
  const bool automatic = table && !table->processRows;
  if (automatic) table->processRows = 6;

  fit.rows = fit.gpuCount + measure(view.layout);
  if (fit.rows > room) {
    compactOverview(view.layout, room < 20 || stacked);
    fit.rows = fit.gpuCount + measure(view.layout);
  }
  if (fit.rows > room) return fit;

  // Grow the upper charts together. Reserve three shares for the lower
  // section, which contains several charts beside one process table.
  const int servers = inference && cfg.inference.enabled
      ? static_cast<int>(std::count_if(state.latest.inference.begin(), state.latest.inference.end(),
                                      hasGenerationChart)) : 0;
  const int upper = fit.gpuCount + servers + (cpu ? 1 : 0);
  int extra = room - fit.rows;
  const int share = extra / std::max(1, upper + (io || automatic ? 3 : 0));
  fit.gpuHeight = share;
  if (cpu) cpu->height += share;
  if (inference) inference->height += share;
  extra -= upper * share;

  if (automatic && (stacked || !io)) {
    const int more = std::min(32 - table->processRows, io ? extra / 3 : extra);
    table->processRows += more;
    extra -= more;
  }
  if (io) {
    int rows = measure(*io);
    if (table && !stacked) rows = std::max(rows, measure(*table));
    rows += extra;
    if (automatic && !stacked) table->processRows = std::clamp(rows - 2, 1, 32);
    fitIoCharts(*io, rows);
  } else if (cpu) {
    cpu->height += extra;
  }
  fit.rows = fit.gpuCount * (1 + fit.gpuHeight) + measure(view.layout);
  return fit;
}

int maxCustomScroll(const TuiState& state, const Config& cfg, const Viewport& vp) {
  auto view = activeCustomView(state, cfg);
  if (!view || vp.width <= 0) return 0;
  const auto rows = fitDashboard(*view, state, cfg, vp.width, vp.height - 3).rows;
  return std::max(0, rows - std::max(0, vp.height - 3));
}

void renderCustomView(Frame& frame, const TuiState& state, const Config& cfg, int headerWidth) {
  auto view = activeCustomView(state, cfg);
  if (!view) {
    if (frame.height >= 3) line(frame, 0, 1, frame.width, msg::tr(MsgId::CustomNoViews), Style::Warning);
    return;
  }
  const bool preview = state.dashboard() == Screen::CustomPreview;
  const bool overview = state.dashboard() == Screen::Overview;
  std::wstring heading;
  if (preview) {
    int total = 0;
    int position = 0;
    for (std::size_t i = 0; i < state.customViews.size(); ++i) {
      if (!state.customViews[i].definition) continue;
      ++total;
      if (i <= static_cast<std::size_t>(state.customViewSel)) position = total;
    }
    heading = std::wstring(msg::tr(MsgId::CustomPreviewTitle)) + L" " +
              std::to_wstring(position) + L"/" + std::to_wstring(total);
  } else if (overview) {
    heading = L"AI-Z  " + std::wstring(msg::tr(MsgId::Overview));
    if (textWidth(heading) > static_cast<std::size_t>(headerWidth)) heading = msg::tr(MsgId::OverviewShort);
  } else {
    heading = msg::tr(MsgId::FooterViewCustom);
  }
  if (!overview) {
    const auto title = wideText(view->title);
    if (!preview && textWidth(heading) + 3 + textWidth(title) > static_cast<std::size_t>(headerWidth))
      heading = title;
    else
      heading += L" | " + title;
  }
  line(frame, 0, 0, headerWidth, heading, Style::Header);
  if (frame.height < 3) return;
  const int bodyRows = frame.height - (state.editingSettings() ? 1 : 3);
  const auto fit = fitDashboard(*view, state, cfg, frame.width, bodyRows);
  const int total = fit.rows;
  const int maxScroll = std::max(0, total - bodyRows);
  const int scroll = std::clamp(state.customScroll, 0, maxScroll);
  if (bodyRows > 0) {
    const CustomCanvas canvas{frame, scroll, scroll + bodyRows, metricNameStyle(cfg),
                              overview ? &state.customHistory : nullptr};
    drawDashboard(fit, *view, state, cfg, canvas);
    if (!total) line(frame, 0, 1, frame.width, msg::tr(MsgId::SettingsEmpty), Style::Muted);
  }
  if (state.editingSettings()) return;
  if (!preview && !overview && !state.overrideView && !configuredCustomView(state, cfg)) {
    line(frame, 0, frame.height - 2, frame.width, msg::tr(MsgId::CustomFallback), Style::Warning);
  } else if (overview || preview) {
    if (preview || maxScroll)
      line(frame, 0, frame.height - 2, frame.width,
           msg::tr(preview ? MsgId::CustomPreviewHint : MsgId::SettingsScroll), Style::Section);
  } else {
    const auto width = static_cast<std::size_t>(frame.width);
    std::wstring hint(msg::tr(MsgId::CustomConfigHint));
    if (textWidth(hint) + (maxScroll ? 5 : 0) > width) hint = L"4   I";
    if (maxScroll) {
      const auto scrollHint = msg::tr(MsgId::CustomScrollHint);
      hint += L"   ";
      hint += textWidth(hint) + textWidth(scrollHint) <= width ? scrollHint : L"↑↓";
    }
    line(frame, 0, frame.height - 2, frame.width, hint, Style::Section);
  }
}

static void editLine(Frame& frame, int bodyTop, std::string_view input, int position) {
  const int width = frame.width;
  const auto cursor = std::min(input.size(), static_cast<std::size_t>(position));
  const auto before = wideText(input.substr(0, cursor));
  const auto after = wideText(input.substr(cursor));
  const auto caret = after.empty() ? std::wstring_view(L" ") : std::wstring_view(after).substr(0, 1);
  auto visibleBefore = std::wstring_view(before);
  auto beforeWidth = textWidth(visibleBefore);
  const auto caretWidth = textWidth(caret);
  while (!visibleBefore.empty() && beforeWidth + caretWidth > static_cast<std::size_t>(width)) {
    beforeWidth -= textWidth(visibleBefore.substr(0, 1));
    visibleBefore.remove_prefix(1);
  }
  const int x = static_cast<int>(beforeWidth);
  line(frame, 0, bodyTop, width, visibleBefore);
  line(frame, x, bodyTop, width - x, after);
  line(frame, x, bodyTop, width - x, caret, Style::FooterActive);
}

std::string& inferenceSetting(InferenceConfig& cfg, int row) {
  if (row == 3) return cfg.endpoint;
  if (row == 4) return cfg.logFile;
  if (row == 5) return cfg.generationCounter;
  return cfg.promptCounter;
}

void renderInferenceEditor(Frame& frame, int top, const TuiState& state) {
  const MsgId labels[] = {MsgId::SettingsEndpoint, MsgId::SettingsLogPath,
                          MsgId::SettingsGen, MsgId::SettingsPrompt};
  line(frame, 0, top++, frame.width, msg::tr(labels[state.inferenceSel - 3]), Style::Section);
  if (top < frame.height) editLine(frame, top++, state.inferenceInput, state.inferenceCursor);
  line(frame, 0, top++, frame.width, L"Enter Apply   Ctrl+U Clear   Esc Cancel", Style::FooterKey);
  if (!state.inferenceError.empty()) line(frame, 0, top, frame.width, wideText(state.inferenceError), Style::Warning);
  else if (state.inferenceSel == 3)
    line(frame, 0, top, frame.width, L"HTTP(S) base URL, e.g. http://127.0.0.1:8000", Style::Muted);
}

void renderCustomViewPicker(Frame& frame, int bodyTop, const TuiState& state, const Config& cfg) {
  const int width = frame.width;
  const int bottom = frame.height - 2;
  if (bodyTop >= bottom) return;
  if (state.customImportEditing) {
    line(frame, 0, bodyTop++, width, msg::tr(MsgId::CustomImportTitle), Style::Section);
    if (bodyTop >= bottom) return;
    editLine(frame, bodyTop++, state.customImportSource, state.customImportCursor);
    if (bodyTop < bottom) {
      if (state.customImportError.empty()) line(frame, 0, bodyTop, width, msg::tr(MsgId::CustomImportHint), Style::Section);
      else line(frame, 0, bodyTop, width, wideText(state.customImportError), Style::Warning);
    }
    return;
  }
  line(frame, 0, bodyTop++, width,
       msg::tr(state.customImportPending ? MsgId::CustomImportPending : MsgId::CustomPickerHint), Style::Section);
  if (bodyTop >= bottom) return;
  if (state.customViews.empty()) {
    line(frame, 0, bodyTop, width, msg::tr(MsgId::CustomNoViews), Style::Warning);
    return;
  }
  const int sourceX = width >= 45 ? width - 16 : width + 1;
  const std::wstring_view active = msg::tr(MsgId::CustomActiveColumn);
  const int titleX = std::max(9, static_cast<int>(textWidth(active)) + 3);
  line(frame, 2, bodyTop, titleX - 2, active, Style::Section);
  line(frame, titleX, bodyTop, sourceX - titleX - 1, msg::tr(MsgId::CustomViewColumn), Style::Section);
  line(frame, sourceX, bodyTop++, width - sourceX, msg::tr(MsgId::CustomSourceColumn), Style::Section);
  const int count = static_cast<int>(state.customViews.size());
  const int cursor = std::clamp(state.customViewSel, 0, count - 1);
  const int budget = bottom - bodyTop;
  const int visible = std::min(count, budget - (budget >= 2 ? 1 : 0));
  const int first = std::max(0, cursor - visible + 1);
  const auto selected = selectedCustomView(state, cfg);
  for (int i = first; i < std::min(count, first + visible); ++i) {
    const auto& entry = state.customViews[i];
    if (i == cursor) line(frame, 0, bodyTop, 2, L">", Style::Hot);
    line(frame, 2, bodyTop, titleX - 2, selected && *selected == static_cast<std::size_t>(i) ? L"[*]" : L"[ ]");
    line(frame, titleX, bodyTop, sourceX - titleX - 1, wideText(entry.title),
         entry.definition ? Style::Value : Style::Warning);
    line(frame, sourceX, bodyTop++, width - sourceX, msg::tr(entry.bundled ? MsgId::CustomBundled : MsgId::CustomUser));
  }
  if (bodyTop < bottom) {
    const auto& entry = state.customViews[cursor];
    if (!state.customImportError.empty()) line(frame, 0, bodyTop, width, wideText(state.customImportError), Style::Warning);
    else if (state.customImportDone) line(frame, 0, bodyTop, width, msg::tr(MsgId::CustomImportDone), Style::Section);
    else if (!entry.definition) line(frame, 0, bodyTop, width, wideText(entry.error), Style::Warning);
    else if (!configuredCustomView(state, cfg)) line(frame, 0, bodyTop, width, msg::tr(MsgId::CustomFallback), Style::Warning);
  }
}

}  // namespace aiz
