// SPDX-License-Identifier: MIT
#include "dashboard_workers.h"
#include "demo_sampler.h"
#include "tui_widgets.h"
#include "../hw/cpu_identity.h"
#include "../metrics/inference.h"
#include "../metrics/polling.h"

namespace aiz {

DashboardWorkers::DashboardWorkers(TuiState& state, Config& cfg, bool debugMode, std::function<void()> redraw)
    : inventory(debugMode ? GpuInventory{0, {}} : detectGpus()), state(state), cfg(cfg),
      debugMode(debugMode), redraw(std::move(redraw)), gpuSampler(inventory.size(), inventory) {
  const unsigned gpuCount = debugMode ? DemoSampler::gpuCount : inventory.size();
  state.cpuDevice = debugMode ? "Demo CPU" : hw::cpuIdentity().name;
  state.customGpuCount = gpuCount;
  for (unsigned i = 0; i < gpuCount; ++i) {
    state.gpuDeviceNames.push_back(debugMode ? "Demo GPU " + std::to_string(i) : gpuMetadata(inventory, i).name);
  }
}

DashboardWorkers::~DashboardWorkers() {
  updateThread.request_stop();
  inferenceWorker.request_stop();
  gpuSampler.stop();
}

void DashboardWorkers::start(bool enableGpu) {
  if (inventory.size() && enableGpu) {
    gpuSampler.start([this](ncurses::GpuPoll poll) {
      std::lock_guard lock(mutex);
      publishGpu(state, cfg, std::move(poll));
    });
  }

  // HTTP and journal I/O must not delay the GPU sampler or hold the UI lock.
  if (!debugMode) {
    inferenceWorker = std::jthread([this](std::stop_token stop) {
      std::optional<inference::Monitor> monitor;
      while (!stop.stop_requested()) {
        const auto next = SampleClock::now() + std::chrono::seconds(1);
        try {
          InferenceConfig settings;
          {
            std::lock_guard lock(mutex);
            settings = cfg.inference;
          }
          if (!monitor) monitor.emplace();
          auto rows = monitor->sample(settings, stop);
          std::lock_guard lock(mutex);
          if (settings == cfg.inference) state.latest.inference = std::move(rows);
        } catch (...) {
          monitor.reset();
          std::lock_guard lock(mutex);
          state.latest.inference.clear();
        }
        std::unique_lock lock(mutex);
        wake.wait_until(lock, stop, next, [] { return false; });
      }
    });
  }

  updateThread = std::jthread([this](std::stop_token stop) {
    std::optional<DemoSampler> demo;
    if (debugMode) demo.emplace();
    HostSampler host(inventory);
    while (!stop.stop_requested()) {
      const auto start = SampleClock::now();
      ProcessRequest request;
      std::uint32_t refresh;
      {
        std::lock_guard lock(mutex);
        refresh = cfg.refreshMs;
        request.showProcesses = state.screen == Screen::Processes && !state.processes.paused;
        if (state.screen == Screen::MemoryMap && !state.llmFrozen) {
          for (const auto& server : state.latest.inference)
            if (server.pid > 0) request.memoryServers.emplace(server.pid, server.startTicks);
        }
        if (isCustomDashboard(state.dashboard())) {
          if (const auto view = activeCustomView(state, state.editingSettings() ? state.draft : cfg)) {
            request.cpuRows = view->cpuProcessRows;
            request.ramRows = view->ramProcessRows;
            request.gpuTable = view->gpuProcesses && state.customGpuCount > 0;
          }
        }
      }

      const auto interval = std::chrono::milliseconds(refresh);
      try {
        if (demo) {
          auto poll = demo->sample(request);
          std::lock_guard lock(mutex);
          publishGpu(state, cfg, std::move(poll.gpu), interval);
          state.latest.inference = {std::move(poll.server)};
          publishHost(state, cfg, request, std::move(poll.host));
        } else {
          auto poll = host.sample(request);
          std::lock_guard lock(mutex);
          publishHost(state, cfg, request, std::move(poll));
        }
      } catch (...) {
        // A transient read failure produces a gap instead of a stale value.
        std::lock_guard lock(mutex);
        publishHost(state, cfg, request, {});
      }

      redraw();
      const auto next = metrics::nextPoll(start, interval);
      std::unique_lock lock(mutex);
      wake.wait_until(lock, stop, next, [&] { return cfg.refreshMs != refresh; });
    }
  });
}

}  // namespace aiz
