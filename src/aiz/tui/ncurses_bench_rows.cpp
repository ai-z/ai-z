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
