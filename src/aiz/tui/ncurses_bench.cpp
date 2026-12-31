#include "ncurses_bench.h"
#include "ncurses_bench_rows.h"
#include "tui_widgets.h"
#include "../bench/benchmark_runner.h"
#include "../bench/gpu_benchmarks.h"

#include <aiz/bench/report.h>
#include <aiz/i18n.h>

#include <algorithm>
#include <utility>

namespace aiz {

BenchEntry::BenchEntry(BenchSpec test) : spec(std::move(test)), title(spec.title()) {
  auto status = bench::availability(spec);
  available = status.ok;
  unavailableReason = std::move(status.summary);
}

bool BenchmarkView::canExport() const {
  if (active) return false;
  for (const auto& device : devices) {
    if (device.category != category) continue;
    for (const auto& test : device.tests) {
      if (test.result) return true;
    }
  }
  return false;
}

namespace ncurses {
using i18n::MsgId;

void buildBenchRows(BenchmarkView& view, const GpuInventory& inventory, const std::string& cpuName, BenchCategory category) {
  for (auto& device : bench::catalog(inventory, cpuName, category)) {
    auto label = device.kind == bench::DevicePlan::Kind::Gpu ? "GPU " + std::to_string(device.index) : "CPU";
    BenchDevice row{std::move(label), std::move(device.name), {}};
    row.category = category;
    // Preserve the factory's backend order within each measurement.
    std::stable_sort(device.tests.begin(), device.tests.end(), [](const auto& a, const auto& b) {
      return a.metric < b.metric;
    });
    for (auto& spec : device.tests) row.tests.emplace_back(std::move(spec));
    view.devices.push_back(std::move(row));
  }
}

void benchRun(std::jthread& worker, BenchmarkView& view, bool all, std::function<void()> refresh) {
  std::lock_guard lock(view.mutex);
  if (view.active) return;
  view.notice.clear();
  if (!all && view.selected.device >= 0 && view.selected.test < 0) {
    auto& device = view.devices[view.selected.device];
    device.collapsed = !device.collapsed;
    return;
  }

  // Count actual calls, including folded devices. PCIe RX/TX share one call.
  std::vector<BenchCursor> queue;
  for (int d = 0; d < static_cast<int>(view.devices.size()); ++d) {
    if (view.devices[d].category != view.category) continue;
    auto& tests = view.devices[d].tests;
    for (int i = 0; i < static_cast<int>(tests.size()); ++i) {
      const BenchCursor cursor{d, i};
      if (!tests[i].available || (!all && cursor != view.selected)) continue;
      tests[i].result.reset();
      queue.push_back(cursor);
    }
  }
  if (queue.empty()) {
    view.notice = i18n::tr(MsgId::BenchUnavailable);
    return;
  }

  view.completed = 0;
  view.total = static_cast<int>(queue.size());
  view.stopping = false;
  view.active = queue.front();
  worker = std::jthread([&view, queue = std::move(queue), refresh = std::move(refresh)](std::stop_token stop) {
    // Announce the first test before entering a potentially long driver call.
    if (refresh) refresh();
    int failed = 0;
    for (const auto cursor : queue) {
      auto& test = view.devices[cursor.device].tests[cursor.test];
      auto result = bench::run(*test.spec.benchmark);
      if (!result.ok) ++failed;
      bool done;
      {
        std::lock_guard guard(view.mutex);
        test.result = std::move(result);
        ++view.completed;
        done = view.completed == view.total || view.stopping || stop.stop_requested();
        if (done) {
          view.active.reset();
          view.stopping = false;
          view.notice = i18n::tr(view.completed == view.total ? MsgId::BenchComplete : MsgId::BenchStopped);
          view.notice += L"  " + std::to_wstring(view.completed) + L"/" + std::to_wstring(view.total);
          if (failed) {
            view.notice += L"   ";
            view.notice += i18n::tr(MsgId::BenchFailed);
            view.notice += L" " + std::to_wstring(failed);
          }
        } else {
          view.active = queue[view.completed];
        }
      }
      if (refresh) refresh();
      if (done) return;
    }
  });
}

std::optional<std::string> benchGenerateHtmlReport(TuiState& state) {
  auto& view = state.benchmarks;
  std::vector<BenchReportRow> rows;
  {
    std::lock_guard lock(view.mutex);
    if (view.active) return std::nullopt;
    if (!view.canExport()) {
      view.notice = i18n::tr(MsgId::BenchNoResults);
      return std::nullopt;
    }
    for (const auto& device : view.devices) {
      if (device.category != view.category) continue;
      bool header = false;
      for (const auto& test : device.tests) {
        if (!test.result) continue;
        if (!header) {
          rows.push_back({device.label + " - " + device.name, true, {}});
          header = true;
        }
        BenchMeasurement m{test.spec.metric, test.spec.backend, test.spec.version, test.available, *test.result};
        rows.push_back({test.title, false, m.displayText(), std::move(m)});
      }
    }
  }
  const auto path = writeBenchmarkReport(rows, state.hardwareLines);
  view.notice = i18n::tr(path ? MsgId::BenchSaved : MsgId::BenchExportError);
  if (path) view.notice += L"  " + wideText(*path);
  return path;
}

}  // namespace ncurses
}  // namespace aiz
