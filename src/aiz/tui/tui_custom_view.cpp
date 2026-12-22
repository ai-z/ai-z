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
    case ViewMetric::GpuVramUsage:
      return gpu && gpu->vramUsedGiB && gpu->vramTotalGiB && *gpu->vramTotalGiB > 0
          ? number(100.0 * *gpu->vramUsedGiB / *gpu->vramTotalGiB, "%") : Reading{};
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

const Timeline* timelineFor(const TuiState& state, ViewMetric metric, Binding binding) {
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

  bool visible(int y, int height = 1) const { return y < last && y + height > first; }
  int screenY(int y) const { return y - first + 1; }

  void text(int x, int y, int w, std::wstring_view content, Style style = Style::Value) const {
    if (visible(y)) line(frame, x, screenY(y), w, content, style);
  }

  void graph(int x, int y, int w, int height, const Timeline& history, double maxValue,
             int window, TimelineAgg aggregation, TimelineGraphStyle style, Style accent) const {
    if (!visible(y, height) || w <= 0) return;
    Frame chart;
    chart.resize(w, height);
    drawScrollingBars(chart, 0, 0, height, w, history, maxValue, window, aggregation, style, accent, true);
    for (int row = 0; row < height; ++row) {
      if (!visible(y + row)) continue;
      for (int col = 0; col < w; ++col) frame.at(x + col, screenY(y + row)) = chart.at(col, row);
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

  const auto* history = timelineFor(state, node.metric, binding);
  std::optional<Timeline> converted;
  if (history && convert) {
    converted.emplace(history->capacity());
    for (const auto sample : history->values()) converted->push(displayTemperature(sample, cfg));
    history = &*converted;
  }
  const int sampleWindow = static_cast<int>(std::clamp<std::size_t>(cfg.timelineSamples, 1, 4096));
  const bool percent = isPercentViewMetric(node.metric);
  const double peak = history ? history->maxLast(static_cast<std::size_t>(sampleWindow)) : 0;
  const double maxValue = percent ? 100.0 : std::max(1.0, peak);
  auto heading = title;
  if (!percent && std::isfinite(peak) && peak >= 0 && history && history->size() != 0) {
    const auto suffix = L" / " + numberText(maxValue, reading.unit);
    if (textWidth(heading) + textWidth(suffix) <= static_cast<std::size_t>(w)) heading += suffix;
  }
  canvas.heading(x, y, w, heading);
  if (accent != Style::Default) {
    const auto offset = static_cast<int>(textWidth(label));
    canvas.text(x + offset, y, w - offset, std::wstring_view(heading).substr(label.size()),
                hasNumber ? accent : Style::Muted);
  }
  if (history) canvas.graph(x, y + 1, w, node.height, *history, maxValue, sampleWindow,
                            cfg.timelineAgg, node.graphStyle.value_or(TimelineGraphStyle::Braille), accent);
}

// Use the same rows in Timelines and in scrollable custom dashboards.
int inferencePanel(const CustomCanvas* canvas, const TuiState& state, const Config& cfg,
                   int x, int top, int width, int budget) {
  if (!cfg.inference.enabled) return 0;
  int y = top;
  for (std::size_t i = 0; i < state.latest.inference.size() && y < top + budget; ++i) {
    const auto& server = state.latest.inference[i];
    std::wstring title = L"LLM  " + wideText(server.engine);
    if (server.pid) title += L"  PID " + std::to_wstring(server.pid);
    if (!server.address.empty()) title += L"  " + wideText(server.address);
    title += L"  [" + wideText(server.source) + L"]";
    if (!server.model.empty()) title += L"  " + wideText(server.model);
    if (canvas) canvas->heading(x, y, width, title);
    ++y;
    if (server.engine == "Ollama" || server.source == "unavailable" || y == top + budget) continue;

    std::wstring rates = L"Generation  ";
    rates += server.generation ? numberText(*server.generation, "tok/s") : L"N/A";
    if (server.prompt && (!server.lastPrompt || *server.prompt > 0))
      rates += L"   Prompt  " + numberText(*server.prompt, "tok/s");
    if (server.lastGeneration)
      rates += (server.engine == "vLLM" ? L"   Log avg  " : L"   Last  ") + numberText(*server.lastGeneration, "tok/s");
    if (server.lastPrompt)
      rates += (server.engine == "vLLM" ? L"   Log prompt  " : L"   Last prompt  ") + numberText(*server.lastPrompt, "tok/s");
    if (canvas) canvas->text(x, y, width, rates);
    ++y;
    std::wstring extra;
    const auto whole = [](double n) {
      char buffer[64]{};
      std::snprintf(buffer, sizeof(buffer), "%.0f", n);
      return wideText(buffer);
    };
    if (server.active) extra += L"Active  " + whole(*server.active) + L"   ";
    if (server.queued) extra += L"Queued  " + whole(*server.queued) + L"   ";
    if (server.kvPct) extra += L"KV cache  " + numberText(*server.kvPct, "%") + L"   ";
    if (server.ttftMs) extra += L"TTFT  " + numberText(*server.ttftMs, "ms") + L"   ";
    if (server.contextUsed && server.contextSize)
      extra += L"Context  " + whole(*server.contextUsed) + L" / " + whole(*server.contextSize);
    if (!extra.empty() && y < top + budget) {
      if (canvas) canvas->text(x, y, width, extra);
      ++y;
    }
    const int height = std::min(2, top + budget - y);
    if (height <= 0 || server.source == "file" || server.source == "journal") continue;
    if (canvas && canvas->visible(y, height) && width > 0) {
      const auto* history = timelineFor(state, ViewMetric::LlmGeneration, Binding{.llm = i});
      if (history) {
        const int window = std::clamp<int>(cfg.timelineSamples, 1, 4096);
        const auto peak = std::max(1.0, history->maxLast(window));
        canvas->graph(x, y, width, height, *history, peak, window, cfg.timelineAgg, TimelineGraphStyle::Braille,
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
    return inferencePanel(canvas, state, cfg, x, y, w, static_cast<int>(state.latest.inference.size()) * 5);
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

int maxCustomScroll(const TuiState& state, const Config& cfg, const Viewport& vp) {
  const auto view = activeCustomView(state, cfg);
  if (!view || vp.width <= 0) return 0;
  const auto rows = layout(view->layout, state, cfg, nullptr, {}, 0, 0, vp.width);
  return std::max(0, rows - std::max(0, vp.height - 3));
}

void renderCustomView(Frame& frame, const TuiState& state, const Config& cfg, int headerWidth) {
  const auto view = activeCustomView(state, cfg);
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
  const int total = layout(view->layout, state, cfg, nullptr, {}, 0, 0, frame.width);
  const int maxScroll = std::max(0, total - bodyRows);
  const int scroll = std::clamp(state.customScroll, 0, maxScroll);
  if (bodyRows > 0) {
    const CustomCanvas canvas{frame, scroll, scroll + bodyRows, metricNameStyle(cfg)};
    layout(view->layout, state, cfg, &canvas, {}, 0, 0, frame.width);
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

int renderInferenceSummary(Frame& frame, const TuiState& state, const Config& cfg, int top, int available) {
  const CustomCanvas canvas{frame, 1 - top, 1 - top + available, metricNameStyle(cfg)};
  return inferencePanel(&canvas, state, cfg, 0, 0, frame.width, available);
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
