#include "dashboard_sampling.h"
#include "tui_history.h"
#include "tui_widgets.h"
#include "../dmon_columns.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace aiz {

void HostPoll::selectProcesses(std::vector<metrics::UserProcess> processes, const ProcessRequest& request) {
  for (const auto& process : processes) {
    const auto& p = process.cpu;
    if (cpuProcesses.size() < static_cast<std::size_t>(request.cpuRows)) cpuProcesses.push_back(p);
    const ProcessLifetime key{p.pid, p.startTicks};
    if (request.memoryServers.contains(key)) {
      auto& usage = serverMemory[key];
      usage.ramGiB = static_cast<double>(p.ramBytes) / (1ull << 30);
      for (const auto& gpu : process.gpus)
        if (gpu.vramUsedGiB) usage.vramGiB[gpu.index] = *gpu.vramUsedGiB;
    }
    if (!request.showProcesses && !request.gpuTable) continue;
    if (process.gpus.empty() && !request.gpuTable)
      processRows.push_back({p.pid, p.name, p.cmdline, p.cpuPct, p.ramBytes, {}, {}, {}, {}, p.startTicks});
    for (const auto& gpu : process.gpus) {
      processRows.push_back({p.pid, p.name, p.cmdline, p.cpuPct, p.ramBytes, gpu.utilPct,
                             gpu.vramUsedGiB, gpu.gttUsedGiB, static_cast<int>(gpu.index), p.startTicks});
    }
  }
  if (request.ramRows) {
    const auto count = std::min(processes.size(), static_cast<std::size_t>(request.ramRows));
    std::partial_sort(processes.begin(), processes.begin() + count, processes.end(), [](const auto& a, const auto& b) {
      return a.cpu.ramBytes == b.cpu.ramBytes ? a.cpu.pid < b.cpu.pid : a.cpu.ramBytes > b.cpu.ramBytes;
    });
    for (std::size_t i = 0; i < count; ++i) ramProcesses.push_back(std::move(processes[i].cpu));
  }
}

HostPoll HostSampler::sample(const ProcessRequest& request) {
  HostPoll poll;
  auto& latest = poll.latest;
  latest.cpu = cpu_.sample();
  latest.cpuCores = cores_.sample();
  auto io = disk_.sampleBoth();
  latest.diskRead = std::move(io.input);
  latest.diskWrite = std::move(io.output);
  auto net = net_.sampleBoth();
  latest.netRx = std::move(net.input);
  latest.netTx = std::move(net.output);
  latest.ram = readRamUsage();
  latest.cpuTempsC = metrics::readCpuTemperatures();
  if (request.any()) poll.selectProcesses(processes_.sample(request.gpu()), request);
  else processes_.resetGpu();
  return poll;
}

void publishHost(TuiState& state, const Config& cfg, const ProcessRequest& request, HostPoll poll) {
  auto& latest = poll.latest;
  if (latest.cpuCores.empty()) {
    latest.cpuCores = std::move(state.latest.cpuCores);
    for (auto& core : latest.cpuCores) core.busyPct.reset();
  }
  latest.cpuMax = maxCpuCoreUsage(latest.cpuCores);
  if (latest.ram) {
    latest.ramPct = Sample{latest.ram->usedPct, "%", "os"};
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << latest.ram->usedGiB << "/" << latest.ram->totalGiB
        << "G(" << std::setprecision(0) << latest.ram->usedPct << "%)";
    latest.ramText = out.str();
  } else latest.ramText = "--";
  // GPU and inference workers publish on their own schedules.
  latest.gpus = std::move(state.latest.gpus);
  latest.pcieRx = std::move(state.latest.pcieRx);
  latest.pcieTx = std::move(state.latest.pcieTx);
  if (cfg.inference.enabled) latest.inference = std::move(state.latest.inference);
  state.latest = std::move(latest);
  state.serverMemory = std::move(poll.serverMemory);
  ++state.tick;
  updateHostHistory(state, cfg, SampleClock::now());
  state.customCpuProcesses = std::move(poll.cpuProcesses);
  state.customRamProcesses = std::move(poll.ramProcesses);
  if (request.gpuTable) state.customGpuProcesses = std::move(poll.processRows);
  if (request.showProcesses && state.screen == Screen::Processes && !state.processes.paused)
    updateProcesses(state, std::move(poll.processRows));
}

void publishGpu(TuiState& state, const Config& cfg, ncurses::GpuPoll poll, std::chrono::milliseconds interval) {
  if (poll.sequence <= state.gpuSequence) return;
  state.gpuSequence = poll.sequence;
  auto& latest = state.latest;
  latest.gpus.assign(poll.devices.size(), {});
  latest.pcieRx.reset();
  latest.pcieTx.reset();
  for (std::size_t i = 0; i < poll.devices.size(); ++i) {
    auto& gpu = poll.devices[i];
    if (!gpu) continue;
    state.customGpuCount = poll.devices.size();
    if (!gpu->name.empty()) {
      if (state.gpuDeviceNames.size() <= i) state.gpuDeviceNames.resize(i + 1);
      state.gpuDeviceNames[i] = std::move(gpu->name);
    }
    const auto addTraffic = [&](std::optional<Sample>& total, std::optional<double> rate) {
      if (!rate) return;
      const auto source = gpu->source == "nvml" ? "nvml" : gpu->pcieEstimated ? "pcie_bw" : "level-zero";
      if (!total) total = Sample{0, units::mebibytesPerSecond, source};
      else if (total->label != source) total->label = "mixed";
      total->value += *rate;
    };
    addTraffic(latest.pcieRx, gpu->pcieRxMBps);
    addTraffic(latest.pcieTx, gpu->pcieTxMBps);
    latest.gpus[i] = std::move(*gpu);
  }
  if (!state.customGpuCount) latest.gpus.clear();
  updateGpuHistory(state, cfg, {poll.acquired, interval}, dmon::sampleTime(poll.wallTime));
}

void expireGpu(TuiState& state, SampleClock::time_point now) {
  const auto& times = state.customHistory.gpuTimes;
  if (times.empty() || now - times.back().time < times.back().interval * 2) return;
  state.latest.gpus.assign(state.latest.gpus.size(), {});
  state.latest.pcieRx.reset();
  state.latest.pcieTx.reset();
}

}  // namespace aiz
