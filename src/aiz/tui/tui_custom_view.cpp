#include "tui_widgets.h"

#include <aiz/i18n.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace aiz {
namespace {

namespace msg = i18n;
using msg::MsgId;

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

  bool visible(int y, int height = 1) const { return y < last && y + height > first; }
  int screenY(int y) const { return y - first + 1; }

  void text(int x, int y, int w, std::wstring_view content, Style style = Style::Value) const {
    if (visible(y)) line(frame, x, screenY(y), w, content, style);
  }

  void heading(int x, int y, int w, std::wstring_view content) const {
    if (!visible(y) || w <= 0) return;
    text(x, y, w, content, Style::Section);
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
    const bool showBoth = w >= 42;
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

  const auto reading = readMetric(state, node.metric, binding);
  const bool hasNumber = reading.number && std::isfinite(*reading.number);
  const auto value = hasNumber ? numberText(*reading.number, reading.unit)
      : reading.text.empty() ? std::wstring(msg::tr(MsgId::CustomUnavailable)) : wideText(reading.text);
  const auto title = label + L": " + value;
  if (node.type == ViewWidget::Value || node.type == ViewWidget::Bar) {
    canvas.text(x, y, w, title);
    if (node.type == ViewWidget::Bar && hasNumber && canvas.visible(y)) {
      const auto titleWidth = static_cast<int>(textWidth(title));
      const int offset = titleWidth + 2;
      if (w - offset >= 2) {
        for (int i = offset; i < w; ++i) {
          auto& cell = canvas.frame.at(x + i, canvas.screenY(y));
          cell = Cell{node.segmented ? L'\u2502' : L'\u2591', static_cast<std::uint16_t>(Style::Section)};
        }
        drawHorizontalBarNoClear(canvas.frame, canvas.screenY(y), x + offset, w - offset,
                                 *reading.number, 100.0, node.segmented);
      }
    }
    return;
  }

  const auto* history = timelineFor(state, node.metric, binding);
  const int sampleWindow = static_cast<int>(std::clamp<std::size_t>(cfg.timelineSamples, 1, 4096));
  const bool percent = isPercentViewMetric(node.metric);
  const double peak = history ? history->maxLast(static_cast<std::size_t>(std::max(sampleWindow, w))) : 0;
  const double maxValue = percent ? 100.0 : std::max(1.0, peak);
  auto heading = title;
  if (!percent && std::isfinite(peak) && peak >= 0 && history && history->size() != 0) {
    heading += L" / " + numberText(maxValue, reading.unit);
  }
  canvas.heading(x, y, w, heading);
  if (!history || !canvas.visible(y + 1, node.height) || w <= 0) return;
  Frame chart;
  chart.resize(w, node.height);
  drawScrollingBars(chart, 0, 0, node.height, w, *history, maxValue, sampleWindow,
                    cfg.timelineAgg, node.graphStyle.value_or(cfg.timelineGraphStyle), true);
  for (int row = 0; row < node.height; ++row) {
    if (!canvas.visible(y + 1 + row)) continue;
    for (int col = 0; col < w; ++col) {
      canvas.frame.at(x + col, canvas.screenY(y + 1 + row)) = chart.at(col, row);
    }
  }
}

// Coordinates are in the unscrolled dashboard. Only paint visible rows.
int layout(const ViewNode& node, const TuiState& state, const Config& cfg, const CustomCanvas* canvas,
           Binding binding, int x, int y, int w) {
  constexpr int gap = 2;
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
    const auto count = static_cast<int>(gpu ? state.customGpuCount : state.latest.cpuCores.size());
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
          (gpu ? item.gpu : item.core) = static_cast<std::size_t>(i);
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

int contentRows(const TuiState& state, const Config& cfg, int width) {
  const auto* view = activeCustomView(state, cfg);
  return view && width > 0 ? layout(view->layout, state, cfg, nullptr, {}, 0, 0, width) : 0;
}

}  // namespace

std::optional<std::size_t> configuredCustomView(const TuiState& state, const Config& cfg) {
  for (std::size_t i = 0; i < state.customViews.size(); ++i) {
    const auto& entry = state.customViews[i];
    if (entry.id == cfg.customView && entry.definition) return i;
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

const ViewDefinition* activeCustomView(const TuiState& state, const Config& cfg) {
  if (state.screen == Screen::CustomPreview) {
    const auto* entry = highlightedCustomView(state);
    return entry ? &*entry->definition : nullptr;
  }
  if (state.cycledCustomView && *state.cycledCustomView < state.customViews.size()) {
    const auto& entry = state.customViews[*state.cycledCustomView];
    if (entry.definition) return &*entry.definition;
  }
  if (state.overrideView) return &*state.overrideView;
  const auto selected = selectedCustomView(state, cfg);
  return selected ? &*state.customViews[*selected].definition : nullptr;
}

int maxCustomScroll(const TuiState& state, const Config& cfg, const Viewport& vp) {
  return std::max(0, contentRows(state, cfg, vp.width) - std::max(0, vp.height - 3));
}

void renderCustomView(Frame& frame, const TuiState& state, const Config& cfg) {
  const auto* view = activeCustomView(state, cfg);
  if (!view) {
    if (frame.height >= 3) line(frame, 0, 1, frame.width, msg::tr(MsgId::CustomNoViews), Style::Warning);
    return;
  }
  const bool preview = state.screen == Screen::CustomPreview;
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
  } else {
    heading = msg::tr(MsgId::FooterViewCustom);
  }
  heading += L" | " + wideText(view->title);
  if (!preview && !state.cycledCustomView && !state.overrideView && !configuredCustomView(state, cfg)) {
    heading += L" (" + std::wstring(msg::tr(MsgId::CustomFallback)) + L")";
  }
  line(frame, 0, 0, frame.width, heading, Style::Header);
  if (frame.height < 3) return;
  const int bodyRows = frame.height - 3;
  const int maxScroll = maxCustomScroll(state, cfg, {frame.width, frame.height});
  const int scroll = std::clamp(state.customScroll, 0, maxScroll);
  if (bodyRows > 0) {
    const CustomCanvas canvas{frame, scroll, scroll + bodyRows};
    layout(view->layout, state, cfg, &canvas, {}, 0, 0, frame.width);
  }
  line(frame, 0, frame.height - 2, frame.width,
       msg::tr(preview ? MsgId::CustomPreviewHint : maxScroll ? MsgId::CustomScrollHint : MsgId::CustomConfigHint),
       Style::Section);
}

void renderCustomViewPicker(Frame& frame, int bodyTop, const TuiState& state, const Config& cfg) {
  const int width = frame.width;
  const int bottom = frame.height - 2;
  if (bodyTop >= bottom) return;
  if (state.customImportEditing) {
    line(frame, 0, bodyTop++, width, msg::tr(MsgId::CustomImportTitle), Style::Section);
    if (bodyTop >= bottom) return;
    const std::string_view input = state.customImportSource;
    const auto cursor = std::min(input.size(), static_cast<std::size_t>(state.customImportCursor));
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
    line(frame, x, bodyTop++, width - x, caret, Style::FooterActive);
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
