// SPDX-License-Identifier: MIT
#pragma once

#include "dashboard_sampling.h"

#include <condition_variable>

namespace aiz {

// The owner holds mutex while inspecting or changing state and cfg. A redraw
// callback only signals the presentation thread and must not take this lock.
class DashboardWorkers {
public:
  DashboardWorkers(TuiState& state, Config& cfg, bool debug, std::function<void()> redraw);
  ~DashboardWorkers();
  void start(bool enableGpu = true);
  void refreshChanged() { wake.notify_all(); }

  std::mutex mutex;
  const GpuInventory inventory;

private:
  TuiState& state;
  Config& cfg;
  bool debugMode;
  std::function<void()> redraw;
  std::condition_variable_any wake;
  ncurses::GpuTelemetrySampler gpuSampler;
  std::jthread inferenceWorker, updateThread;
};

}  // namespace aiz
