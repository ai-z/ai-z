#include "tui_history.h"
#include "tui_widgets.h"
#include "../dmon_columns.h"

#include <algorithm>
#include <cmath>
#include <iterator>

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

namespace {

class RecordPoll {
public:
  RecordPoll(std::deque<PollTime>& times, std::size_t previousCapacity,
             const Config& cfg, PollTime poll, bool gpu)
      : gpu_(gpu) {
    // Keep the leftmost column and the preceding interval across resizes.
    const auto samples = 1000ull * std::max(300u, cfg.peakWindowSec) / std::max<std::int64_t>(1, poll.interval.count());
    const auto requested = 2 * std::max<std::uint64_t>(cfg.timelineSamples, samples) + 2;
    capacity_ = std::max<std::size_t>(previousCapacity, std::min<std::uint64_t>(Config::maxTimelineSamples, requested));
    times.push_back(poll);
    while (times.size() > capacity_) times.pop_front();
  }

  void operator()(DashboardSeries& series, std::optional<double> value) const {
    ensureTimelineCapacity(series, capacity_);
    series.gpuClock = gpu_;
    if (value && std::isfinite(*value)) series.maximumSeen = std::max(series.maximumSeen, *value);
    series.push(value.value_or(std::numeric_limits<double>::quiet_NaN()));
  }

  void sample(DashboardSeries& series, const std::optional<Sample>& value) const {
    (*this)(series, value ? std::optional{value->value} : std::nullopt);
  }

private:
  std::size_t capacity_;
  bool gpu_;
};

}  // namespace

void updateHostHistory(TuiState& state, const Config& cfg, SampleClock::time_point now) {
  auto& history = state.customHistory;
  const auto& latest = state.latest;
  const RecordPoll push(history.times, history.cpu.capacity(), cfg,
                        {now, std::chrono::milliseconds(std::max(1u, cfg.refreshMs))}, false);
  push.sample(history.cpu, latest.cpu);
  push.sample(history.hottestCore, latest.cpuMax);
  push.sample(history.ram, latest.ramPct);
  push(history.ramUsedGiB, latest.ram ? std::optional{latest.ram->usedGiB} : std::nullopt);
  push(history.ramTotalGiB, latest.ram ? std::optional{latest.ram->totalGiB} : std::nullopt);
  push.sample(history.diskRead, latest.diskRead);
  push.sample(history.diskWrite, latest.diskWrite);
  push.sample(history.networkRx, latest.netRx);
  push.sample(history.networkTx, latest.netTx);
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
}

void updateGpuHistory(TuiState& state, const Config& cfg, PollTime poll, std::string stamp) {
  auto& history = state.customHistory;
  const auto& latest = state.latest;
  const RecordPoll push(history.gpuTimes, history.pcieRx.capacity(), cfg, poll, true);
  push.sample(history.pcieRx, latest.pcieRx);
  push.sample(history.pcieTx, latest.pcieTx);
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
    table.samples.push_back({std::move(stamp), latest.gpus});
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

void updateDashboardHistory(TuiState& state, const Config& cfg, SampleClock::time_point now) {
  updateHostHistory(state, cfg, now);
  updateGpuHistory(state, cfg, state.customHistory.times.back(), dmon::sampleTime());
}

namespace history {

double windowSeconds(const Config& cfg, unsigned zoomSeconds) {
  if (zoomSeconds) return zoomSeconds;
  return std::clamp(cfg.timelineSamples, 1u, Config::maxTimelineSamples) * static_cast<double>(std::max(1u, cfg.refreshMs)) / 1000;
}

Window::Window(const TuiState& state, const Config& cfg, int width)
    : seconds(windowSeconds(cfg, state.zoomSeconds)), peakSeconds(cfg.peakWindowSec), columns(width) {
  if (state.dashboard() != Screen::Timelines) return;
  layout(sampleFor(state).customHistory);
  // A paused cursor can visit every acquisition, including a short GPU
  // spike between two host polls. Synchronous polls share one cursor stop.
  if (!state.frozen) return;
  std::set_union(host.begin(), host.end(), gpu.begin(), gpu.end(), std::back_inserter(ticks),
                 [](const auto& a, const auto& b) { return a.age < b.age; });
  std::erase_if(ticks, [&](const auto& poll) { return poll.last < 0 || poll.age > seconds; });
  if (!ticks.empty()) cursor = std::min(state.cursorAgo, ticks.size() - 1);
}

Window::Window(const CustomViewHistory& history, const Config& cfg, int width)
    : seconds(windowSeconds(cfg)), peakSeconds(seconds), columns(width) {
  layout(history);
}

void Window::layout(const CustomViewHistory& history) {
  if (history.times.empty() && history.gpuTimes.empty()) return;
  const auto end = history.times.empty() ? history.gpuTimes.back().time
      : history.gpuTimes.empty() ? history.times.back().time
      : std::max(history.times.back().time, history.gpuTimes.back().time);

  // Anchor column boundaries to the clock. Scrolling translates completed
  // columns by whole cells, keeping the same samples together at any zoom.
  const int right = std::max(0, columns - 1);
  const auto windowMs = std::llround(seconds * 1000);
  const auto tick = [&](SampleClock::time_point time) {
    const auto ms = std::chrono::duration<long double, std::milli>(time.time_since_epoch()).count();
    return static_cast<std::int64_t>(std::floor(ms * right / windowMs));
  };
  const auto edge = tick(end);
  const auto column = [&](SampleClock::time_point time) {
    return static_cast<int>(std::clamp<std::int64_t>(right - (edge - tick(time)), -1, right));
  };

  const auto bins = [&](const std::deque<PollTime>& times, std::vector<Poll>& polls) {
    polls.reserve(times.size());
    for (std::size_t n = times.size(); n > 0; --n) {
      const auto& poll = times[n - 1];
      const auto age = std::chrono::duration<double>(end - poll.time).count();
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
      polls.push_back({age, first, last, std::chrono::duration<double>(poll.interval * 2).count()});
    }
  };
  bins(history.times, host);
  bins(history.gpuTimes, gpu);
}

std::optional<double> Window::selected(const DashboardSeries& series) const {
  if (ticks.empty()) return {};
  const auto age = ticks[cursor].age;
  const auto& times = polls(series);
  const auto it = std::lower_bound(times.begin(), times.end(), age,
                                   [](const Poll& p, double target) { return p.age < target; });
  if (it == times.end() || it->age - age >= it->validity) return {};
  const auto offset = static_cast<std::size_t>(it - times.begin());
  const auto values = series.values();
  if (offset >= values.size()) return {};
  const auto value = values[values.size() - offset - 1];
  return std::isfinite(value) ? std::optional{value} : std::nullopt;
}

// A poll can cover several columns, but contributes to the aggregate only
// at its endpoint. Both series use exactly the same interval.
static void projectPoll(std::vector<Column>& columns, const Window::Poll& poll,
                        double value, bool hasPrevious, TimelineAgg agg) {
  if (hasPrevious)
    for (int x = poll.first; x < poll.last; ++x) columns[x].value = value;
  auto& dest = columns[poll.last];
  if (dest.count++ == 0) dest.value = value;
  else if (agg == TimelineAgg::Max) dest.value = std::max(dest.value, value);
  else dest.value += (value - dest.value) / dest.count;
}

Projection project(const Window& window, const DashboardSeries& series, TimelineAgg aggregation,
                   const DashboardSeries* overlay) {
  if (window.columns <= 0) return {};
  const auto& polls = window.polls(series);
  const auto values = series.values();
  const auto overlayValues = overlay ? overlay->values() : std::vector<double>{};
  Projection stats;
  stats.columns.resize(window.columns);
  if (overlay) stats.upper.resize(window.columns);
  const auto samples = std::min(polls.size(), values.size());
  for (std::size_t i = 0; i < samples; ++i) {
    const auto& poll = polls[i];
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
    projectPoll(stats.columns, poll, value, i + 1 < values.size(), aggregation);
    if (i < overlayValues.size()) {
      const auto tip = overlayValues[overlayValues.size() - i - 1];
      if (std::isfinite(tip))
        projectPoll(stats.upper, poll, tip, i + 1 < overlayValues.size(), aggregation);
    }
  }

  return stats;
}

}  // namespace history
}  // namespace aiz
