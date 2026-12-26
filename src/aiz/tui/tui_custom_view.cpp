#include "tui_widgets.h"
#include "../dmon_columns.h"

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
    case ViewMetric::GpuCompute: return gpu ? number(gpu->computeUtilPct, "%") : Reading{};
    case ViewMetric::GpuRender: return gpu ? number(gpu->renderUtilPct, "%") : Reading{};
    case ViewMetric::GpuCopy: return gpu ? number(gpu->copyUtilPct, "%") : Reading{};
    case ViewMetric::GpuMediaEnhancement: return gpu ? number(gpu->mediaEnhancementUtilPct, "%") : Reading{};
    case ViewMetric::GpuThreeD: return gpu ? number(gpu->threeDUtilPct, "%") : Reading{};
    case ViewMetric::GpuEuActive: return gpu ? number(gpu->euActivePct, "%") : Reading{};
    case ViewMetric::GpuEuStall: return gpu ? number(gpu->euStallPct, "%") : Reading{};
    case ViewMetric::GpuEuIdle: return gpu ? number(gpu->euIdlePct, "%") : Reading{};
    case ViewMetric::GpuMemoryRead: return gpu ? number(gpu->memoryReadMBps, "MB/s") : Reading{};
    case ViewMetric::GpuMemoryWrite: return gpu ? number(gpu->memoryWriteMBps, "MB/s") : Reading{};
    case ViewMetric::GpuMemoryBandwidth: return gpu ? number(gpu->memoryBandwidthPct, "%") : Reading{};
    case ViewMetric::GpuXeRx: return gpu ? number(gpu->xeLinkRxMBps, "MB/s") : Reading{};
    case ViewMetric::GpuXeTx: return gpu ? number(gpu->xeLinkTxMBps, "MB/s") : Reading{};
    case ViewMetric::GpuPackagePower: return gpu ? number(gpu->packagePowerWatts, "W") : Reading{};
    case ViewMetric::GpuPackageEnergy: return gpu && gpu->packageEnergyMilliJoules ? text(std::to_string(*gpu->packageEnergyMilliJoules) + " mJ") : Reading{};
    case ViewMetric::GpuBurst: return gpu ? number(gpu->powerBurstWatts, "W") : Reading{};
    case ViewMetric::GpuPeak: return gpu ? number(gpu->powerPeakWatts, "W") : Reading{};
    case ViewMetric::GpuMaxLimit: return gpu ? number(gpu->powerMaxLimitWatts, "W") : Reading{};
    case ViewMetric::GpuVramFree: return gpu ? number(gpu->vramFreeGiB(), "GiB") : Reading{};
    case ViewMetric::GpuBoardTemp: return gpu ? number(gpu->boardTempC, degreesC) : Reading{};
    case ViewMetric::GpuRegulatorTemp: return gpu ? number(gpu->regulatorTempC, degreesC) : Reading{};
    case ViewMetric::GpuThrottleReason: return gpu ? text(gpu->throttleReason) : Reading{};
    case ViewMetric::GpuOfflinePages:
      return gpu && gpu->offlineMemoryPages ? text(std::to_string(*gpu->offlineMemoryPages)) : Reading{};
    case ViewMetric::GpuEccEnabled:
      return gpu && gpu->eccEnabled ? text(*gpu->eccEnabled ? "Yes" : "No") : Reading{};
    case ViewMetric::GpuHealth: return gpu && gpu->deviceHealth ? text(*gpu->deviceHealth) : Reading{};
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
    case ViewMetric::GpuCompute: return gpu ? &gpu->computeUtilPct : nullptr;
    case ViewMetric::GpuRender: return gpu ? &gpu->renderUtilPct : nullptr;
    case ViewMetric::GpuCopy: return gpu ? &gpu->copyUtilPct : nullptr;
    case ViewMetric::GpuMediaEnhancement: return gpu ? &gpu->mediaEnhancementUtilPct : nullptr;
    case ViewMetric::GpuThreeD: return gpu ? &gpu->threeDUtilPct : nullptr;
    case ViewMetric::GpuEuActive: return gpu ? &gpu->euActivePct : nullptr;
    case ViewMetric::GpuEuStall: return gpu ? &gpu->euStallPct : nullptr;
    case ViewMetric::GpuEuIdle: return gpu ? &gpu->euIdlePct : nullptr;
    case ViewMetric::GpuMemoryRead: return gpu ? &gpu->memoryReadMBps : nullptr;
    case ViewMetric::GpuMemoryWrite: return gpu ? &gpu->memoryWriteMBps : nullptr;
    case ViewMetric::GpuMemoryBandwidth: return gpu ? &gpu->memoryBandwidthPct : nullptr;
    case ViewMetric::GpuXeRx: return gpu ? &gpu->xeLinkRxMBps : nullptr;
    case ViewMetric::GpuXeTx: return gpu ? &gpu->xeLinkTxMBps : nullptr;
    case ViewMetric::GpuPackagePower: return gpu ? &gpu->packagePowerWatts : nullptr;
    case ViewMetric::GpuBoardTemp: return gpu ? &gpu->boardTempC : nullptr;
    case ViewMetric::GpuRegulatorTemp: return gpu ? &gpu->regulatorTempC : nullptr;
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
  const CustomViewHistory& samples;
  bool overview;
  std::wstring& columnHint;

  bool visible(int y, int height = 1) const { return y < last && y + height > first; }
  int screenY(int y) const { return y - first + 1; }

  void text(int x, int y, int w, std::wstring_view content, Style style = Style::Value) const {
    if (visible(y)) line(frame, x, screenY(y), w, content, style);
  }

  bool showScale(int w, int height) const { return overview && w >= 36 && height >= 4; }

  void graph(int x, int y, int w, int height, const Timeline& history, double maxValue,
             const Config& cfg, TimelineGraphStyle style, Style accent, bool percent = false,
             ViewMetric metric = ViewMetric::LlmGeneration, std::size_t gpu = 0) const {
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
    drawDashboardHistory({chart, 0, 0, w, height}, samples, cfg, history, maxValue, style, accent,
                         overview ? std::optional{metric} : std::nullopt, gpu);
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

void gpuProcessTable(const CustomCanvas& canvas, const TuiState& state, const ViewNode& node,
                     int x, int y, int w) {
  canvas.heading(x, y++, w, wideText(node.label));
  const auto focus = canvas.overview ? state.selectedGpu() : std::nullopt;
  std::vector<const ProcessEntry*> rows;
  for (const auto& row : state.customGpuProcesses) {
    if (row.gpuIndex && (!focus || *row.gpuIndex == static_cast<int>(*focus))) rows.push_back(&row);
  }
  if (rows.empty()) {
    canvas.text(x, y, w, msg::tr(MsgId::CustomNoGpuProcesses), Style::Muted);
    return;
  }
  const int count = std::min(static_cast<int>(rows.size()), node.processRows);
  std::partial_sort(rows.begin(), rows.begin() + count, rows.end(), [](const auto* a, const auto* b) {
    if (a->gpuUtilPct != b->gpuUtilPct) return a->gpuUtilPct > b->gpuUtilPct;
    if (a->vramUsedGiB != b->vramUsedGiB) return a->vramUsedGiB > b->vramUsedGiB;
    return a->key() < b->key();
  });
  const bool device = state.customGpuCount > 1 && !focus;
  const bool pid = w >= (device ? 34 : 30);
  for (int i = -1; i < count; ++i, ++y) {
    const auto* row = i < 0 ? nullptr : rows[i];
    int offset = 0;
    const auto field = [&](const std::wstring& value, int length, Style style) {
      const int padding = std::max(0, length - static_cast<int>(value.size()));
      canvas.text(x + offset + padding, y, std::min(length, w - offset) - padding, value,
                  !row ? canvas.labelStyle : value == L"-" ? Style::Muted : style);
      offset += length + 1;
    };
    if (device) field(row ? std::to_wstring(*row->gpuIndex) : L"gpu", 3, Style::Section);
    if (pid) field(row ? std::to_wstring(row->pid) : L"PID", 7, Style::Muted);
    field(!row ? L"GPU %" : row->gpuUtilPct ? numberText(*row->gpuUtilPct) : L"-", 5, Style::Gpu);
    field(!row ? L"VRAM MiB" : row->vramUsedGiB ? std::to_wstring(std::llround(*row->vramUsedGiB * 1024)) : L"-",
          8, Style::Value);
    canvas.text(x + offset, y, w - offset, row ? wideText(row->name) : msg::tr(MsgId::CustomProcessName),
                row ? Style::Default : canvas.labelStyle);
  }
}

void paintWidget(const CustomCanvas& canvas, const TuiState& state, const Config& cfg, const ViewNode& node,
                 Binding binding, int x, int y, int w) {
  auto label = wideText(node.label);
  const bool gpuChart = canvas.overview && node.metric == ViewMetric::GpuUsage;
  if (gpuChart)
    label = std::wstring(state.selectedGpu() == binding.gpu ? L"> GPU " : L"GPU ") + std::to_wstring(binding.gpu);
  if (node.type == ViewWidget::Text) {
    canvas.text(x, y, w, label, Style::Section);
    return;
  }
  if (node.type == ViewWidget::GpuProcessTable) {
    gpuProcessTable(canvas, state, node, x, y, w);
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
  if (canvas.overview && node.metric == ViewMetric::RamSummary && state.latest.ram) {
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
  if (series && !percent && !canvas.samples.times.empty()) {
    const double highest = convert ? displayTemperature(series->maximumSeen, cfg) : series->maximumSeen;
    maxValue = dashboardRateScale(highest);
  }
  if (canvas.overview && (node.metric == ViewMetric::DiskRead || node.metric == ViewMetric::DiskWrite))
    maxValue = dashboardRateScale(std::max(state.customHistory.diskRead.maximumSeen,
                                           state.customHistory.diskWrite.maximumSeen));
  auto heading = title;
  if (gpuChart && binding.gpu < state.latest.gpus.size()) {
    const auto& gpu = state.latest.gpus[binding.gpu];
    if (gpu.vramUsedGiB && gpu.vramTotalGiB && *gpu.vramTotalGiB > 0) {
      const auto memory = numberText(*gpu.vramUsedGiB) + L"/" + numberText(*gpu.vramTotalGiB, "GiB");
      if (!appendIfFits(heading, L"VRAM " + memory, w)) appendIfFits(heading, memory, w);
      appendIfFits(heading, numberText(std::max(0., *gpu.vramTotalGiB - *gpu.vramUsedGiB)) + L" free", w);
    }
    if (binding.gpu < state.gpuDeviceNames.size()) appendIfFits(heading, wideText(state.gpuDeviceNames[binding.gpu]), w);
  }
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
  if (history) canvas.graph(x, y + 1, w, node.height, *history, maxValue, cfg,
                            node.graphStyle.value_or(TimelineGraphStyle::Braille), accent, percent,
                            node.metric, binding.gpu);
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
        const auto maximum = dashboardRateScale(history->maximumSeen);
        canvas->graph(x, y, width, height, *history, maximum, cfg, TimelineGraphStyle::Braille,
                      metricAccent(cfg, ViewMetric::LlmGeneration));
      }
    }
    y += height;
  }
  return y - top;
}

// Overview starts with labels and units. Standalone DMON adds the range and live status.
constexpr int overviewHeaderRows = 2;
constexpr int dmonHeaderRows = overviewHeaderRows + 1;

int dmonDevices(const TuiState& state) {
  return state.dmonFocus() ? 1 : static_cast<int>(state.customGpuCount);
}

int dmonRows(const TuiState& state) {
  return static_cast<int>(std::max<std::size_t>(1, state.dmon.samples.size())) * dmonDevices(state);
}

int dmonTable(const CustomCanvas* canvas, const TuiState& state, const Config& cfg,
              const ViewNode& node, int x, int y, int w, int* maxColumn) {
  const bool overview = state.dashboard() == Screen::Overview;
  const auto focus = state.dmonFocus();
  const int count = dmonDevices(state);
  if (!count) {
    if (canvas) canvas->text(x, y, w, msg::tr(MsgId::CustomNoGpus), Style::Muted);
    return overview ? overviewHeaderRows + node.height : 1;
  }
  const int total = dmonRows(state);
  const int lines = std::min(node.height, total);
  const int height = overview ? overviewHeaderRows + node.height : count + dmonHeaderRows + lines;
  if (!maxColumn && (!canvas || !canvas->visible(y, height))) return height;

  const GpuTelemetrySnapshot missing;
  for (int i = 0; !overview && i < count; ++i, ++y) {
    if (!canvas || !canvas->visible(y)) continue;
    const auto id = focus.value_or(i);
    auto title = L"GPU " + std::to_wstring(id);
    if (id < state.gpuDeviceNames.size() && !state.gpuDeviceNames[id].empty())
      title += L" = " + wideText(state.gpuDeviceNames[id]);
    const auto& gpu = id < state.latest.gpus.size() ? state.latest.gpus[id] : missing;
    if (gpu.vramTotalGiB && *gpu.vramTotalGiB > 0)
      title += L" (" + numberText(*gpu.vramTotalGiB, "GiB") + L")";
    canvas->text(x, y, w, title, Style::Section);
  }

  // Format only the visible polls. Rows in the same poll share a timestamp.
  struct Row {
    std::string_view time;
    int index;
    std::vector<dmon::Column> fields;
  };
  const auto& samples = state.dmon.samples;
  const int back = std::min(state.dmon.rowsBack, total - lines);
  std::vector<Row> rows;
  rows.reserve(lines);
  for (int r = total - back - lines; r < total - back; ++r) {
    const auto* poll = samples.empty() ? nullptr : &samples[r / count];
    const auto& gpus = poll ? poll->gpus : state.latest.gpus;
    const int id = focus ? static_cast<int>(*focus) : r % count;
    const auto& gpu = id < static_cast<int>(gpus.size()) ? gpus[id] : missing;
    const std::string_view time = poll ? std::string_view(poll->time) : "-";
    rows.push_back({time, id, dmon::dashboardColumns(node.dmonGroups, gpu, cfg.fahrenheit)});
  }

  auto& fields = rows.front().fields;
  std::vector<int> visible;
  int widest = 0;
  for (int i = 0; i < static_cast<int>(fields.size()); ++i) {
    if (!node.dmonVisible.empty() && !node.dmonVisible[i]) continue;
    if (!state.dmon.available(fields[i].name, focus)) continue;
    visible.push_back(i);
    if (overview) fields[i].width = std::min(fields[i].width, 7);
    for (const auto& row : rows)
      fields[i].width = std::max(fields[i].width, static_cast<int>(row.fields[i].value.size()));
    widest = std::max(widest, fields[i].width);
  }
  const int columns = static_cast<int>(visible.size());
  if (!columns) {
    if (canvas) canvas->text(x, y, w, msg::tr(MsgId::CustomUnavailable), Style::Muted);
    return height;
  }
  const int indexWidth = std::max(3, static_cast<int>(std::to_string(count - 1).size()));
  // On narrow screens preserve the full counter before reserving space for time.
  int timeRoom = w - indexWidth - widest - 2;
  if (overview) {
    // Give the directional PCIe rates priority over the timestamp.
    timeRoom = w - indexWidth - 1;
    for (int c = 0; c < std::min(4, columns); ++c) timeRoom -= fields[visible[c]].width + 1;
  }
  const int timeWidth = timeRoom >= 12 ? 12 : timeRoom >= 8 ? 8 : 0;
  const int fixed = indexWidth + (timeWidth ? timeWidth + 1 : 0);
  // Pack the last screen backwards so holding Right never leaves empty space
  // after a single field. The cursor always moves by a whole metric.
  int limit = columns;
  int used = fixed;
  while (limit > 0 && (limit == columns || used + 1 + fields[visible[limit - 1]].width <= w))
    used += 1 + fields[visible[--limit]].width;
  if (maxColumn) *maxColumn = std::max(*maxColumn, limit);
  if (!canvas) return height;
  const int first = std::min(state.dmon.column, limit);
  int last = first;
  used = fixed;
  while (last < columns && (last == first || used + 1 + fields[visible[last]].width <= w))
    used += 1 + fields[visible[last++]].width;

  std::wstring range = first ? L"← " : L"";
  if (w >= 32) range += std::wstring(msg::tr(MsgId::DmonColumns)) + L" ";
  range += std::to_wstring(first + 1) + L"–" + std::to_wstring(last) + L"/" + std::to_wstring(columns);
  if (last < columns) range += L" →";
  if (overview) {
    if (limit) canvas->columnHint = std::move(range);
  } else {
    canvas->text(x, y, w, range, Style::FooterKey);
    const auto status = back ? std::wstring(msg::tr(MsgId::DmonHistory)) + L" ↑" + std::to_wstring(back)
                             : std::wstring(msg::tr(MsgId::DmonLive));
    const auto statusWidth = static_cast<int>(textWidth(status));
    if (w > static_cast<int>(textWidth(range)) + statusWidth)
      canvas->text(x + w - statusWidth, y, statusWidth, status, back ? Style::Warning : Style::Section);
    ++y;
  }

  for (int r = -2; r < lines; ++r, ++y) {
    if (!canvas->visible(y)) continue;
    const bool header = r == -2, units = r == -1;
    const auto style = header ? canvas->labelStyle : units ? Style::Muted : Style::Value;
    int offset = 0;
    const auto cell = [&](std::string_view value, int length, Style ink) {
      const int padding = std::max(0, length - static_cast<int>(value.size()));
      if (static_cast<int>(value.size()) > length && length > 0)
        canvas->text(x + offset, y, length, wideText(value.substr(0, length - 1)) + L"…", ink);
      else
        canvas->text(x + offset + padding, y, w - offset - padding, wideText(value), ink);
      offset += length + 1;
    };
    if (timeWidth) {
      const auto unit = timeWidth == 12 ? "HH:MM:SS.mmm" : "HH:MM:SS";
      cell(header ? "time" : units ? unit : rows[r].time.substr(0, timeWidth), timeWidth,
           r < 0 ? style : Style::Muted);
    }
    cell(header ? "gpu" : units ? "Idx" : std::to_string(rows[r].index), indexWidth,
         r < 0 ? style : Style::Section);
    for (int c = first; c < last; ++c) {
      const int i = visible[c];
      const auto& col = fields[i];
      const std::string_view value = header ? col.name : units ? col.unit : std::string_view(rows[r].fields[i].value);
      cell(value, std::min(col.width, w - offset), value == "-" ? Style::Muted : style);
    }
  }
  return height;
}

int layout(const ViewNode& node, const TuiState& state, const Config& cfg, const CustomCanvas* canvas,
           Binding binding, int x, int y, int w, int* maxColumn = nullptr) {
  const bool overview = state.dashboard() == Screen::Overview;
  const int gap = overview ? 3 : 2;
  if (node.type == ViewWidget::Dmon)
    return dmonTable(canvas, state, cfg, node, x, y, w, maxColumn);
  if (node.type == ViewWidget::InferencePanel)
    return inferencePanel(canvas, state, cfg, x, y, w, node.height);
  if (node.type == ViewWidget::GpuVideoBars) {
    // Keep explicitly requested encoder/decoder metrics independent. Only
    // this widget changes which bars it draws for the current adapter.
    static const ViewNode media{.type = ViewWidget::Bar, .label = "Media", .metric = ViewMetric::GpuVideo};
    static const ViewNode video{.type = ViewWidget::Bar, .label = "Video (VCN)", .metric = ViewMetric::GpuVideo};
    static const ViewNode encoder{.type = ViewWidget::Bar, .label = "Encoder", .metric = ViewMetric::GpuEncoderUsage};
    static const ViewNode decoder{.type = ViewWidget::Bar, .label = "Decoder", .metric = ViewMetric::GpuDecoderUsage};
    if (binding.gpu < state.customGpuCount && binding.gpu < state.latest.gpus.size() &&
        state.latest.gpus[binding.gpu].hasCombinedVideoOnly()) {
      const auto& bar = intelMediaSource(state.latest.gpus[binding.gpu]) ? media : video;
      return layout(bar, state, cfg, canvas, binding, x, y, w);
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
                                                  x + from + i * gap, y + heading, to - from, maxColumn));
      }
      if (canvas && overview && count == 2) {
        for (int row = 0; row < height; ++row)
          canvas->text(x + space / 2 + 1, y + row, 1, L"│", Style::Muted);
      }
    } else {
      for (const auto& child : node.children)
        height += layout(child, state, cfg, canvas, binding, x, y + height, w, maxColumn);
    }
    return height;
  }
  if (node.type == ViewWidget::Repeat) {
    const bool gpu = node.repeat == ViewRepeat::Gpus;
    const bool llm = node.repeat == ViewRepeat::Inference;
    if (gpu && overview) {
      if (!state.customGpuCount) return 0;
      if (const auto selected = state.selectedGpu()) {
        binding.gpu = *selected;
        return layout(node.children.front(), state, cfg, canvas, binding, x, y, w);
      }
    }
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
    const int padding = height > 1 && !overview ? 1 : 0;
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
                   : node.type == ViewWidget::ProcessTable || node.type == ViewWidget::GpuProcessTable
                       ? 2 + node.processRows : 1;
  if (canvas && canvas->visible(y, height)) paintWidget(*canvas, state, cfg, node, binding, x, y, w);
  return height;
}

}  // namespace

std::wstring customDefaultName(const TuiState& state, std::optional<std::size_t> index) {
  const auto menu = msg::tr(MsgId::CustomMenu);
  if (!index) return std::wstring(menu);
  const auto& selected = state.customViews[*index];
  const auto title = wideText(selected.title);
  // A file name distinguishes imports sharing a title with another option.
  constexpr std::string_view prefix = "user:";
  if (selected.id.starts_with(prefix) && (title == menu ||
      std::any_of(state.customViews.begin(), state.customViews.end(), [&](const auto& other) {
        return other.id != selected.id && other.available() && other.title == selected.title;
      }))) return wideText(std::string_view(selected.id).substr(prefix.size()));
  return title;
}

std::optional<std::size_t> customViewIndex(const TuiState& state, std::string_view id) {
  for (std::size_t i = 0; i < state.customViews.size(); ++i) {
    const auto& entry = state.customViews[i];
    if (entry.id == id && entry.available()) return i;
  }
  return std::nullopt;
}

std::optional<std::size_t> selectedCustomView(const TuiState& state, const Config& cfg) {
  if (const auto active = customViewIndex(state, state.activeCustomId)) return active;
  if (const auto saved = customViewIndex(state, cfg.customView)) return saved;
  for (std::size_t i = 0; i < state.customViews.size(); ++i) {
    if (state.customViews[i].available()) return i;
  }
  return std::nullopt;
}

const ViewEntry* highlightedCustomView(const TuiState& state) {
  const auto index = static_cast<std::size_t>(state.customViewSel);
  if (index >= state.customViews.size() || !state.customViews[index].available()) return nullptr;
  return &state.customViews[index];
}

const ViewEntry* currentCustomEntry(const TuiState& state, const Config& cfg) {
  if (state.dashboard() == Screen::Overview) return &systemOverview();
  if (state.dashboard() == Screen::Dmon) return &dmonView();
  if (state.dashboard() == Screen::CustomPreview) return highlightedCustomView(state);
  if (state.overrideView && state.activeCustomId.empty()) return nullptr;
  const auto selected = selectedCustomView(state, cfg);
  return selected ? &state.customViews[*selected] : nullptr;
}

bool isBarsView(const TuiState& state, const Config& cfg) {
  if (state.dashboard() != Screen::Custom && state.dashboard() != Screen::CustomPreview) return false;
  const auto* entry = currentCustomEntry(state, cfg);
  return entry && entry->id == kBarsView;
}

std::wstring customPreviewTitle(const TuiState& state) {
  int total = 0;
  int position = 0;
  for (std::size_t i = 0; i < state.customViews.size(); ++i) {
    if (!state.customViews[i].available()) continue;
    ++total;
    if (i <= static_cast<std::size_t>(state.customViewSel)) position = total;
  }
  return std::wstring(msg::tr(MsgId::CustomPreviewTitle)) + L" " +
         std::to_wstring(position) + L"/" + std::to_wstring(total);
}

// Resize a working copy of the built-in layout. DMON always reserves its
// full sample window so the process list stays anchored as history fills.
static void fitOverview(ViewNode& root, const TuiState& state, const Config& cfg, int width, int room) {
  const bool stacked = width < root.stackBelow && root.children.size() == 2;
  const int leftWidth = stacked || root.children.size() < 2 ? width : (width - 3) / 2;
  ViewNode *left = nullptr, *table = nullptr, *processes = nullptr;
  for (auto& column : root.children) {
    for (auto& node : column.children) {
      if (node.type == ViewWidget::Dmon) table = &node;
      else if (node.type == ViewWidget::GpuProcessTable) processes = &node;
      else left = &column;
    }
  }
  if (processes && !processes->processRows) processes->processRows = room >= 19 ? 4 : 3;
  const int devices = state.selectedGpu() ? 1 : static_cast<int>(state.customGpuCount);
  const int processHeight = processes ? processes->processRows + 2 : 0;
  const int rightRoom = stacked ? std::max(room / 2, processHeight + (table ? overviewHeaderRows + 3 : 0)) : room;
  // Keep the latest poll for every device reachable even on very short screens.
  if (table) table->height = std::max({1, devices, rightRoom - processHeight - overviewHeaderRows});
  if (!left) return;

  const int budget = stacked ? room - rightRoom : room;
  // Start each history at one row. Share spare rows across all visible
  // plots, expanding every adapter in the GPU repeat by the same amount.
  std::vector<std::pair<ViewNode*, int>> charts;
  int count = 0;
  for (auto& node : left->children) {
    if (node.type == ViewWidget::InferencePanel) {
      node.height = budget >= 40 ? 4 : budget >= 28 ? 2 : 0;
      continue;
    }
    const bool repeat = node.type == ViewWidget::Repeat;
    auto& chart = repeat ? node.children.front() : node;
    if (chart.type != ViewWidget::Timeline || (repeat && !devices)) continue;
    chart.height = 1;
    const int copies = repeat ? devices : 1;
    charts.emplace_back(&chart, copies);
    count += copies;
  }
  int spare = budget - layout(*left, state, cfg, nullptr, {}, 0, 0, leftWidth);
  for (auto [chart, copies] : charts) {
    if (spare <= 0) break;
    const int more = spare / count + (spare % count >= copies ? 1 : 0);
    chart->height += more;
    spare -= more * copies;
    count -= copies;
  }
}

static int fitDashboard(ViewDefinition& view, const TuiState& state, const Config& cfg,
                        int width, int room, int* maxColumn = nullptr) {
  if (state.dashboard() == Screen::Overview)
    fitOverview(view.layout, state, cfg, width, room);
  else if (view.layout.type == ViewWidget::Dmon)
    view.layout.height = std::max(1, room - dmonDevices(state) - dmonHeaderRows);
  return layout(view.layout, state, cfg, nullptr, {}, 0, 0, width, maxColumn);
}

struct ScrollBounds {
  int page;
  int layout;
  int history;
};

static ScrollBounds customScrollBounds(ViewDefinition& view, const TuiState& state, const Config& cfg,
                                       const Viewport& vp) {
  const int room = std::max(0, vp.height - 3);
  const int rows = fitDashboard(view, state, cfg, vp.width, room);
  const int overflow = std::max(0, rows - room);
  if (view.layout.type != ViewWidget::Dmon) return {std::max(1, room - 1), overflow, 0};
  const int page = view.layout.height;
  return {page, overflow, std::max(0, dmonRows(state) - page)};
}

int maxCustomScroll(const TuiState& state, const Config& cfg, const Viewport& vp) {
  auto view = activeCustomView(state, cfg);
  if (!view || vp.width <= 0) return 0;
  const auto bounds = customScrollBounds(*view, state, cfg, vp);
  return bounds.layout + bounds.history;
}

void scrollCustomView(TuiState& state, const Config& cfg, Command cmd, const Viewport& vp) {
  auto view = activeCustomView(state, cfg);
  if (!view || vp.width <= 0) return;
  if (cmd == Command::Left || cmd == Command::Right) {
    if (state.screen == Screen::CustomPreview) return;
    int limit = 0;
    fitDashboard(*view, state, cfg, vp.width, vp.height - 3, &limit);
    const int step = cmd == Command::Left ? -1 : 1;
    state.dmon.column = std::clamp(std::min(state.dmon.column, limit) + step, 0, limit);
    return;
  }

  const auto [page, limit, history] = customScrollBounds(*view, state, cfg, vp);
  const int delta = cmd == Command::Up ? -1 : cmd == Command::Down ? 1
      : cmd == Command::CustomPageUp ? -page : page;
  if (view->layout.type == ViewWidget::Dmon) {
    // On very short screens the device list extends above the sample window.
    const int position = std::min(state.dmon.rowsBack, history) + std::min(state.customScroll, limit);
    const int back = std::clamp(position - delta, 0, history + limit);
    state.dmon.rowsBack = std::min(back, history);
    state.customScroll = back - state.dmon.rowsBack;
  } else {
    state.customScroll = std::clamp(std::min(state.customScroll, limit) + delta, 0, limit);
  }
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
    heading = customPreviewTitle(state);
  } else if (overview) {
    heading = L"AI-Z  " + std::wstring(msg::tr(MsgId::Overview));
    if (textWidth(heading) > static_cast<std::size_t>(headerWidth)) heading = msg::tr(MsgId::OverviewShort);
  } else if (state.dashboard() == Screen::Dmon) {
    heading = wideText(view->title);
  } else {
    heading = msg::tr(MsgId::FooterViewCustom);
  }
  if (!overview && state.dashboard() != Screen::Dmon) {
    const auto title = wideText(view->title);
    if (!preview && textWidth(heading) + 3 + textWidth(title) > static_cast<std::size_t>(headerWidth))
      heading = title;
    else
      heading += L" | " + title;
  }
  line(frame, 0, 0, headerWidth, heading, Style::Header);
  if (frame.height < 3) return;
  const int bodyRows = frame.height - (state.editingSettings() ? 1 : 3);
  const int total = fitDashboard(*view, state, cfg, frame.width, bodyRows);
  const int maxScroll = std::max(0, total - bodyRows);
  const bool table = view->layout.type == ViewWidget::Dmon;
  const int scroll = std::clamp(table ? maxScroll - state.customScroll : state.customScroll, 0, maxScroll);
  std::wstring columnHint;
  if (bodyRows > 0) {
    const CustomCanvas canvas{frame, scroll, scroll + bodyRows, metricNameStyle(cfg),
                              state.customHistory, overview, columnHint};
    layout(view->layout, state, cfg, &canvas, {}, 0, 0, frame.width);
    if (!total) line(frame, 0, 1, frame.width, msg::tr(MsgId::SettingsEmpty), Style::Muted);
  }
  if (state.editingSettings()) return;
  if (overview || preview) {
    const int hintWidth = static_cast<int>(textWidth(columnHint));
    const int hintStart = std::max(0, frame.width - hintWidth);
    if (preview || maxScroll)
      line(frame, 0, frame.height - 2, hintStart - (hintWidth ? 1 : 0),
           msg::tr(preview ? MsgId::CustomPreviewHint : MsgId::SettingsScroll), Style::Section);
    if (hintWidth)
      line(frame, hintStart, frame.height - 2, frame.width - hintStart, columnHint, Style::FooterKey);
  } else if (table && state.customGpuCount) {
    std::wstring hint = L"←→ " + std::wstring(msg::tr(MsgId::DmonColumns)) +
                        L"   ↑↓ " + std::wstring(msg::tr(MsgId::DmonHistory));
    if (textWidth(hint) > static_cast<std::size_t>(frame.width)) hint = L"←→   ↑↓";
    appendIfFits(hint, L"PgUp/PgDn", frame.width);
    if (state.dashboard() == Screen::Custom) appendIfFits(hint, std::wstring(msg::tr(MsgId::CustomConfigHint)), frame.width);
    line(frame, 0, frame.height - 2, frame.width, hint, Style::Section);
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

// Leave space for the menu title, column labels, default setting and footer.
// Stack the assistant below the list when two columns would clip the examples.
constexpr int customMenuSplit = 68;

int customMenuPageSize(const Viewport& vp) {
  const int room = std::max(1, vp.height - 6);
  return vp.width >= customMenuSplit ? room : std::max(1, room / 2);
}

void renderCustomViewPicker(Frame& frame, const TuiState& state, const Config& cfg) {
  const int span = std::min(132, frame.width);
  const int x = (frame.width - span) / 2;
  const int bottom = frame.height - 2;
  if (bottom < 1) return;
  const auto footer = [&](std::wstring_view hint, Style style = Style::FooterKey) {
    line(frame, x, bottom, span, hint, style);
  };
  if (state.customImportEditing) {
    line(frame, x, 0, span, msg::tr(MsgId::CustomImportTitle), Style::Header);
    if (bottom > 1) editLine(frame, 1, state.customImportSource, state.customImportCursor);
    if (state.customImportError.empty()) footer(msg::tr(MsgId::CustomImportHint));
    else footer(wideText(state.customImportError), Style::Warning);
    return;
  }

  const bool split = span >= customMenuSplit;
  const int width = split ? (span - 3) / 2 : span;
  const int count = static_cast<int>(state.customViews.size());
  const int cursor = std::clamp(state.customViewSel, 0, std::max(0, count - 1));
  const int visible = std::min(count, customMenuPageSize({frame.width, frame.height}));
  const int first = std::max(0, cursor - visible + 1);
  const int source = width >= 30 ? width - 9 : width;
  const auto title = msg::tr(MsgId::CustomConfigTitle);
  const auto position = std::to_wstring(count ? cursor + 1 : 0) + L"/" + std::to_wstring(count);
  line(frame, x, 0, width, title, Style::Header);
  if (textWidth(title) + position.size() < static_cast<std::size_t>(width))
    line(frame, x + width - static_cast<int>(position.size()), 0, width, position, Style::Muted);
  int y = 1;
  if (bottom >= 4) {
    line(frame, x + 2, y, source - 3, msg::tr(MsgId::CustomViewColumn), Style::Section);
    line(frame, x + source, y++, width - source, msg::tr(MsgId::CustomSourceColumn), Style::Section);
  }
  if (!count && y < bottom) line(frame, x, y++, width, msg::tr(MsgId::CustomNoViews), Style::Muted);
  for (int i = first; i < first + visible && y < bottom; ++i, ++y) {
    const auto& entry = state.customViews[i];
    const bool active = i == cursor;
    if (active) {
      line(frame, x, y, width, std::wstring(width, L' '), Style::FooterActive);
      line(frame, x, y, 2, L">", Style::FooterActive);
    }
    line(frame, x + 2, y, source - 3, wideText(entry.title),
         active ? Style::FooterActive : entry.available() ? Style::Value : Style::Warning);
    line(frame, x + source, y, width - source, msg::tr(entry.bundled ? MsgId::CustomBundled : MsgId::CustomUser),
         active ? Style::FooterActive : Style::Muted);
  }
  const auto saved = customViewIndex(state, cfg.customView);
  if (count && !state.customViews[cursor].available() && y < bottom)
    line(frame, x, y++, width, wideText(state.customViews[cursor].error), Style::Warning);
  else if (count && state.customViews[cursor].id.starts_with("user:") && y < bottom - 1)
    line(frame, x, y++, width, wideText(state.customViews[cursor].id.substr(5)), Style::Muted);
  if (y + 1 < bottom) ++y;
  if (y < bottom) {
    const auto name = customDefaultName(state, saved);
    const auto value = clipToWidth(name, width / 2);
    const int start = width - static_cast<int>(textWidth(value));
    line(frame, x, y, start, L"F4", Style::FooterKey);
    line(frame, x + 3, y, start - 4, msg::tr(MsgId::SettingsDefaultView), Style::Muted);
    line(frame, x + start, y++, width - start, value, Style::Value);
  }
  if (split) renderCustomAssistant(frame, state, x + width + 3, 0, span - width - 3, bottom);
  else renderCustomAssistant(frame, state, x, y, width, bottom);

  if (state.promptNotice && state.promptNotice != MsgId::PromptCopied) {
    const auto notice = msg::tr(*state.promptNotice);
    footer(textWidth(notice) <= static_cast<std::size_t>(span) ? notice : L"ai-z --agent prompt");
  } else if (state.customImportPending) footer(msg::tr(MsgId::CustomImportPending));
  else if (!state.customImportError.empty()) footer(wideText(state.customImportError), Style::Warning);
  else if (state.customImportDone) footer(msg::tr(MsgId::CustomImportDone));
  else if (!saved && cfg.customView != kDefaultCustomView) footer(msg::tr(MsgId::CustomFallback), Style::Warning);
  else {
    const auto hint = msg::tr(MsgId::CustomPickerHint);
    footer(textWidth(hint) <= static_cast<std::size_t>(span) ? hint : msg::tr(MsgId::CustomPickerHintShort));
  }
}

}  // namespace aiz
