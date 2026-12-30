#include "ncurses_bench_rows.h"

#include "../hw/cpu_identity.h"
#include <aiz/i18n.h>
#include <ftxui/screen/string.hpp>
#include <ftxui/screen/terminal.hpp>
#include "../bench/gpu_benchmarks.h"
#include "ncurses_bench.h"
#include "tui_widgets.h"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <utility>

#if defined(AI_Z_PLATFORM_WINDOWS)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace aiz::ncurses {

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
  if (category != view.category) return;
  for (int d = 0; d < static_cast<int>(view.devices.size()); ++d) {
    if (view.devices[d].category != category) continue;
    const auto& tests = view.devices[d].tests;
    for (int i = 0; i < static_cast<int>(tests.size()); ++i) {
      if (tests[i].available) {
        view.selected = {d, i};
        return;
      }
    }
  }
}

int printBenchmarkTable(BenchCategory category) {
#if defined(AI_Z_PLATFORM_WINDOWS)
  const bool terminal = _isatty(_fileno(stderr)) != 0;
#else
  const bool terminal = ::isatty(STDERR_FILENO);
#endif
  // Keep stdout ready for the results table, even when it goes to a file.
  std::size_t previousWidth = 0;
  auto showProgress = [&](const std::wstring& message) {
    if (message.empty()) return;
    if (!terminal) {
      std::cerr << ftxui::to_string(message) << '\n' << std::flush;
      return;
    }
    const auto line = clipToWidth(message, std::max(1, ftxui::Terminal::Size().dimx - 1));
    const auto width = textWidth(line);
    std::cerr << '\r' << ftxui::to_string(line);
    if (width < previousWidth) std::cerr << std::string(previousWidth - width, ' ');
    std::cerr.flush();
    previousWidth = width;
  };

  showProgress(std::wstring(i18n::tr(i18n::MsgId::BenchDetecting)));
  const auto inventory = detectBenchmarkGpus();
  BenchmarkView view;
  view.category = category;
  buildBenchRows(view, inventory, hw::cpuIdentity().name, category);
  std::jthread worker;
  benchRun(worker, view, true, [&] { showProgress(benchmarkProgressText(view)); });
  if (worker.joinable()) worker.join();
  if (terminal) std::cerr << '\r' << std::string(previousWidth, ' ') << '\r' << std::flush;
  bool failed = false;
  for (const auto& device : view.devices) {
    for (const auto& test : device.tests) {
      if (test.result && !test.result->ok) {
        std::cerr << device.label << " " << test.title << ": " << test.result->summary << '\n';
        failed = true;
      }
    }
  }
  std::cout << ftxui::to_string(benchmarkResultsText(view, ftxui::Terminal::Size().dimx));
  return std::cout.flush() && !failed ? 0 : 1;
}

}  // namespace aiz::ncurses
