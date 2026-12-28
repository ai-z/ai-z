#include "tui_widgets.h"
#include "../dmon_columns.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace aiz {

bool DmonView::available(std::string_view column, std::optional<std::size_t> focus) const {
  if (focus) return *focus < reported.size() && reported[*focus].contains(column);
  return std::any_of(reported.begin(), reported.end(), [&](const auto& gpu) { return gpu.contains(column); });
}

static void ensureTimelineCapacity(Timeline& tl, std::size_t desiredCapacity) {
  if (tl.capacity() >= desiredCapacity) return;
  Timeline resized(desiredCapacity);
  for (double v : tl.values()) {
    resized.push(v);
  }
  tl = std::move(resized);
}

bool showClientActivity(const GpuTelemetrySnapshot& gpu, const CustomGpuHistory* history) {
  if (gpu.utilPct) return false;
  if (gpu.clientBusyPct) return true;
  // Keep a gap on the same chart when a client exits between polls.
  return history && history->clientBusy.size() && std::isfinite(history->clientBusy.max()) &&
         (!history->usage.size() || !std::isfinite(history->usage.max()));
}

void updateDashboardHistory(TuiState& state, const Config& cfg, SampleClock::time_point now) {
  auto& history = state.customHistory;
  const auto& latest = state.latest;
  // Keep enough history for every zoom level. Save the polling interval
  // alongside each time so changing speed cannot rewrite earlier gaps.
  const auto refresh = std::max(1u, cfg.refreshMs);
  const auto samples = 1000ull * std::max(300u, cfg.peakWindowSec) / refresh;
  // Retain the complete leftmost column across resizes. On a two-column
  // chart it can extend a full window past the cutoff. Keep the prior poll
  // as well, so wide charts can reconstruct the first visible interval.
  const auto requested = 2 * std::max<std::uint64_t>(cfg.timelineSamples, samples) + 2;
  const auto capacity = std::max<std::size_t>(history.cpu.capacity(), std::min<std::uint64_t>(Config::maxTimelineSamples, requested));
  history.times.push_back({now, std::chrono::milliseconds(refresh)});
  while (history.times.size() > capacity) history.times.pop_front();
  const auto push = [&](DashboardSeries& series, std::optional<double> value) {
    ensureTimelineCapacity(series, capacity);
    if (value && std::isfinite(*value)) series.maximumSeen = std::max(series.maximumSeen, *value);
    series.push(value.value_or(std::numeric_limits<double>::quiet_NaN()));
  };
  const auto pushSample = [&](DashboardSeries& series, const std::optional<Sample>& value) {
    push(series, value ? std::optional{value->value} : std::nullopt);
  };
  pushSample(history.pcieRx, latest.pcieRx);
  pushSample(history.pcieTx, latest.pcieTx);
  pushSample(history.cpu, latest.cpu);
  pushSample(history.hottestCore, latest.cpuMax);
  pushSample(history.ram, latest.ramPct);
  push(history.ramUsedGiB, latest.ram ? std::optional{latest.ram->usedGiB} : std::nullopt);
  push(history.ramTotalGiB, latest.ram ? std::optional{latest.ram->totalGiB} : std::nullopt);
  pushSample(history.diskRead, latest.diskRead);
  pushSample(history.diskWrite, latest.diskWrite);
  pushSample(history.networkRx, latest.netRx);
  pushSample(history.networkTx, latest.netTx);
  std::erase_if(history.inference, [&](const auto& entry) {
    return std::none_of(latest.inference.begin(), latest.inference.end(),
                        [&](const auto& server) { return server.id == entry.first; });
  });
  for (const auto& server : latest.inference) {
    auto& series = history.inference[server.id];
    push(series.generation, server.generation);
    push(series.prompt, server.prompt);
    push(series.queued, server.queued);
    push(series.kv, server.kvPct);
  }
  const auto gpuCount = latest.gpus.size();
  // Save the complete poll once, including integer counters that cannot be
  // recovered from graph samples. Redrawing or changing columns never polls.
  auto& table = state.dmon;
  if (table.reported.size() != gpuCount) {
    table.reported.assign(gpuCount, {});
    table.samples.clear();
    table.rowsBack = 0;
    table.column = 0;
  }
  if (gpuCount) {
    table.samples.push_back({dmon::sampleTime(), latest.gpus});
    while (table.samples.size() > std::clamp(cfg.timelineSamples, 1u, Config::maxTimelineSamples)) table.samples.pop_front();
    if (table.rowsBack) {
      const int rows = state.dmonFocus() ? 1 : static_cast<int>(gpuCount);
      table.rowsBack = std::min(table.rowsBack + rows, static_cast<int>(table.samples.size()) * rows - 1);
    }
  }
  history.gpus.resize(gpuCount);
  for (std::size_t i = 0; i < gpuCount; ++i) {
    auto& series = history.gpus[i];
    const auto& gpu = latest.gpus[i];
    dmon::recordReportedColumns(gpu, table.reported[i]);
    push(series.usage, gpu.utilPct);
    push(series.clientBusy, gpu.clientBusyPct);
    push(series.smActivity, gpu.smActivePct);
    push(series.power, gpu.watts);
    push(series.temperature, gpu.tempC);
    push(series.clock, gpu.gpuClockMHz);
    push(series.vram, gpu.vramPercent());
    push(series.memoryActivity, gpu.memActivityPct);
    push(series.encoderUsage, gpu.encoderUtilPct);
    push(series.decoderUsage, gpu.decoderUtilPct);
    push(series.memoryClock, gpu.memClockMHz);
    push(series.throttled, gpu.throttled);
    push(series.hotspotC, gpu.hotspotC);
    push(series.memoryTempC, gpu.memoryTempC);
    push(series.voltageMv, gpu.voltageMv);
    push(series.fanRpm, gpu.fanRpm);
    push(series.fanPct, gpu.fanPct);
    push(series.gttUsedGiB, gpu.gttUsedGiB);
    push(series.computeUtilPct, gpu.computeUtilPct);
    push(series.renderUtilPct, gpu.renderUtilPct);
    push(series.copyUtilPct, gpu.copyUtilPct);
    push(series.mediaEnhancementUtilPct, gpu.mediaEnhancementUtilPct);
    push(series.threeDUtilPct, gpu.threeDUtilPct);
    push(series.euActivePct, gpu.euActivePct);
    push(series.euStallPct, gpu.euStallPct);
    push(series.euIdlePct, gpu.euIdlePct);
    push(series.memoryReadMBps, gpu.memoryReadMBps);
    push(series.memoryWriteMBps, gpu.memoryWriteMBps);
    push(series.memoryBandwidthPct, gpu.memoryBandwidthPct);
    push(series.xeLinkRxMBps, gpu.xeLinkRxMBps);
    push(series.xeLinkTxMBps, gpu.xeLinkTxMBps);
    push(series.packagePowerWatts, gpu.packagePowerWatts);
    push(series.boardTempC, gpu.boardTempC);
    push(series.regulatorTempC, gpu.regulatorTempC);
    push(series.videoActivityPct, gpu.videoActivityPct);
    push(series.pcieRx, gpu.pcieRxMBps);
    push(series.pcieTx, gpu.pcieTxMBps);
    push(series.pcieTotal, gpu.pcieTotalGBps());
    push(series.pcieLoad, pcieLoadPct(gpu));
    push(series.pcieGen, gpu.pcieLinkGen);
    push(series.pcieWidth, gpu.pcieLinkWidth);
    push(series.pcieEstimated, estimatedPcieLoad(gpu));
  }
}

namespace {

static constexpr int kTimelineHeaderRows = 1;
static constexpr int kTimelineFooterRows = 1;
static constexpr int kCpuMeterGap = 2;

struct CpuBarsLayout {
  int columns = 0;
  int labelWidth = 0;
  bool showGroup = false;
  bool busiest = false;
  std::size_t perPage = 0;
  std::size_t pageCount = 0;
  std::size_t page = 0;
  int rows = 0;
};

static std::string cpuMeterLabel(const CpuCoreUsage& cpu, bool showGroup) {
  return (showGroup ? std::to_string(cpu.group) + "," : "") + std::to_string(cpu.index);
}

static CpuBarsLayout cpuBarsLayout(const TuiState& state, const Viewport& vp, CpuMeters mode, int maxRows = -1) {
  const auto& cores = state.latest.cpuCores;
  if (cores.empty() || mode == CpuMeters::Compact) return {};

  const int bodyRows = vp.height - kTimelineHeaderRows - kTimelineFooterRows;
  const int budget = maxRows >= 0 ? maxRows : std::min(bodyRows - 3, std::max(2, bodyRows / 3));
  if (budget <= 0) return {};

  CpuBarsLayout layout;
  layout.showGroup = std::any_of(cores.begin(), cores.end(), [](const auto& cpu) { return cpu.group != 0; });
  for (const auto& cpu : cores) {
    layout.labelWidth = std::max(layout.labelWidth, static_cast<int>(cpuMeterLabel(cpu, layout.showGroup).size()));
  }
  if (vp.width < layout.labelWidth + 8) return {};

  // Shorter tracks fit three columns in the 50 cells beside an 80-column CPU box.
  const int minColumnWidth = maxRows >= 0 ? layout.labelWidth + 13 : std::max(18, layout.labelWidth + 13);
  const int maxColumns = std::max(1, (vp.width + kCpuMeterGap) / (minColumnWidth + kCpuMeterGap));
  layout.columns = static_cast<int>(std::min(cores.size(), static_cast<std::size_t>(maxColumns)));
  const auto fullCapacity = static_cast<std::size_t>(layout.columns) * budget;
  if (mode == CpuMeters::Busiest) {
    layout.busiest = true;
    layout.perPage = std::min({fullCapacity, cores.size(), std::size_t{4}});
    layout.columns = std::min(layout.columns, static_cast<int>(layout.perPage));
    layout.pageCount = 1;
  } else if (cores.size() <= fullCapacity) {
    layout.perPage = cores.size();
    layout.pageCount = 1;
  } else if (maxRows >= 0 || budget > 1) {
    // The CPU box has space for a page indicator beside the meters.
    const int rows = maxRows >= 0 ? budget : budget - 1;
    layout.perPage = static_cast<std::size_t>(layout.columns) * rows;
    layout.pageCount = (cores.size() - 1) / layout.perPage + 1;
    layout.page = std::min(state.cpuBarsPage, layout.pageCount - 1);
  } else {
    return {};
  }
  layout.rows = static_cast<int>((layout.perPage + layout.columns - 1) / layout.columns)
                + (layout.pageCount > 1 && maxRows < 0 ? 1 : 0);
  return layout;
}

static std::string rightAlign(std::string s, std::size_t w) {
  if (s.size() > w) s.resize(w);
  if (s.size() < w) s.insert(0, w - s.size(), ' ');
  return s;
}

static std::string fmt1(double v);

static std::string pcieLinkSummary(const GpuTelemetrySnapshot& gpu) {
  auto text = pcieLinkText(gpu);
  if (const auto cap = gpu.pcieCapacityGBps()) text += " " + fmt1(*cap) + " GB/s each way";
  return text;
}

static std::string fmt0(double v) {
  char buf[64]{};
  std::snprintf(buf, sizeof(buf), "%.0f", v);
  return std::string(buf);
}

static std::string fmt1(double v) {
  char buf[64]{};
  std::snprintf(buf, sizeof(buf), "%.1f", v);
  return std::string(buf);
}

static void drawCpuMeters(Frame& out, int top, const TuiState& state, const Config& cfg,
                          const CpuBarsLayout& layout, int left = 0) {
  const auto& cores = state.latest.cpuCores;
  if (!layout.pageCount) return;
  std::vector<std::size_t> busiest;
  if (layout.busiest) {
    for (std::size_t i = 0; i < cores.size(); ++i) busiest.push_back(i);
    std::partial_sort(busiest.begin(), busiest.begin() + layout.perPage, busiest.end(), [&](auto a, auto b) {
      if (cores[a].busyPct == cores[b].busyPct) return a < b;
      return cores[a].busyPct > cores[b].busyPct;
    });
    // Keep the chosen cores in hardware order so their IDs do not jump on every poll.
    std::sort(busiest.begin(), busiest.begin() + layout.perPage);
  }
  const auto start = layout.page * layout.perPage;
  const auto end = std::min(start + layout.perPage, cores.size());
  const auto columns = static_cast<std::size_t>(layout.columns);
  const int columnWidth = (out.width - left - (layout.columns - 1) * kCpuMeterGap) / layout.columns;
  const int barWidth = columnWidth - layout.labelWidth - 7;

  for (std::size_t i = start; i < end; ++i) {
    const auto& cpu = cores[busiest.empty() ? i : busiest[i]];
    const int x = left + static_cast<int>((i - start) % columns) * (columnWidth + kCpuMeterGap);
    const int y = top + static_cast<int>((i - start) / columns);
    const auto label = rightAlign(cpuMeterLabel(cpu, layout.showGroup), layout.labelWidth);
    drawText(out, x, y, wideText(label + " ["), metricNameStyle(cfg));

    int filled = 0;
    std::string value = "--";
    if (cpu.busyPct) {
      filled = static_cast<int>(std::round(*cpu.busyPct * barWidth / 100.0));
      filled = std::clamp(filled, 0, barWidth);
      value = fmt0(*cpu.busyPct) + "%";
    }
    const int barX = x + layout.labelWidth + 2;
    if (left && cpu.busyPct) drawText(out, barX, y, std::wstring(barWidth, L'·'), Style::Muted);
    drawText(out, barX, y, std::wstring(filled, left ? L'▆' : L'|'),
             cfg.colorTheme == ColorTheme::Colorful ? Style::Cpu : Style::Hot);
    drawText(out, barX + barWidth, y, wideText(rightAlign(value, 4) + "]"), Style::Default);
  }

  if (layout.pageCount == 1 || left > 0) return;
  const int pageRows = static_cast<int>(layout.perPage / columns);
  const std::string range = "CPU " + std::to_string(start + 1) + "-" + std::to_string(end) +
      "/" + std::to_string(cores.size());
  const std::string hint = range + "  PgUp/PgDn";
  drawText(out, left, top + pageRows,
           wideText(hint.size() <= static_cast<std::size_t>(out.width - left) ? hint : range), Style::Value);
}

static std::string temperatureText(double c, const Config& cfg) {
  return fmt0(displayTemperature(c, cfg)) + (cfg.fahrenheit ? "F" : "C");
}

using i18n::MsgId;
using i18n::tr;

std::wstring label(MsgId id) { return std::wstring(tr(id)); }

std::string reading(std::optional<double> value, const std::string& suffix) {
  return value ? fmt0(*value) + suffix : "N/A";
}

Style accent(const Config& cfg, ViewMetric metric) {
  const auto style = metricAccent(cfg, metric);
  return style == Style::Default ? Style::Value : style;
}

}  // namespace

// The OS sampler reports binary GiB. Convert to decimal GB only for display.
std::string ramAmount(double usedGiB, double totalGiB, int width, std::optional<double> pct) {
  if (!std::isfinite(usedGiB) || !std::isfinite(totalGiB) || usedGiB < 0 || totalGiB <= 0) return {};
  constexpr double gbPerGiB = 1073741824.0 / 1e9;
  const auto used = fmt1(usedGiB * gbPerGiB);
  auto total = fmt1(totalGiB * gbPerGiB);
  if (total.ends_with(".0")) total.resize(total.size() - 2);
  const auto fits = [width](const std::string& text) { return static_cast<int>(text.size()) <= width; };
  const auto full = used + " GB/" + total + " GB";
  const auto compact = used + "/" + total + " GB";
  if (pct) {
    const auto percent = "  " + fmt1(*pct) + "%";
    if (fits(full + percent)) return full + percent;
    const auto rounded = "  " + fmt0(*pct) + "%";
    if (fits(full + rounded)) return full + rounded;
    if (fits(compact + percent)) return compact + percent;
    if (fits(compact + rounded)) return compact + rounded;
  }
  if (fits(full)) return full;
  if (fits(compact)) return compact;
  const auto small = fmt0(usedGiB * gbPerGiB) + "/" + fmt0(totalGiB * gbPerGiB) + "G";
  return fits(small) ? small : "";
}

std::wstring busiestCpu(const TelemetrySnapshot& latest) {
  const auto& cores = latest.cpuCores;
  const auto it = std::max_element(cores.begin(), cores.end(),
      [](const auto& a, const auto& b) { return a.busyPct < b.busyPct; });
  if (it == cores.end() || !it->busyPct) return {};
  const bool groups = std::any_of(cores.begin(), cores.end(), [](const auto& c) { return c.group != 0; });
  return L"#" + wideText(cpuMeterLabel(*it, groups)) + L" " + wideText(reading(it->busyPct, "%"));
}

namespace {

// A panel references a single device or server for both its live reading and
// history. Only the explicitly named PCIe total spans multiple devices.
struct DeviceLabel {
  std::string id;
  std::string title;
  std::optional<std::size_t> gpu = std::nullopt;
};

constexpr char kIoDevice[] = "I/O";

struct Panel {
  ViewMetric metric;
  std::string title;
  std::optional<double> value;
  std::string unit;
  const DashboardSeries* series = nullptr;
  std::string context;
  std::string missing = "N/A";
  double powerLimitWatts = 0;
  double pairedPeak = 0;
  DeviceLabel device{};
  std::string note{};
  const RamUsage* ram = nullptr;
  const DashboardSeries* overlay = nullptr;
  std::optional<double> overlayValue = std::nullopt;
  const DashboardSeries* overlayEstimates = nullptr;
  bool overlayEstimated = false;
};

const DashboardSample& sampleFor(const TuiState& state) {
  if (state.dashboard() == Screen::Timelines && state.frozen) return *state.frozen;
  return state;
}

std::vector<Panel> panelsFor(const TuiState& state, const Config& cfg) {
  const bool bars = isBarsView(state, cfg);
  const auto& sample = sampleFor(state);
  const auto& live = sample.latest;
  const auto& history = sample.customHistory;
  const auto focus = state.selectedGpu();
  const auto& gpus = live.gpus;
  const bool fleet = !focus && gpus.size() > 1;
  const auto preset = state.editingSettings() ? TimelinePreset::Saved : state.preset;
  const bool activity = preset == TimelinePreset::Activity;
  const bool inference = preset == TimelinePreset::Inference;
  const bool training = preset == TimelinePreset::Training;
  const bool thermal = preset == TimelinePreset::Thermal;
  const bool saved = preset == TimelinePreset::Saved;
  std::vector<Panel> panels;
  DeviceLabel device;
  auto add = [&](ViewMetric metric, std::string title, std::optional<double> value,
                 std::string unit, const DashboardSeries* series, std::string context = {}) {
    panels.push_back({metric, std::move(title), value, std::move(unit), series, std::move(context)});
    panels.back().device = device;
  };
  auto host = [&](ViewMetric metric, const std::string& title, const std::optional<Sample>& value,
                  const char* unit, const DashboardSeries& series, const std::string& context) {
    switch (metric) {
      case ViewMetric::CpuUsage:
      case ViewMetric::CpuHottestCore: device = {"CPU", state.cpuDevice}; break;
      case ViewMetric::RamUsage:
        device = bars ? DeviceLabel{"CPU", state.cpuDevice} : DeviceLabel{"Memory", state.ramDevice};
        break;
      case ViewMetric::DiskRead:
      case ViewMetric::DiskWrite:
        device = (bars || activity) ? DeviceLabel{kIoDevice, {}} : DeviceLabel{"Disk", state.diskDevice};
        break;
      case ViewMetric::NetworkRx:
      case ViewMetric::NetworkTx:
        device = (bars || activity) ? DeviceLabel{kIoDevice, {}} : DeviceLabel{"Network", state.netDevice};
        break;
      default: device = {"PCIe", context}; break;
    }
    add(metric, title, value ? std::optional{value->value} : std::nullopt, unit, &series);
    if (bars && metric == ViewMetric::RamUsage && live.ram) panels.back().ram = &*live.ram;
  };

  auto adapters = [&](auto fn) {
    for (std::size_t i = 0; i < gpus.size(); ++i) {
      if (focus && i != *focus) continue;
      const auto* series = i < history.gpus.size() ? &history.gpus[i] : nullptr;
      const auto name = i < state.gpuDeviceNames.size() ? state.gpuDeviceNames[i] : "";
      device = {"GPU " + std::to_string(i), name, i};
      fn(gpus[i], series);
    }
  };

  const auto enabled = [&](bool timeline, bool bar) {
    return bars ? (activity || saved) && bar : saved && timeline;
  };

  const auto cpu = [&] {
    const bool usage = training || (bars ? cfg.showCpuBars : cfg.showCpu);
    const bool hottest = training || (bars ? cfg.showCpuHotBars : cfg.showCpuHot);
    if (usage)
      host(ViewMetric::CpuUsage, "Usage", live.cpu, "%", history.cpu, state.cpuDevice);
    if (hottest && usage && !bars) {
      // The highest core is an upper bound on the same 0–100% plot.
      panels.back().overlay = &history.hottestCore;
      if (live.cpuMax) panels.back().overlayValue = live.cpuMax->value;
    } else if (hottest) {
      host(ViewMetric::CpuHottestCore, "Hottest Core", live.cpuMax, "%", history.hottestCore, {});
    }
  };

  const auto gpuUsage = [&](const GpuTelemetrySnapshot& gpu, const CustomGpuHistory* h) {
    if (showClientActivity(gpu, h)) {
      add(ViewMetric::GpuClientBusy, "Clients", gpu.clientBusyPct, "%", h ? &h->clientBusy : nullptr);
      return;
    }
    add(ViewMetric::GpuUsage, "Usage", gpu.utilPct, "%", h ? &h->usage : nullptr);
    if (bars || !cfg.showPcieOverlay || !h) return;
    const auto load = pcieLoadPct(gpu);
    if (!load && (!h->pcieLoad.size() || !std::isfinite(h->pcieLoad.max()))) return;
    auto& panel = panels.back();
    panel.overlay = &h->pcieLoad;
    panel.overlayValue = load;
    panel.overlayEstimates = &h->pcieEstimated;
    panel.overlayEstimated = estimatedPcieLoad(gpu);
  };

  // Compare reads with writes and receives with sends on the same scale.
  // Network histories are opt-in through Saved. Activity keeps the disk pair.
  const auto systemIo = [&] {
    const bool diskHistory = activity && !bars;
    const auto first = panels.size();
    if (diskHistory || training || enabled(cfg.showDiskRead, cfg.showDiskReadBars))
      host(ViewMetric::DiskRead, "Disk Read", live.diskRead, units::mebibytesPerSecond, history.diskRead, state.diskDevice);
    if (diskHistory || enabled(cfg.showDiskWrite, cfg.showDiskWriteBars))
      host(ViewMetric::DiskWrite, "Disk Write", live.diskWrite, units::mebibytesPerSecond, history.diskWrite, state.diskDevice);
    const auto network = panels.size();
    if (enabled(cfg.showNetRx, cfg.showNetRxBars))
      host(ViewMetric::NetworkRx, "Net RX", live.netRx, units::mebibytesPerSecond, history.networkRx, state.netDevice);
    if (enabled(cfg.showNetTx, cfg.showNetTxBars))
      host(ViewMetric::NetworkTx, "Net TX", live.netTx, units::mebibytesPerSecond, history.networkTx, state.netDevice);
    if (!bars && !activity) return;
    const auto pair = [&](std::size_t start, std::size_t end, const std::string& name) {
      if (start == end) return;
      panels[start].context = name;
      if (end - start == 2) {
        auto& a = panels[start];
        auto& b = panels[start + 1];
        a.pairedPeak = b.pairedPeak = std::max({a.series->maximumSeen, b.series->maximumSeen,
                                                a.value.value_or(0), b.value.value_or(0)});
      }
    };
    pair(first, network, state.diskDevice);
    pair(network, panels.size(), state.netDevice);
  };

  // The opening view compares GPUs before showing host or server activity.
  // An absent reading after a valid one is a gap, not a layout change.
  if (activity) {
    adapters([&](const auto& gpu, const CustomGpuHistory* h) {
      const bool usage = !bars || cfg.showGpuBars;
      if (usage) gpuUsage(gpu, h);
      if (bars && cfg.showVramBars)
        add(ViewMetric::GpuVramUsage, "VRAM", gpu.vramPercent(), "%", h ? &h->vram : nullptr);
      if (usage && (gpu.smActivePct || (h && h->smActivity.size() && std::isfinite(h->smActivity.max()))))
        add(ViewMetric::GpuUsage, "SM", gpu.smActivePct, "%", h ? &h->smActivity : nullptr);
    });
    cpu();
    if (bars && cfg.showRamBars)
      host(ViewMetric::RamUsage, "RAM", live.ramPct, "%", history.ram, state.ramDevice);
    systemIo();
  }

  if (((activity || (saved && !bars)) && cfg.showInference) || inference) {
    int serverIndex = 0;
    for (const auto& server : live.inference) {
      ++serverIndex;
      if (activity && (server.engine == "Ollama" || server.source == "unavailable" ||
                       server.source == "file" || server.source == "journal")) continue;
      const auto it = history.inference.find(server.id);
      const auto* rates = it == history.inference.end() ? nullptr : &it->second;
      std::string name = server.engine;
      if (server.pid) name += " #" + std::to_string(server.pid);
      else if (!server.address.empty()) name += " " + server.address;
      else name += " #" + std::to_string(serverIndex);
      device = {"llm:" + server.id, name};
      if (server.engine == "Ollama" || server.source == "unavailable") {
        add(ViewMetric::LlmModel, "Model", {}, "", nullptr);
        panels.back().missing = server.model.empty() ? "N/A" : server.model;
        continue;
      }
      const bool log = server.source == "file" || server.source == "journal";
      std::string context;
      if (server.active) context += "Active " + fmt0(*server.active) + "  ";
      if (server.queued && !inference) context += "Queued " + fmt0(*server.queued) + "  ";
      if (server.kvPct) context += "KV " + fmt0(*server.kvPct) + "%  ";
      if (!log && server.lastGeneration) context += "Last " + fmt1(*server.lastGeneration) + " tok/s";
      const auto timing = server.engine == "vLLM" ? "Log avg" : "Last";
      add(ViewMetric::LlmGeneration, log ? timing : "Generation",
          log ? server.lastGeneration : server.generation, "tok/s",
          !log && rates ? &rates->generation : nullptr, context);
      if (inference && !log) {
        add(ViewMetric::LlmPrompt, "Prompt", server.prompt, "tok/s", rates ? &rates->prompt : nullptr);
        if (server.queued || (rates && rates->queued.size() && std::isfinite(rates->queued.max())))
          add(ViewMetric::LlmQueued, "Queued", server.queued, "", rates ? &rates->queued : nullptr);
      }
    }
  }

  if (activity) return panels;
  if (training || saved) cpu();
  if (training || enabled(cfg.showRam, cfg.showRamBars))
    host(ViewMetric::RamUsage, "RAM", live.ramPct, "%", history.ram, state.ramDevice);
  if (training || inference || enabled(cfg.showGpu, cfg.showGpuBars)) adapters(gpuUsage);

  const bool rx = training || enabled(cfg.showPcieRx, cfg.showPcieRxBars);
  const bool tx = training || enabled(cfg.showPcieTx, cfg.showPcieTxBars);
  // Windows can supply a system counter without per-adapter attribution.
  const bool systemPcie = !focus && live.pcieRx && live.pcieRx->label == "pdh";
  if (systemPcie) {
    if (rx) host(ViewMetric::GpuPcieRx, "System PCIe RX", live.pcieRx, units::mebibytesPerSecond, history.pcieRx, {});
    if (tx) host(ViewMetric::GpuPcieTx, "System PCIe TX", live.pcieTx, units::mebibytesPerSecond, history.pcieTx, {});
  } else if (rx || tx) {
    bool directional = false;
    std::size_t reporting = 0;
    bool estimated = false;
    adapters([&](const auto& gpu, const CustomGpuHistory* h) {
      if (gpu.pcieCombinedGBps || !gpu.pcieTrafficNote.empty()) {
        add(ViewMetric::GpuPcieTotal, (gpu.pcieCombinedGBps ? "PCIe RX+TX" : "PCIe RX/TX"),
            gpu.pcieCombinedGBps, "GB/s", h && gpu.pcieCombinedGBps ? &h->pcieTotal : nullptr);
        panels.back().note = gpu.pcieTrafficNote;
      } else if (fleet) {
        directional = true;
        if (gpu.pcieRxMBps || gpu.pcieTxMBps) ++reporting;
        estimated |= gpu.pcieEstimated;
      } else {
        const std::string title = gpu.pcieEstimated ? "PCIe est. " : "PCIe ";
        if (rx) add(ViewMetric::GpuPcieRx, title + "RX", gpu.pcieRxMBps, units::mebibytesPerSecond, h ? &h->pcieRx : nullptr);
        if (tx) add(ViewMetric::GpuPcieTx, title + "TX", gpu.pcieTxMBps, units::mebibytesPerSecond, h ? &h->pcieTx : nullptr);
      }
    });
    if (directional) {
      const std::string title = estimated ? "Total PCIe est. " : "Total PCIe ";
      const auto scope = std::to_string(reporting) + "/" + std::to_string(gpus.size()) + " GPUs";
      if (rx) host(ViewMetric::GpuPcieRx, title + "RX", live.pcieRx, units::mebibytesPerSecond, history.pcieRx, scope);
      if (tx) host(ViewMetric::GpuPcieTx, title + "TX", live.pcieTx, units::mebibytesPerSecond, history.pcieTx, scope);
    }
  }

  adapters([&](const auto& gpu, const CustomGpuHistory* h) {
    if (enabled(cfg.showVram, cfg.showVramBars)) {
      const auto capacity = gpu.vramPercent() ? fmt1(*gpu.vramUsedGiB) + "/" + fmt1(*gpu.vramTotalGiB) + " GiB" : "";
      add(ViewMetric::GpuVramUsage, "VRAM", gpu.vramPercent(), "%", h ? &h->vram : nullptr, capacity);
    }
    if (inference || enabled(cfg.showGpuMem, cfg.showGpuMemBars))
      add(ViewMetric::GpuMemoryActivity, "MemCtrl", gpu.memActivityPct, "%", h ? &h->memoryActivity : nullptr);
    if (thermal || inference || (saved && !bars && cfg.showGpuPower)) {
      add(ViewMetric::GpuPower, "Power", gpu.watts, "W", h ? &h->power : nullptr);
      panels.back().powerLimitWatts = gpu.powerLimitWatts.value_or(0);
    }
    if (thermal || (saved && !bars && cfg.showGpuTemp))
      add(ViewMetric::GpuTemperature, "Temp", gpu.tempC, cfg.fahrenheit ? "F" : "C", h ? &h->temperature : nullptr);
    if (thermal)
      add(ViewMetric::GpuHotspot, "Hotspot", gpu.hotspotC, cfg.fahrenheit ? "F" : "C", h ? &h->hotspotC : nullptr);
    if (thermal || enabled(cfg.showGpuClock, cfg.showGpuClockBars))
      add(ViewMetric::GpuClock, "Clock", gpu.gpuClockMHz, "MHz", h ? &h->clock : nullptr);
    if (thermal)
      add(ViewMetric::GpuThrottled, "Throttled", gpu.throttled, "", h ? &h->throttled : nullptr);
    if (enabled(cfg.showGpuMemClock, cfg.showGpuMemClockBars))
      add(ViewMetric::GpuMemoryClock, "Mem clock", gpu.memClockMHz, "MHz", h ? &h->memoryClock : nullptr);
    const bool enc = enabled(cfg.showGpuEnc, cfg.showGpuEncBars);
    const bool dec = enabled(cfg.showGpuDec, cfg.showGpuDecBars);
    if ((enc || dec) && gpu.hasCombinedVideoOnly()) {
      add(ViewMetric::GpuVideo, intelMediaSource(gpu) ? "Media" : "Video (VCN)", gpu.videoActivityPct, "%",
          h ? &h->videoActivityPct : nullptr);
    } else {
      if (enc) add(ViewMetric::GpuEncoderUsage, "Enc", gpu.encoderUtilPct, "%", h ? &h->encoderUsage : nullptr);
      if (dec) add(ViewMetric::GpuDecoderUsage, "Dec", gpu.decoderUtilPct, "%", h ? &h->decoderUsage : nullptr);
    }
  });

  systemIo();
  return panels;
}

double windowSeconds(const Config& cfg, unsigned zoomSeconds = 0) {
  if (zoomSeconds) return zoomSeconds;
  return std::clamp(cfg.timelineSamples, 1u, Config::maxTimelineSamples) * static_cast<double>(std::max(1u, cfg.refreshMs)) / 1000;
}

std::string secondsText(double seconds) {
  return (seconds == std::floor(seconds) ? fmt0(seconds) : fmt1(seconds)) + "s";
}

struct Window {
  struct Poll {
    double age;
    int first, last;  // Inclusive columns covered by the interval ending at this poll.
  };
  double seconds;
  double peakSeconds;
  int columns;
  std::vector<Poll> polls;  // Newest first, shared by all charts.
  std::size_t cursor = 0;

  Window(const TuiState& state, const Config& cfg, int width)
      : seconds(windowSeconds(cfg, state.zoomSeconds)), peakSeconds(cfg.peakWindowSec), columns(width) {
    if (state.dashboard() == Screen::Timelines)
      layout(sampleFor(state).customHistory, state.cursorAgo);
  }

  // Other dashboards follow their own live or frozen history, independently
  // of zoom and cursor settings on Timelines.
  Window(const CustomViewHistory& history, const Config& cfg, int width)
      : seconds(windowSeconds(cfg)), peakSeconds(seconds), columns(width) {
    layout(history, 0);
  }

  void layout(const CustomViewHistory& history, std::size_t cursorAgo) {
    const auto& times = history.times;
    if (times.empty()) return;

    // Anchor column boundaries to the clock. Scrolling translates completed
    // columns by whole cells, keeping the same samples together at any zoom.
    const int right = std::max(0, columns - 1);
    const auto windowMs = std::llround(seconds * 1000);
    const auto tick = [&](SampleClock::time_point time) {
      const auto ms = std::chrono::duration<long double, std::milli>(time.time_since_epoch()).count();
      return static_cast<std::int64_t>(std::floor(ms * right / windowMs));
    };
    const auto edge = tick(times.back().time);
    const auto column = [&](SampleClock::time_point time) {
      return static_cast<int>(std::clamp<std::int64_t>(right - (edge - tick(time)), -1, right));
    };

    polls.reserve(times.size());
    for (std::size_t n = times.size(); n > 0; --n) {
      const auto& poll = times[n - 1];
      const auto age = std::chrono::duration<double>(times.back().time - poll.time).count();
      // Clip whole columns. The oldest column can straddle the exact time
      // cutoff and must retain its polls until it moves off the left edge.
      const int last = right == 0 && age > seconds ? -1 : column(poll.time);
      if (last < 0 && age > peakSeconds) break;
      int first = last;
      if (last >= 0 && n > 1) {
        // Share boundaries between consecutive polls. Allow scheduling jitter,
        // but cover only one interval after a missed poll or a longer stall.
        const auto previous = times[n - 2].time;
        const auto start = poll.time - previous > poll.interval + poll.interval / 2
                               ? poll.time - poll.interval : previous;
        first = std::min(last, column(start) + 1);
      }
      if (last >= 0 && age <= seconds && polls.size() <= cursorAgo) cursor = polls.size();
      polls.push_back({age, first, last});
    }
  }
};

struct TimelineDevice {
  DeviceLabel label;
  std::vector<const Panel*> metrics;
  bool folded;
  int rows = 1;
  int count() const { return static_cast<int>(metrics.size()); }
};

// Use the same grouping, visible range and focus for painting and key handling.
// A device normally stays together. Only scroll inside it if it cannot fit
// at the minimum chart height.
struct DevicePage {
  std::vector<TimelineDevice> devices;
  int selected = 0, first = 0, end = 0;
  int offset = 0, limit = 0, capacity;
  bool activity, bars, hints, ruler;
  int chartX, top, room;
  int scaleWidth = 0;
  CpuBarsLayout cpu;
  int cpuIndex = -1;
  int count() const { return static_cast<int>(devices.size()); }
  int chartCapacity(const TimelineDevice& d) const {
    return activity && !bars && d.label.id == kIoDevice ? std::max(1, room - 1) : capacity;
  }

  // Share the upper half between visible GPUs. Keep a minimum height for
  // each GPU plot and put the host charts together when they need a new page.
  void sizeActivity(int host) {
    if (host < 0 || host + 1 >= count() || devices[host + 1].label.id != kIoDevice) return;
    auto& processor = devices[host];
    auto& io = devices[host + 1];
    if (processor.folded || io.folded) return;
    int gpuMin = 0, expanded = 0;
    for (int i = 0; i < host; ++i) {
      gpuMin += devices[i].rows;
      if (!devices[i].folded) ++expanded;
    }
    const int hostMin = processor.rows + io.rows;
    if (!expanded || gpuMin + hostMin > room) return;
    const int gpuRows = std::clamp(room / 2, gpuMin, room - hostMin);
    int extra = gpuRows - gpuMin;
    for (int i = 0; i < host; ++i) {
      if (devices[i].folded) continue;
      const int add = extra / expanded;
      devices[i].rows += add;
      extra -= add;
      --expanded;
    }
    processor.rows = (room - gpuRows) / 2;
    io.rows = room - gpuRows - processor.rows;
  }

  DevicePage(const std::vector<Panel>& panels, const TuiState& state, const Config& cfg, Viewport vp) {
    bars = isBarsView(state, cfg);
    activity = !state.editingSettings() && state.preset == TimelinePreset::Activity;
    const int width = vp.width;
    chartX = width >= 88 ? 36 : width >= 70 ? 30 : width >= 52 ? 24 : std::min(20, width / 2);
    if (activity && width >= 42)
      chartX = width >= 88 ? 32 : width >= 70 ? 30 : width >= 52 ? 26 : 25;
    if (bars && width < 42) chartX = std::min(20, width * 2 / 3);
    hints = vp.height >= 7;
    ruler = vp.height >= 6 && (!bars || width >= 42);
    top = 1 + ruler;
    room = std::max(0, vp.height - top - 1 - hints);
    const int perMetric = bars || (cfg.compactGraphs && !activity) ? 1 : 2;
    for (const auto& panel : panels) {
      const auto& id = panel.device.id;
      auto it = std::find_if(devices.begin(), devices.end(), [&](const auto& d) { return d.label.id == id; });
      if (it == devices.end()) {
        devices.push_back({panel.device, {}, !state.editingSettings() && state.foldedTimelines.contains(id)});
        it = std::prev(devices.end());
      }
      it->metrics.push_back(&panel);
    }
    // The core grid needs the full line in terminals narrower than 42 columns.
    if (bars && cfg.showCpuBars) {
      for (int i = 0; i < count(); ++i) {
        const auto& d = devices[i];
        if (d.label.id != "CPU" || d.folded) continue;
        if (width < 42) {
          cpu = cpuBarsLayout(state, vp, state.cpuMeters);
          top += cpu.rows;
          room = std::max(0, room - cpu.rows);
        } else {
          cpuIndex = i;
          int budget = std::min(room - d.count() - 2, std::max(2, room / 3));
          if (activity) {
            // Reserve the summary rows first. Page cores before forcing the
            // I/O box onto another page on a single-GPU terminal.
            int spare = room - d.count() - 2;
            int cards = 0;
            for (const auto& group : devices) {
              if (group.label.gpu) {
                spare -= group.folded ? 1 : 5;
                if (!group.folded) ++cards;
              } else if (group.label.id == kIoDevice) {
                spare -= group.folded ? 1 : group.count() + 2;
              }
            }
            if (spare > 0) {
              const int gpuDetail = cards == 1 ? std::clamp(spare - 2, 0, 2) : 0;
              budget = std::min(budget, spare - gpuDetail);
            }
          }
          if (budget > 0)
            cpu = cpuBarsLayout(state, {width - chartX, vp.height}, state.cpuMeters, budget);
        }
      }
    }
    capacity = std::max(1, (room - (activity && !bars ? 1 : 2)) / perMetric);
    if (devices.empty()) return;
    const auto gpu = state.selectedGpu();
    const auto focusId = gpu && (state.timelineDevice.empty() || state.timelineDevice.starts_with("GPU "))
                             ? "GPU " + std::to_string(*gpu) : state.timelineDevice;
    int host = -1;
    for (int i = 0; i < count(); ++i) {
      auto& d = devices[i];
      if (!state.editingSettings() && d.label.id == focusId) selected = i;
      if (d.folded) continue;
      int base = 2 + d.count() * perMetric;
      if (bars) {
        if (activity && d.label.gpu && width >= 42) base = std::max(5, base);
        if (i == cpuIndex) base += cpu.rows;
      } else if (activity) {
        if (d.label.id == "CPU") host = i;
        // In compact layouts each I/O direction needs a single row.
        base = std::max(4, 1 + d.count() * (d.label.id == kIoDevice ? 1 : perMetric));
      }
      d.rows = std::min(room, base);
    }
    if (activity && !bars) sizeActivity(host);
    const auto& focus = devices[selected];
    if (!focus.folded) limit = std::max(0, focus.count() - chartCapacity(focus));
    offset = std::clamp(state.metricOffset, 0, limit);
    // Pack complete pages from the top so Page Down always brings up
    // the next group, even when the last page has room to spare.
    int extra = room;
    for (; end < count(); ++end) {
      int needed = devices[end].rows;
      if (end == host && end + 1 < count() && devices[end + 1].label.id == kIoDevice &&
          needed + devices[end + 1].rows <= room)
        needed += devices[end + 1].rows;
      if (needed > extra) {
        if (end > selected) break;
        first = end;
        extra = room;
      }
      extra -= devices[end].rows;
    }

    if (cpuIndex >= 0 && (cpuIndex < first || cpuIndex >= end)) cpu = {};
    // Non-percentage meters share a right-aligned column for their full scale.
    if (bars && width - chartX >= 24) {
      for (int i = first; i < end; ++i) {
        if (devices[i].folded) continue;
        for (const auto* panel : devices[i].metrics)
          if (panel->unit != "%" && panel->series) scaleWidth = 13;
      }
    }

    // Use spare lines for GPU sensors before adding space between meters.
    // Grow the visible cards together so identical readings stay aligned.
    if (bars && activity && width >= 42) {
      int cards = 0;
      for (int i = first; i < end; ++i)
        if (devices[i].label.gpu && !devices[i].folded) ++cards;
      if (cards) {
        const int grow = std::min(4, extra / cards);
        for (int i = first; i < end; ++i)
          if (devices[i].label.gpu && !devices[i].folded) devices[i].rows += grow;
        extra -= grow * cards;
      }
    }

    // Divide the remaining room among charts, reserving up to two rows per live reading.
    const auto weight = [&](const TimelineDevice& d) {
      return activity && !bars && d.label.id == kIoDevice ? 1 : d.count();
    };
    int metrics = 0;
    for (int i = first; i < end; ++i)
      if (!devices[i].folded) metrics += weight(devices[i]);
    for (int i = first; i < end; ++i) {
      auto& d = devices[i];
      if (d.folded) continue;
      const int more = extra * weight(d) / metrics;
      const int cap = bars && activity && d.label.gpu ? d.rows : 2 + d.count() * 2 + (i == cpuIndex ? cpu.rows : 0);
      const int add = bars || (cfg.compactGraphs && !activity) ? std::min(cap - d.rows, more) : more;
      d.rows += add;
      extra -= add;
      metrics -= weight(d);
    }
  }

  void navigate(TuiState& state, Command cmd) const {
    if (devices.empty()) return;
    const auto& id = devices[selected].label.id;
    if (cmd == Command::Activate || cmd == Command::Left || cmd == Command::Right) {
      const bool fold = cmd == Command::Activate ? !devices[selected].folded : cmd == Command::Left;
      if (fold) state.foldedTimelines.insert(id);
      else state.foldedTimelines.erase(id);
      state.timelineDevice = id;
      state.metricOffset = 0;
      return;
    }
    const bool up = cmd == Command::Up || cmd == Command::CpuBarsPageUp;
    const bool page = cmd == Command::CpuBarsPageUp || cmd == Command::CpuBarsPageDown;
    const int step = up ? -1 : 1;
    const int next = std::clamp(offset + step * (page ? chartCapacity(devices[selected]) : 1), 0, limit);
    if (next != offset) {
      state.metricOffset = next;
      return;
    }
    const int target = page ? (up ? first - 1 : end) : selected + step;
    const auto& device = devices[std::clamp(target, 0, count() - 1)];
    if (device.label.id == id) return;
    state.timelineDevice = device.label.id;
    state.metricOffset = up && !device.folded ? std::max(0, device.count() - chartCapacity(device)) : 0;
  }
};

std::wstring presetName(TimelinePreset preset) {
  switch (preset) {
    case TimelinePreset::Activity: return label(MsgId::MonActivity);
    case TimelinePreset::Training: return label(MsgId::MonTraining);
    case TimelinePreset::Thermal: return label(MsgId::MonThermal);
    case TimelinePreset::Inference: return label(MsgId::MonInference);
    default: return label(MsgId::MonSaved);
  }
}

void header(Frame& out, int width, const TuiState& state, const Config& cfg, const Window& window) {
  const bool bars = isBarsView(state, cfg);
  const auto& live = sampleFor(state).latest;
  std::wstring title;
  if (!bars && state.frozen) {
    title = label(MsgId::ProcPaused);
    if (!window.polls.empty()) {
      const auto age = window.polls[window.cursor].age;
      appendIfFits(title, (age > 0 ? L"-" : L"") + wideText(secondsText(age)), width);
    }
  } else {
    title = L"T " + presetName(state.editingSettings() ? TimelinePreset::Saved : state.preset);
    if (bars) {
      const auto name = label(MsgId::FooterViewBars);
      if (state.dashboard() == Screen::CustomPreview)
        title = customPreviewTitle(state) + L" | " + name;
      else if (textWidth(name) + 3 + textWidth(title) <= static_cast<std::size_t>(width))
        title = name + L"   " + title;
    }
    if (!bars) appendIfFits(title, wideText(secondsText(window.seconds)), width);
    else if (const auto hot = busiestCpu(live); !hot.empty())
      appendIfFits(title, label(MsgId::MonBusiest) + L" " + hot, width);
  }
  if ((bars || !state.frozen) && !live.cpuTempsC.empty())
    appendIfFits(title, L"CPU " + wideText(temperatureText(*std::max_element(live.cpuTempsC.begin(),
                  live.cpuTempsC.end()), cfg)), width);
  drawText(out, 0, 0, clipToWidth(title, width), Style::Header);
}

void drawRuler(Frame& out, const Window& window, bool paused, const DevicePage& page) {
  const int left = page.chartX;
  const int width = out.width - left - page.scaleWidth;
  if (page.scaleWidth) {
    const auto scale = label(MsgId::MonScale);
    drawText(out, out.width - static_cast<int>(textWidth(scale)), 1, scale, Style::Muted);
  }
  drawText(out, left, 1, std::wstring(width, L'─'), Style::Muted);
  const int intervals = width >= 58 ? 4 : width >= 26 ? 2 : 1;
  for (int i = 0; i <= intervals; ++i) {
    std::wstring tick;
    if (page.bars) tick = std::to_wstring(i * 100 / intervals) + L"%";
    else if (i == intervals) tick = paused ? L"0s" : L"Now";
    else tick = L"-" + wideText(secondsText(window.seconds * (intervals - i) / intervals));
    const int pos = (width - 1) * i / intervals;
    const int len = static_cast<int>(tick.size());
    drawText(out, left + std::max(0, std::min(pos - len / 2, width - len)), 1, tick, Style::Section);
  }
  if (paused && !window.polls.empty()) {
    auto& tick = out.at(left + window.polls[window.cursor].last, 1);
    if (tick.ch == L'─') tick.ch = L'▼';
    tick.style = static_cast<std::uint16_t>(Style::FooterActive);
  }
}

std::string formatValue(const Panel& panel, double value) {
  if (panel.metric == ViewMetric::GpuThrottled) return value > 0 ? "Yes" : "No";
  if (panel.unit.empty()) return fmt0(value);
  return fmt1(value) + " " + panel.unit;
}

// Chart ranges are expressed in the source units (including Celsius). For
// rates and readings above the reference, grow in steps and keep the range
// when the peak scrolls off screen or the user zooms in.
double chartMaximum(const Panel& panel) {
  if (panel.unit == "%") return 100;
  double reference = 0;
  switch (panel.metric) {
    case ViewMetric::GpuThrottled: return 1;
    case ViewMetric::GpuTemperature: reference = 100; break;
    case ViewMetric::GpuHotspot: reference = 125; break;
    case ViewMetric::GpuClock: reference = 3000; break;
    case ViewMetric::GpuMemoryClock: reference = 14000; break;
    case ViewMetric::GpuPower: reference = panel.powerLimitWatts > 0 ? panel.powerLimitWatts : 300; break;
    default: break;
  }
  const double peak = std::max({panel.value.value_or(0), panel.series ? panel.series->maximumSeen : 0.0,
                                panel.pairedPeak});
  if (panel.device.id == kIoDevice && peak > 0 && peak < 1)
    return std::min(1.0, dashboardRateScale(peak * 1024) / 1024);
  if (reference > 0 && peak <= reference) return reference;
  return dashboardRateScale(peak);
}

struct ChartStats {
  double sum = 0;
  int count = 0;
  double peak = std::numeric_limits<double>::quiet_NaN();
  std::optional<double> atCursor;
  std::optional<double> overlayValue;
  bool overlayEstimated = false;

  std::string overlayText(bool detailed = false) const {
    if (!overlayValue) return "N/A";
    auto text = detailed ? fmt1(*overlayValue) + " %" : reading(overlayValue, "%");
    if (*overlayValue > 0 && text == "0%") text = "<1%";
    if (*overlayValue > 0 && text == "0.0 %") text = "<0.1 %";
    return overlayEstimated ? "~" + text : text;
  }
};

struct HistoryColumn {
  double value = std::numeric_limits<double>::quiet_NaN();
  int count = 0;
};

// A poll can cover several columns, but contributes to the aggregate only
// at its endpoint. Both series use exactly the same interval.
void projectPoll(std::vector<HistoryColumn>& columns, const Window::Poll& poll,
                 double value, bool hasPrevious, TimelineAgg agg) {
  if (hasPrevious)
    for (int x = poll.first; x < poll.last; ++x) columns[x].value = value;
  auto& dest = columns[poll.last];
  if (dest.count++ == 0) dest.value = value;
  else if (agg == TimelineAgg::Max) dest.value = std::max(dest.value, value);
  else dest.value += (value - dest.value) / dest.count;
}

// Project the raw polls directly onto the final plot width. Resizing a
// pre-rendered graph would change the width of a bar as it scrolls.
ChartStats drawHistory(Frame& out, int top, int height, const Timeline& series, double maximum,
                       const Window& window, const Config& cfg, TimelineGraphStyle style,
                       Style accent, bool paused = false, int left = 0, const Panel* panel = nullptr) {
  const auto* overlay = panel ? panel->overlay : nullptr;
  const int width = window.columns;
  const auto values = series.values();
  const auto overlayValues = overlay ? overlay->values() : std::vector<double>{};
  const double gap = std::numeric_limits<double>::quiet_NaN();
  ChartStats stats;
  std::vector<HistoryColumn> columns(width);
  std::vector<HistoryColumn> upper(overlay ? width : 0);
  const auto samples = std::min(window.polls.size(), values.size());
  for (std::size_t i = 0; i < samples; ++i) {
    const auto& poll = window.polls[i];
    const double value = values[values.size() - i - 1];
    if (!std::isfinite(value)) continue;
    if (poll.age <= window.peakSeconds && (!std::isfinite(stats.peak) || stats.peak < value))
      stats.peak = value;
    if (poll.last < 0) continue;
    // Numeric statistics keep their exact durations at every plot width.
    if (poll.age <= window.seconds) {
      stats.sum += value;
      ++stats.count;
    }
    projectPoll(columns, poll, value, i + 1 < values.size(), cfg.timelineAgg);
    if (i < overlayValues.size()) {
      const auto tip = overlayValues[overlayValues.size() - i - 1];
      if (std::isfinite(tip))
        projectPoll(upper, poll, tip, i + 1 < overlayValues.size(), cfg.timelineAgg);
    }
  }

  // A column may summarize many polls. At the cursor show the exact poll
  // (including gaps) so peaks from different instants never look simultaneous.
  if (paused && !window.polls.empty()) {
    const auto selected = [&](const std::vector<double>& samples) -> std::optional<double> {
      if (window.cursor >= samples.size()) return std::nullopt;
      const auto value = samples[samples.size() - window.cursor - 1];
      if (!std::isfinite(value)) return std::nullopt;
      return value;
    };
    const int x = window.polls[window.cursor].last;
    stats.atCursor = selected(values);
    columns[x].value = stats.atCursor.value_or(gap);
    if (overlay) {
      stats.overlayValue = selected(overlayValues);
      if (panel->overlayEstimates)
        stats.overlayEstimated = selected(panel->overlayEstimates->values()).value_or(0) > 0;
      upper[x].value = stats.overlayValue.value_or(gap);
    }
  } else if (overlay) {
    stats.overlayValue = panel->overlayValue;
    stats.overlayEstimated = panel->overlayEstimated;
  }
  // Draw each column once, up to the higher absolute reading. A gap in
  // overall usage leaves the whole column blank. A missing overlay leaves the base.
  Timeline graph(width);
  for (int x = 0; x < width; ++x) {
    const double base = columns[x].value;
    // Avoid turning background traffic on an idle GPU into a minimum-height
    // red bar when it rounds to zero even at Braille resolution.
    if (overlay && panel->metric == ViewMetric::GpuUsage && upper[x].value * height * 4 < maximum / 2)
      upper[x].value = 0;
    graph.push(overlay && upper[x].value > base ? upper[x].value : base);
  }
  // A single row still has eight distinguishable levels of I/O activity.
  if (height == 1 && panel && panel->device.id == kIoDevice)
    drawText(out, left, top, sparkline(graph, width, maximum), accent);
  else
    drawHistoryBars(out, top, left, height, graph, maximum, style, accent);
  if (overlay && height > 0) {
    // A terminal glyph has one foreground color. Keep sub-cell precision
    // at the tip and change color at the nearest cell boundary.
    for (int x = 0; x < width; ++x) {
      const double base = columns[x].value;
      if (!(upper[x].value > base)) continue;
      const int split = std::clamp(static_cast<int>(std::round(base / maximum * height)),
                                   base > 0 ? 1 : 0, height);
      for (int y = top + height - split - 1; y >= top; --y) {
        auto& cell = out.at(left + x, y);
        if (cell.ch == L' ') break;
        cell.style = static_cast<std::uint16_t>(Style::Warning);
      }
    }
  }
  if (paused && !window.polls.empty()) {
    const int cursor = left + window.polls[window.cursor].last;
    for (int r = 0; r < height; ++r) {
      auto& cell = out.at(cursor, top + r);
      if (overlay && cell.ch != L' ') continue;
      if (cell.ch == L' ') cell.ch = L'│';
      cell.style = static_cast<std::uint16_t>(Style::FooterActive);
    }
  }
  return stats;
}

// Join each plotted reading to its chart, leaving auxiliary readings unmarked.
void chartMarker(Frame& out, int left, int row, Style style) {
  if (left >= 8) drawText(out, left - 2, row, L"├╴", style);
}

void drawLiveBar(Frame& out, const DevicePage& page, int y, std::optional<double> value,
                 double maximum, Style style) {
  if (!value || !std::isfinite(*value) || maximum <= 0) return;
  const int width = out.width - page.chartX - page.scaleWidth;
  const auto length = std::clamp(*value / maximum, 0.0, 1.0) * width;
  const int filled = static_cast<int>(std::round(length));
  // Partial-height blocks leave a visible gap between consecutive meters.
  drawText(out, page.chartX, y, std::wstring(filled, L'▆'), style);
  drawText(out, page.chartX + filled, y, std::wstring(width - filled, L'·'), Style::Muted);
  if (filled == 0 && length > 0 && width > 0) drawText(out, page.chartX, y, L"▏", style);
}

void drawChart(Frame& out, const DevicePage& page, int y, int height, const Panel& panel,
               const Window& window, const Config& cfg, bool paused, const std::string& cpuRam = {}) {
  const int left = page.chartX;
  const double maximum = chartMaximum(panel);
  const bool ioRate = panel.device.id == kIoDevice;
  auto ink = accent(cfg, panel.metric);
  if (ioRate && !page.bars && cfg.colorTheme == ColorTheme::Classic &&
      (panel.metric == ViewMetric::DiskWrite || panel.metric == ViewMetric::NetworkTx))
    ink = Style::Section;
  ChartStats stats;
  if (!page.bars && panel.series) {
    const auto color = panel.overlay || ioRate ? ink : metricAccent(cfg, panel.metric);
    stats = drawHistory(out, y, height, *panel.series, maximum, window, cfg,
                        cfg.timelineGraphStyle, color, paused, left, &panel);
  }
  const auto convert = [&](double value) {
    return panel.unit == "F" ? displayTemperature(value, cfg) : value;
  };
  auto current = panel.value;
  if (paused && !window.polls.empty() && (panel.series || window.cursor > 0))
    current = stats.atCursor;

  const bool pcie = panel.metric == ViewMetric::GpuUsage;
  const auto overlayColor = stats.overlayValue ? Style::Warning : Style::Muted;
  const int room = std::max(0, left - 5);
  const auto drawRam = [&](int row) {
    drawText(out, 2, row, L"RAM", metricNameStyle(cfg));
    drawText(out, 2 + room - static_cast<int>(cpuRam.size()), row, wideText(cpuRam), accent(cfg, ViewMetric::RamUsage));
  };
  if (panel.overlay && (height == 1 || (height == 2 && !cpuRam.empty())) && room >= 13) {
    // Keep both percentages together when there is only one line for usage.
    const auto usage = wideText(reading(current, "%"));
    const auto overlay = (pcie ? L"PCIe " : L"Hot ") + wideText(stats.overlayText());
    const auto color = accent(cfg, panel.metric);
    const int space = room - static_cast<int>(textWidth(overlay));
    const bool fits = space >= 7 + static_cast<int>(textWidth(usage));
    drawText(out, 2, y, fits ? L"Usage " + usage : usage, current ? color : Style::Muted);
    if (space > static_cast<int>(textWidth(usage))) drawText(out, 2 + space, y, overlay, overlayColor);
    chartMarker(out, left, y, color);
    if (height == 2) drawRam(y + 1);
    return;
  }
  auto value = wideText(current ? formatValue(panel, convert(*current)) : panel.missing);
  if (page.bars && room < 18 && current && panel.unit == "%")
    value = wideText(reading(current, "%"));
  if (panel.ram && current) {
    const auto amount = ramAmount(panel.ram->usedGiB, panel.ram->totalGiB, room - 4, current);
    if (!amount.empty()) value = wideText(amount);
  }
  if (ioRate && current) {
    const bool kb = maximum < 1 || (*current > 0 && *current < 1);
    const auto rate = kb ? *current * 1024 : *current;
    if (room < 18) {
      value = wideText((rate > 0 && rate < 1 ? "<1" : fmt0(rate)) + (kb ? "K/s" : "M/s"));
    } else if (kb) {
      value = wideText(rate > 0 && rate < 0.1 ? "<0.1 KiB/s" : fmt1(rate) + " KiB/s");
    }
  }
  auto name = wideText(panel.title);
  if (textWidth(name) + textWidth(value) + 1 > static_cast<std::size_t>(room)) {
    if (panel.metric == ViewMetric::LlmGeneration) name = L"Gen";
    if (panel.metric == ViewMetric::GpuMemoryClock) name = L"Mem clk";
    if (panel.metric == ViewMetric::CpuHottestCore) name = room < 14 ? L"Hot" : L"Hot core";
    if (ioRate && panel.metric == ViewMetric::DiskRead) name = L"Read";
    if (ioRate && panel.metric == ViewMetric::DiskWrite) name = L"Write";
    if (ioRate && panel.metric == ViewMetric::NetworkRx) name = L"RX";
    if (ioRate && panel.metric == ViewMetric::NetworkTx) name = L"TX";
  }
  value = clipToWidth(value, std::max(0, room - 4));
  const int valueWidth = static_cast<int>(textWidth(value));
  const int line = y + std::max(0, (height - 3) / 2);
  if (panel.series && height && (!page.bars || current)) chartMarker(out, left, line, ink);
  drawText(out, 2, line, clipToWidth(name, std::max(0, room - valueWidth - 1)), metricNameStyle(cfg));
  drawText(out, 2 + room - valueWidth, line, value, current ? ink : Style::Muted);

  if (page.bars || ioRate) {
    if (page.bars && current && panel.series)
      drawLiveBar(out, page, line, current, maximum, ink);
    auto detail = wideText(panel.note.empty() ? panel.context : panel.note);
    if (current && panel.series && panel.unit != "%" && panel.metric != ViewMetric::GpuThrottled) {
      auto scale = ioRate && maximum < 1 ? wideText(fmt0(maximum * 1024) + " KiB/s")
                                          : wideText(fmt0(convert(maximum)) + (panel.unit.empty() ? "" : " " + panel.unit));
      if (page.scaleWidth) {
        scale = clipToWidth(scale, page.scaleWidth - 1);
        drawText(out, out.width - static_cast<int>(textWidth(scale)), line, scale, Style::Muted);
      } else {
        detail = label(MsgId::MonScale) + L" " + scale;
      }
    }
    // Each I/O pair shares a scale. Print it once beside the first history.
    if (!page.bars && panel.metric == ViewMetric::DiskWrite) return;
    if (height >= 2 && !detail.empty()) {
      if (textWidth(detail) > static_cast<std::size_t>(room)) {
        const auto split = detail.rfind(L"  ", room);
        if (split != detail.npos) detail.resize(split);
      }
      drawText(out, 2, line + 1, clipToWidth(detail, room), Style::Muted);
    }
    return;
  }

  int row = line + 1;
  if (panel.overlay && row < y + height) {
    const auto name = pcie ? L"PCIe" : room >= 20 ? L"Hottest Core" : room >= 14 ? L"Hot core" : L"Hot";
    const auto text = wideText(stats.overlayText(room >= 20));
    const int width = static_cast<int>(textWidth(text));
    drawText(out, 2, row, clipToWidth(name, std::max(0, room - width - 1)), overlayColor);
    if (width <= room) drawText(out, 2 + room - width, row, text, overlayColor);
    ++row;
  }
  if (!cpuRam.empty() && row < y + height) drawRam(row++);
  std::wstring details;
  if (stats.count && panel.metric != ViewMetric::GpuThrottled)
    appendIfFits(details, L"Avg " + wideText(fmt1(convert(stats.sum / stats.count))), room);
  if (cfg.showPeakValues && std::isfinite(stats.peak)) {
    const auto peak = panel.metric == ViewMetric::GpuThrottled ? formatValue(panel, stats.peak)
                                                              : fmt1(convert(stats.peak));
    auto peakText = L"Peak " + std::to_wstring(cfg.peakWindowSec) + L"s " + wideText(peak);
    const auto space = room - static_cast<int>(textWidth(details));
    if (static_cast<int>(textWidth(peakText)) + 2 > space) peakText = L"Peak " + wideText(peak);
    const int padding = space - static_cast<int>(textWidth(peakText));
    if (details.empty()) appendIfFits(details, peakText, room);
    else if (padding >= 2) details += std::wstring(padding, L' ') + peakText;
  }
  std::wstring extra;
  if (stats.count && panel.unit != "%" && panel.metric != ViewMetric::GpuThrottled) {
    auto range = fmt0(convert(0)) + "–" + fmt0(convert(maximum));
    if (!panel.unit.empty()) range += " " + panel.unit;
    appendIfFits(extra, label(MsgId::MonScale) + L" " + wideText(range), room);
  }
  if (!panel.note.empty()) details = clipToWidth(wideText(panel.note), room);
  if (row < y + height) drawText(out, 2, row++, details, Style::Muted);
  if (row < y + height && !extra.empty()) drawText(out, 2, row++, extra, Style::Muted);
  if (paused || row >= y + height || panel.context.empty()) return;
  // Keep each server label and its value together as the device box narrows.
  auto context = wideText(panel.context);
  while (!context.empty() && row < y + height) {
    auto end = context.size();
    while (textWidth(context.substr(0, end)) > static_cast<std::size_t>(room)) {
      if (end == 0) return;
      end = context.rfind(L"  ", end - 1);
      if (end == std::wstring::npos) return;
    }
    drawText(out, 2, row++, context.substr(0, end), Style::Muted);
    context.erase(0, end + 2);
  }
}

// In a dense view use the baseline itself for the rule. A separate
// divider row would cut into the two rows reserved for each percentage.
void historyDivider(Frame& out, int left, int y, bool separateRow) {
  if (separateRow) {
    drawText(out, left, y, std::wstring(out.width - left, L'┄'), Style::Muted);
    return;
  }
  for (int x = left; x < out.width; ++x) {
    auto& cell = out.at(x, y - 1);
    cell.underline = true;
    if (cell.ch == L' ') cell.style = static_cast<std::uint16_t>(Style::Muted);
  }
}

// Give disk reads and writes equal plot heights, using an extra row as a divider.
void drawIoHistory(Frame& out, const DevicePage& page, const TimelineDevice& device,
                   int first, int top, int bottom, const Window& window, const Config& cfg, bool paused) {
  const int count = std::min(device.count() - first, page.chartCapacity(device));
  const int available = bottom + 1 - top;
  const int height = available / count;
  const bool gap = available % count != 0;
  int y = top;
  for (int i = 0; i < count; ++i) {
    const auto& panel = *device.metrics[first + i];
    if (i > 0) {
      historyDivider(out, page.chartX, y, gap);
      if (gap) ++y;
    }
    // In very short terminals the last rate uses the bottom line of the box.
    const bool footer = y == bottom && device.rows > 2;
    if (footer && page.chartX >= 4)
      drawText(out, 1, y, std::wstring(page.chartX - 3, L' '), Style::Muted);
    drawChart(out, page, y, height, panel, window, cfg, paused);
    if (footer && page.chartX >= 8) out.at(page.chartX - 2, y).ch = L'┴';
    y += height;
  }
}

std::optional<double> atCursor(const DashboardSeries& series, const Window& window) {
  const auto values = series.values();
  if (window.cursor >= values.size()) return std::nullopt;
  const auto value = values[values.size() - 1 - window.cursor];
  return std::isfinite(value) ? std::optional{value} : std::nullopt;
}

// When paused, link speed and traffic must come from the same poll as usage.
struct GpuReadings {
  const GpuTelemetrySnapshot& live;
  const CustomGpuHistory* history;
  const Window& window;
  bool paused;

  std::optional<double> sensor(std::optional<double> current, const DashboardSeries CustomGpuHistory::*member) const {
    if (!paused || window.polls.empty()) return current;
    if (!history) return std::nullopt;
    return atCursor(history->*member, window);
  }

  std::string linkText(int width) const {
    GpuTelemetrySnapshot link;
    link.pcieLinkGen = sensor(live.pcieLinkGen, &CustomGpuHistory::pcieGen);
    link.pcieLinkWidth = sensor(live.pcieLinkWidth, &CustomGpuHistory::pcieWidth);
    if (!link.pcieLinkGen && !link.pcieLinkWidth) return {};
    if (!link.pcieLinkGen) return "x" + std::to_string(*link.pcieLinkWidth);
    if (!link.pcieLinkWidth) return "Gen" + std::to_string(*link.pcieLinkGen);
    const auto summary = pcieLinkSummary(link);
    return static_cast<int>(summary.size()) <= width ? summary : pcieLinkText(link);
  }
};

// Keep the chart's label next to its plot and the other sensors on the left.
void drawGpuActivity(Frame& out, const DevicePage& page, const TimelineDevice& d, int first,
                     int top, int bottom, const GpuReadings& gpu, const Config& cfg) {
  const auto& live = gpu.live;
  const auto& window = gpu.window;
  const bool paused = gpu.paused;
  const int room = std::max(0, page.chartX - 5);
  const int sensors = room >= 25 ? 13 : room >= 20 ? 11 : 0;
  const int primary = sensors ? room - sensors - (room >= 25 ? 2 : 1) : room;
  const int end = d.rows > 2 ? bottom : bottom + 1;
  const auto field = [&](int row, bool chart, std::wstring name, const std::string& text, Style style) {
    const int width = chart ? primary : sensors;
    if (row >= end || width <= 0) return;
    const auto value = wideText(text);
    const int length = static_cast<int>(textWidth(value));
    if (length > width) return;
    const int x = chart ? 2 + room - width : 2;
    const auto labelStyle = style == Style::Warning ? style : chart ? metricNameStyle(cfg) : Style::Muted;
    drawText(out, x, row, clipToWidth(name, std::max(0, width - length - 1)), labelStyle);
    drawText(out, x + width - length, row, value, text == "N/A" ? Style::Muted : style);
  };
  const int count = std::min(d.count() - first, page.capacity);
  std::string gpuFooter;
  if (page.bars) {
    const int lines = end - top;
    const bool missingSm = cfg.showGpuBars && d.count() == 1 + int(cfg.showVramBars) && lines > count;
    int row = top;
    const auto bar = [&](std::wstring name, std::optional<double> value, Style color) {
      if (row >= end) return;
      field(row, true, name, reading(value, "%"), color);
      if (value) {
        chartMarker(out, page.chartX, row, color);
        drawLiveBar(out, page, row, value, 100, color);
      }
      ++row;
    };
    for (int j = 0; j < count; ++j) {
      const auto& panel = *d.metrics[first + j];
      auto name = wideText(panel.title);
      if (primary < 10 && name == L"Usage") name = L"GPU";
      if (primary < 9 && name == L"VRAM") name = L"Mem";
      bar(name, panel.value, panel.title == "SM" ? Style::Section : accent(cfg, panel.metric));
    }
    // Use spare rows for counters the adapter actually reports. Keep a
    // compact card's three primary labels in the same positions as Timelines.
    if (missingSm && lines < 5) field(row++, true, L"SM", "N/A", Style::Muted);
    const auto available = [&](std::optional<double> value, const DashboardSeries CustomGpuHistory::*member) {
      if (value || !gpu.history) return value.has_value();
      const auto& series = gpu.history->*member;
      return series.size() && std::isfinite(series.max());
    };
    if (cfg.showGpuMemBars && available(live.memActivityPct, &CustomGpuHistory::memoryActivity))
      bar(primary >= 12 ? L"MemCtrl" : primary >= 10 ? L"MCtrl" : L"MC",
          live.memActivityPct, accent(cfg, ViewMetric::GpuMemoryActivity));
    if (!live.encoderUtilPct && !live.decoderUtilPct &&
        available(live.videoActivityPct, &CustomGpuHistory::videoActivityPct)) {
      if (cfg.showGpuEncBars || cfg.showGpuDecBars)
        bar(primary >= 10 ? L"Video" : L"Vid", live.videoActivityPct, accent(cfg, ViewMetric::GpuVideo));
    } else {
      if (cfg.showGpuEncBars && available(live.encoderUtilPct, &CustomGpuHistory::encoderUsage))
        bar(L"Enc", live.encoderUtilPct, accent(cfg, ViewMetric::GpuEncoderUsage));
      if (cfg.showGpuDecBars && available(live.decoderUtilPct, &CustomGpuHistory::decoderUsage))
        bar(L"Dec", live.decoderUtilPct, accent(cfg, ViewMetric::GpuDecoderUsage));
    }
    if (missingSm && lines >= 5) {
      if (row < end) field(row++, true, L"SM", "N/A", Style::Muted);
      else gpuFooter = "SM N/A";
    }
    if (const auto free = live.vramFreeGiB(); cfg.showVramBars && free && lines >= 5) {
      const auto capacity = fmt1(*free) + " GiB free";
      if (gpuFooter.empty()) gpuFooter = capacity;
      else if (gpuFooter.size() + 3 + capacity.size() <= static_cast<std::size_t>(room))
        gpuFooter += "   " + capacity;
    }
  } else {
    // Equal plot heights keep the two percentages visually comparable.
    const int available = bottom + 1 - top;
    const bool gap = count > 1 && available >= 5;
    const int height = (available - gap) / count;
    for (int i = first; i < first + count; ++i) {
      const auto& panel = *d.metrics[i];
      const int row = i == first ? top : top + height + gap;
      if (i != first) historyDivider(out, page.chartX, top + height, gap);
      const auto plotStyle = i == 0 ? metricAccent(cfg, ViewMetric::GpuUsage) : Style::Section;
      ChartStats stats;
      if (panel.series)
        stats = drawHistory(out, row, height, *panel.series, 100, window, cfg, cfg.timelineGraphStyle,
                            plotStyle, paused, page.chartX, &panel);
      const auto current = paused && !window.polls.empty() ? stats.atCursor : panel.value;
      const auto usage = panel.metric == ViewMetric::GpuClientBusy ? L"Clients" : primary >= 10 ? L"Usage" : L"GPU";
      const auto color = plotStyle == Style::Default ? Style::Value : plotStyle;
      field(row, true, i == 0 ? usage : L"SM", reading(current, "%"), color);
      chartMarker(out, page.chartX, row, color);
      // Reserve a line below the usage statistics for an unavailable SM
      // reading. Never spend plot space on an unsupported counter.
      const int stop = std::min(row + height, end) - (d.count() == 1);
      int detail = row + 1;
      if (panel.overlay) {
        const auto text = stats.overlayText();
        const auto style = stats.overlayValue ? Style::Warning : Style::Muted;
        // Four compact GPU cards at 80x24 use the second row for VRAM.
        // Keep it and the SM plot intact by using the chart header instead.
        const bool vramRow = sensors && end - top == 3 && count == 2;
        if (detail < stop && !vramRow && primary >= 5 + static_cast<int>(text.size()))
          field(detail++, true, L"PCIe", text, style);
        else if (out.width - page.chartX >= 7 + static_cast<int>(text.size()))
          drawText(out, page.chartX, row - 1, L" PCIe " + wideText(text) + L" ", style);
      }
      if (height >= 3 && detail < stop && stats.count)
        field(detail++, true, L"Avg", fmt0(stats.sum / stats.count) + "%", Style::Muted);
      if (height >= 4 && detail < stop && cfg.showPeakValues && std::isfinite(stats.peak))
        field(detail++, true, L"Peak", fmt0(stats.peak) + "%", Style::Muted);
      if (d.count() == 1) field(detail, true, L"SM", "N/A", Style::Muted);
    }
  }

  if (!sensors) return;
  const int lines = end - top;
  auto link = gpu.linkText(sensors);
  if (link.empty()) link = "N/A";
  const auto rx = gpu.sensor(live.pcieRxMBps, &CustomGpuHistory::pcieRx);
  const auto tx = gpu.sensor(live.pcieTxMBps, &CustomGpuHistory::pcieTx);
  const auto total = gpu.sensor(live.pcieTotalGBps(), &CustomGpuHistory::pcieTotal);
  const bool estimated = gpu.sensor(live.pcieEstimated, &CustomGpuHistory::pcieEstimated).value_or(0) > 0;
  const auto rate = [&](std::optional<double> mbps) -> std::string {
    if (!mbps) return "N/A";
    const bool gb = *mbps >= 1000;
    const double value = gb ? units::toGigabytesPerSecond(*mbps) : *mbps;
    auto text = value > 0 && value < 0.1 ? "<0.1" : value < 100 ? fmt1(value) : fmt0(value);
    if (estimated && sensors < 13 && text.size() > 3)
      text = value < 0.1 ? "<.1" : fmt0(value);
    if (estimated) text = "~" + text;
    if (text.size() + 8 <= static_cast<std::size_t>(sensors)) text += " ";
    return text + (gb ? "GB/s" : units::mebibytesPerSecond);
  };
  // In the shortest boxes the link uses the bottom border so both
  // directions still have a line of their own.
  const auto footer = [&](const std::string& text) {
    if (d.rows > 2 && static_cast<int>(text.size()) <= room)
      drawText(out, 1, bottom, L" " + wideText(text) + L" ", Style::Muted);
  };
  int row = top;
  if (lines >= 3) {
    field(row++, false, sensors >= 13 || link == "N/A" ? L"PCIe" : L"", link, Style::Value);
  } else {
    footer("PCIe " + link);
  }
  if (!rx && !tx && total) {
    const auto value = fmt1(*total) + " GB/s";
    if (static_cast<int>(value.size()) + 6 > sensors && row + 1 < end) {
      drawText(out, 2, row++, L"RX+TX", Style::Muted);
      field(row++, false, L"", value, Style::Value);
    } else {
      field(row++, false, L"RX+TX", value, Style::Value);
    }
  } else {
    field(row++, false, L"RX", rate(rx), accent(cfg, ViewMetric::GpuPcieRx));
    field(row++, false, L"TX", rate(tx), accent(cfg, ViewMetric::GpuPcieTx));
  }

  if (!page.bars) {
    const auto vram = reading(gpu.sensor(live.vramPercent(), &CustomGpuHistory::vram), "%");
    if (row < end) field(row++, false, L"VRAM", vram, Style::Value);
    else if (lines == 3 && count == 2)
      field(top + 1, true, primary >= 9 ? L"VRAM" : L"Mem", vram, Style::Value);
  }
  const auto temp = gpu.sensor(live.tempC, &CustomGpuHistory::temperature);
  const auto degrees = temp ? temperatureText(*temp, cfg) : "N/A";
  const auto watts = reading(gpu.sensor(live.watts, &CustomGpuHistory::power), "W");
  if (row + 1 < end) {
    field(row++, false, L"Temp", degrees, Style::Value);
    field(row++, false, L"Power", watts, Style::Value);
    if (!gpuFooter.empty()) footer(gpuFooter);
  } else if (lines >= 3) {
    footer(room >= 21 ? "Temp " + degrees + "   Power " + watts : degrees + "   " + watts);
  }
  if (row < end)
    field(row++, false, sensors >= 13 ? L"Core" : L"Clk", reading(gpu.sensor(live.gpuClockMHz, &CustomGpuHistory::clock), "MHz"), Style::Value);
  if (row < end)
    field(row, false, L"Mem", reading(gpu.sensor(live.memClockMHz, &CustomGpuHistory::memoryClock), "MHz"), Style::Value);
}

void drawDevices(Frame& out, int top, const DevicePage& page, const Window& window,
                 const TuiState& state, const Config& cfg, bool paused) {
  const int box = page.chartX - 1;
  int y = top;
  for (int i = page.first; i < page.end; ++i) {
    const auto& d = page.devices[i];
    const bool selected = i == page.selected;
    const auto border = selected ? Style::Section : Style::Muted;
    const int inside = std::max(0, box - 2);
    const std::wstring rule(inside, L'─');
    auto title = wideText(d.label.id);
    auto name = wideText(d.label.title);
    if (d.label.id.starts_with("llm:")) {
      title = name;
      if (textWidth(name) + 5 <= static_cast<std::size_t>(std::max(0, box - 5))) title = L"LLM  " + name;
    } else if (!name.empty() && name != title) {
      if (name.starts_with(L"NVIDIA GeForce ")) name.erase(0, std::wstring_view(L"NVIDIA GeForce ").size());
      if (name.starts_with(L"AMD Radeon ")) name.erase(0, 4);
      if (name.ends_with(L" Processor")) name.resize(name.size() - 10);
      title += L"  " + name;
    }
    const int limit = std::max(0, box - 4);
    if (textWidth(title) > static_cast<std::size_t>(limit))
      title = clipToWidth(title, std::max(0, limit - 1)) + L"…";
    if (box >= 2) {
      drawText(out, 0, y, d.folded ? L"─" + rule + L"─" : L"╭" + rule + L"╮", border);
      drawText(out, 1, y, d.folded ? L"▸" : L"▾", selected ? Style::FooterActive : Style::Value);
      if (limit > 0) {
        const auto padding = textWidth(title) < static_cast<std::size_t>(limit) ? L" " : L"";
        drawText(out, 2, y, L" " + title + padding, selected ? Style::Section : Style::Value);
      }
    }
    ++y;
    if (d.folded || d.rows <= 1) continue;
    if (i > page.first)
      drawText(out, page.chartX, y - 1, std::wstring(out.width - page.chartX, L'─'), Style::Muted);
    const int bottom = y + d.rows - 2;
    const bool close = d.rows > 2;
    const int end = bottom + !close;
    if (box >= 2) {
      for (int row = y; row < end; ++row) {
        drawText(out, 0, row, L"│", border);
        drawText(out, box - 1, row, L"│", border);
      }
      if (close) drawText(out, 0, bottom, L"╰" + rule + L"╯", border);
    }
    const int first = selected ? page.offset : 0;
    if (d.label.gpu) {
      const auto& sample = sampleFor(state);
      const auto index = *d.label.gpu;
      const auto& histories = sample.customHistory.gpus;
      const GpuReadings gpu{sample.latest.gpus[index], index < histories.size() ? &histories[index] : nullptr,
                            window, paused};
      if (page.activity && (!page.bars || out.width >= 42)) {
        drawGpuActivity(out, page, d, first, y, bottom, gpu, cfg);
        y = bottom + 1;
        continue;
      }
      // One link summary for the whole card, independent of which metrics fit.
      if (close && box >= 16) {
        auto link = gpu.linkText(box - 4);
        if (!link.empty()) {
          if (static_cast<int>(link.size()) + 5 <= box - 4) link = "PCIe " + link;
          drawText(out, 1, bottom, L" " + wideText(link) + L" ", Style::Muted);
        }
      }
    }
    std::string cpuRam;
    if (!page.bars && d.label.id == "CPU" && close) {
      const auto& sample = sampleFor(state);
      const int width = page.chartX - 9;  // Leave the label and box edges clear.
      if (paused && !window.polls.empty()) {
        const auto used = atCursor(sample.customHistory.ramUsedGiB, window);
        const auto total = atCursor(sample.customHistory.ramTotalGiB, window);
        if (used && total) cpuRam = ramAmount(*used, *total, width);
      } else if (const auto& ram = sample.latest.ram) {
        cpuRam = ramAmount(ram->usedGiB, ram->totalGiB, width);
      }
    }
    if (!page.bars && d.label.id == kIoDevice) {
      drawIoHistory(out, page, d, first, y, bottom, window, cfg, paused);
      y = bottom + 1;
      continue;
    }
    const int last = std::min(d.count(), first + page.capacity);
    const int gridRows = i == page.cpuIndex ? page.cpu.rows : 0;
    const int chartEnd = end - gridRows;
    const bool gap = !page.bars && chartEnd - y >= 3 * (last - first) - 1;
    for (int j = first; j < last; ++j) {
      if (!page.bars && j > first) {
        historyDivider(out, page.chartX, y, gap);
        if (gap) ++y;
      }
      const int rows = (chartEnd - y - (gap ? last - j - 1 : 0)) / (last - j);
      drawChart(out, page, y, rows, *d.metrics[j], window, cfg, paused, cpuRam);
      y += rows;
    }
    if (gridRows) {
      const auto mode = page.cpu.busiest ? MsgId::MonBusiest : MsgId::MonAllCpus;
      auto caption = label(mode);
      if (page.cpu.pageCount > 1) {
        const auto number = std::to_wstring(page.cpu.page + 1) + L"/" + std::to_wstring(page.cpu.pageCount);
        if (gridRows > 1) {
          caption += L" (" + std::to_wstring(state.latest.cpuCores.size()) + L")";
          drawText(out, 2, y + 1, clipToWidth(L"PgUp/PgDn   " + number, page.chartX - 5), Style::Muted);
        } else if (!appendIfFits(caption, number, page.chartX - 5)) {
          caption = number;
        }
      }
      drawText(out, 2, y, clipToWidth(caption, std::max(0, page.chartX - 5)), Style::Muted);
      drawCpuMeters(out, y, state, cfg, page.cpu, page.chartX);
    }
    y = bottom + 1;
  }
}

}  // namespace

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

double dashboardRateScale(double peak) {
  const auto target = std::max(1.0, peak * 1.2);
  const auto magnitude = std::pow(10.0, std::floor(std::log10(target)));
  if (target <= magnitude) return magnitude;
  if (target <= 2 * magnitude) return 2 * magnitude;
  if (target <= 5 * magnitude) return 5 * magnitude;
  return 10 * magnitude;
}

std::optional<double> drawDashboardHistory(HistoryPlot plot, const CustomViewHistory& history, const Config& cfg,
                                           const Timeline& series, double maximum, TimelineGraphStyle style,
                                           Style accent, std::optional<ViewMetric> overviewMetric, std::size_t gpu) {
  if (plot.width <= 0 || plot.height <= 0 || !series.size()) return {};
  Window window(history, cfg, plot.width);
  // Detached series without poll timestamps can still be displayed one
  // sample per cell. Never regroup them relative to a moving window edge.
  if (history.times.empty()) {
    const auto count = std::min<std::size_t>({series.size(), cfg.timelineSamples, static_cast<std::size_t>(plot.width)});
    for (int i = 0; i < static_cast<int>(count); ++i) {
      const int x = plot.width - i - 1;
      window.polls.push_back({i * cfg.refreshMs / 1000.0, x, x});
    }
  }
  Panel panel{};
  if (overviewMetric) {
    panel.metric = *overviewMetric;
    if (*overviewMetric == ViewMetric::GpuUsage && cfg.showPcieOverlay && gpu < history.gpus.size())
      panel.overlay = &history.gpus[gpu].pcieLoad;
    if (*overviewMetric == ViewMetric::CpuUsage && cfg.showCpuHot) panel.overlay = &history.hottestCore;
    if (*overviewMetric == ViewMetric::DiskRead || *overviewMetric == ViewMetric::DiskWrite) panel.device.id = kIoDevice;
  }
  const auto stats = drawHistory(plot.frame, plot.y, plot.height, series, maximum, window, cfg, style, accent,
                                 false, plot.x, overviewMetric ? &panel : nullptr);
  if (!std::isfinite(stats.peak)) return {};
  return stats.peak;
}

void handleMonitoringCommand(TuiState& state, const Config& cfg, Command cmd, const Viewport& vp) {
  const bool bars = isBarsView(state, cfg);
  if (cmd == Command::CycleGpu) {
    const auto gpu = state.selectedGpu();
    state.timelineDevice = gpu ? "GPU " + std::to_string(*gpu) : "";
    state.metricOffset = 0;
    return;
  }
  const bool pageUp = cmd == Command::CpuBarsPageUp;
  const bool pageDown = cmd == Command::CpuBarsPageDown;
  if (cmd == Command::Activate || cmd == Command::Up || cmd == Command::Down ||
      pageUp || pageDown || ((bars || !state.frozen) && (cmd == Command::Left || cmd == Command::Right))) {
    const auto panels = panelsFor(state, cfg);
    const DevicePage page(panels, state, cfg, vp);
    if (bars && (pageUp || pageDown) && page.cpu.pageCount > 1) {
      const auto& cpu = page.cpu;
      if (pageUp && cpu.page > 0) {
        state.cpuBarsPage = cpu.page - 1;
        return;
      }
      if (pageDown && cpu.page + 1 < cpu.pageCount) {
        state.cpuBarsPage = cpu.page + 1;
        return;
      }
      if (page.cpuIndex < 0) return;
    }
    page.navigate(state, cmd);
    return;
  }
  if (bars && cmd == Command::CycleCpuMeters) {
    state.cpuMeters = state.cpuMeters == CpuMeters::All ? CpuMeters::Busiest :
                      state.cpuMeters == CpuMeters::Busiest ? CpuMeters::Compact : CpuMeters::All;
    state.cpuBarsPage = 0;
    state.metricOffset = 0;
    if (cfg.showCpuBars) {
      state.timelineDevice = "CPU";
      state.foldedTimelines.erase("CPU");
    }
    return;
  }
  if (bars && cmd != Command::CyclePreset) return;
  if (cmd == Command::Toggle) {
    if (state.frozen) state.frozen.reset();
    else state.frozen.emplace(static_cast<const DashboardSample&>(state));
    state.cursorAgo = 0;
  } else if (cmd == Command::CyclePreset) {
    switch (state.preset) {
      case TimelinePreset::Activity: state.preset = TimelinePreset::Saved; break;
      case TimelinePreset::Saved: state.preset = TimelinePreset::Inference; break;
      case TimelinePreset::Inference: state.preset = TimelinePreset::Training; break;
      case TimelinePreset::Training: state.preset = TimelinePreset::Thermal; break;
      case TimelinePreset::Thermal: state.preset = TimelinePreset::Activity; break;
    }
    state.metricOffset = 0;
    state.timelineDevice.clear();
  } else if (cmd == Command::ZoomIn || cmd == Command::ZoomOut || cmd == Command::ResetZoom) {
    const auto current = windowSeconds(cfg, state.zoomSeconds);
    if (cmd == Command::ResetZoom) state.zoomSeconds = 0;
    else if (cmd == Command::ZoomIn && current > 30)
      state.zoomSeconds = current > 300 ? 300 : current > 60 ? 60 : 30;
    else if (cmd == Command::ZoomOut && current < 300)
      state.zoomSeconds = current < 30 ? 30 : current < 60 ? 60 : 300;
    state.cursorAgo = Window(state, cfg, vp.width).cursor;
  } else if (state.frozen && (cmd == Command::Left || cmd == Command::Right)) {
    if (cmd == Command::Left) ++state.cursorAgo;
    else if (state.cursorAgo) --state.cursorAgo;
    state.cursorAgo = Window(state, cfg, vp.width).cursor;
  }
}

void renderMonitoring(Frame& out, int headerWidth, const TuiState& state, const Config& cfg) {
  const bool bars = isBarsView(state, cfg);
  const bool paused = !bars && state.frozen.has_value();
  const auto panels = panelsFor(state, cfg);
  const DevicePage page(panels, state, cfg, {out.width, out.height});
  const int left = page.chartX;
  const Window window(state, cfg, out.width - left);
  header(out, headerWidth, state, cfg, window);
  if (page.ruler) {
    drawRuler(out, window, paused, page);
    if (page.count()) {
      std::wstring text = label(MsgId::MonDevices);
      if (page.limit) {
        text = label(MsgId::MonScroll) + L" " + std::to_wstring(page.offset + 1) + L"–" +
               std::to_wstring(page.offset + page.chartCapacity(page.devices[page.selected])) + L"/" +
               std::to_wstring(page.devices[page.selected].count());
      } else if (page.count() > 1) {
        text += L" " + std::to_wstring(page.selected + 1) + L"/" + std::to_wstring(page.count());
        if (!bars && page.activity && (page.first || page.end < page.count())) {
          const auto paging = page.first ? (page.end < page.count() ? L"PgUp/PgDn" : L"PgUp") : L"PgDn";
          appendIfFits(text, paging, left - 2);
        }
      }
      drawText(out, 1, 1, clipToWidth(text, std::max(0, left - 2)), Style::Muted);
    }
  }
  if (page.cpuIndex < 0 && page.cpu.rows) drawCpuMeters(out, 1, state, cfg, page.cpu);
  if (page.room && panels.empty()) {
    auto message = MsgId::TimelinesNoneEnabled;
    if (!state.editingSettings()) {
      if (state.preset == TimelinePreset::Thermal) message = MsgId::CustomNoGpus;
      if (state.preset == TimelinePreset::Inference) message = MsgId::MonNoServer;
    }
    drawText(out, 0, page.top, label(message), Style::Value);
  } else if (page.room) {
    drawDevices(out, page.top, page, window, state, cfg, paused);
  }
  if (page.hints) {
    if (state.dashboard() == Screen::CustomPreview) {
      drawText(out, 0, out.height - 2, label(MsgId::CustomPreviewHint), Style::Section);
      return;
    }
    std::wstring hint;
    if (page.count()) {
      const bool folded = page.devices[page.selected].folded;
      appendIfFits(hint, L"Enter " + label(folded ? MsgId::BenchExpand : MsgId::BenchFold), out.width);
    }
    if (bars) {
      const auto mode = state.cpuMeters == CpuMeters::All ? MsgId::MonAllCpus :
                        state.cpuMeters == CpuMeters::Compact ? MsgId::MonCompact : MsgId::MonBusiest;
      if (page.cpu.pageCount > 1 && out.width < 42) hint = label(MsgId::MonCpus);
      if (cfg.showCpuBars) appendIfFits(hint, L"M " + label(mode), out.width);
      appendIfFits(hint, label(MsgId::MonPreset), out.width);
      if (page.cpu.pageCount > 1 && out.width >= 42) appendIfFits(hint, label(MsgId::MonCpus), out.width);
      else if (page.first > 0 || page.end < page.count()) appendIfFits(hint, L"PgUp/PgDn", out.width);
      appendIfFits(hint, label(MsgId::CustomConfigHint), out.width);
    } else {
      if (!appendIfFits(hint, label(paused ? MsgId::MonFrozenKeys : MsgId::MonKeys), out.width))
        appendIfFits(hint, paused ? L"Space ←→" : L"Space [ ]", out.width);
      appendIfFits(hint, paused ? L"T " + presetName(state.preset) : label(MsgId::MonPreset), out.width);
      if (window.seconds * 1000 > static_cast<double>(out.width - left) * cfg.refreshMs)
        appendIfFits(hint, label(cfg.timelineAgg == TimelineAgg::Max ? MsgId::MonMaxColumn : MsgId::MonAvgColumn),
                     out.width);
      if (!panels.empty() && state.preset == TimelinePreset::Inference && sampleFor(state).latest.inference.empty())
        appendIfFits(hint, label(MsgId::MonNoServer), out.width);
      if (!paused) appendIfFits(hint, std::to_wstring(cfg.refreshMs) + L" ms", out.width);
    }
    drawText(out, 0, out.height - 2, hint, Style::Section);
  }
}

}  // namespace aiz
