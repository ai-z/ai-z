#pragma once

#include <aiz/tui/tui_core.h>

#include <functional>
#include <thread>

namespace aiz::ncurses {

// The UI thread owns the worker. A running driver call finishes before stopping.
void benchRun(std::jthread& worker, BenchmarkView& view, bool all, std::function<void()> refresh = {});
std::optional<std::string> benchGenerateHtmlReport(TuiState& state);

}  // namespace aiz::ncurses
