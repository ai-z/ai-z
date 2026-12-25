#include "ncurses_bench_rows.h"

#include <aiz/bench/factory.h>
#include <aiz/i18n.h>
#include <ftxui/screen/string.hpp>
#include <ftxui/screen/terminal.hpp>
#include "../bench/gpu_benchmarks.h"
#include "ncurses_bench.h"
#include "ncurses_probe.h"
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

static void buildBenchRows(BenchmarkView& view, const HardwareInfo& hw, unsigned int gpuCount,
                           const GpuInventory& inventory, const std::vector<std::string>& fallbackNames) {
  const auto names = parseGpuNames(hw, gpuCount);
  for (unsigned int i = 0; i < gpuCount; ++i) {
    const auto* device = inventory.device(i);
    std::string name = device && !device->name.empty() ? device->name : names[i];
    if (name == "GPU" + std::to_string(i)) {
      name = i < fallbackNames.size() ? fallbackNames[i] : "";
    }
    BenchDevice gpu{"GPU " + std::to_string(i), name, {}};
    for (auto& spec : makeGpuBenchmarks(i, inventory, gpuCount)) gpu.tests.emplace_back(std::move(spec));
    // Preserve the factory's backend order within each measurement.
    std::stable_sort(gpu.tests.begin(), gpu.tests.end(), [](const auto& a, const auto& b) {
      return a.spec.metric < b.spec.metric;
    });
    view.devices.push_back(std::move(gpu));
  }

  BenchDevice cpu{"CPU", hw.cpuName, {}};
  cpu.tests.emplace_back(BenchSpec{BenchMetric::MatMul, "CPU", makeOrtCpuMatMulBenchmark()});
  cpu.tests.emplace_back(BenchSpec{BenchMetric::Memory, "CPU", makeOrtCpuMemoryBandwidthBenchmark()});
  view.devices.push_back(std::move(cpu));
  for (int d = 0; d < static_cast<int>(view.devices.size()); ++d) {
    const auto& tests = view.devices[d].tests;
    for (int i = 0; i < static_cast<int>(tests.size()); ++i) {
      if (tests[i].available) {
        view.selected = {d, i};
        return;
      }
    }
  }
}

void buildBenchRows(TuiState& state, const HardwareInfo& hw, unsigned int gpuCount, const GpuInventory& inventory) {
  buildBenchRows(state.benchmarks, hw, gpuCount, inventory, state.gpuDeviceNames);
}

std::string runBenchmarkTable() {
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
  buildBenchRows(view, HardwareInfo::probe(), inventory.size(), inventory, {});
  std::jthread worker;
  benchRun(worker, view, true, [&] { showProgress(benchmarkProgressText(view)); });
  if (worker.joinable()) worker.join();
  if (terminal) std::cerr << '\r' << std::string(previousWidth, ' ') << '\r' << std::flush;
  return ftxui::to_string(benchmarkResultsText(view, ftxui::Terminal::Size().dimx));
}

}  // namespace aiz::ncurses
