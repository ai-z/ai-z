// SPDX-License-Identifier: MIT
#include "dashboard.h"
#include "hw/cpu_identity.h"

#include <algorithm>
#include <charconv>

namespace aiz::desktop {
using namespace std::chrono_literals;

WindowsDashboard::WindowsDashboard() {
  state.cpuDevice = hw::cpuIdentity().name;
  state.customViews = loadCustomViews(directory);
}

WindowsDashboard::~WindowsDashboard() {
  cancel = true;
  stop.request_stop();
}

void WindowsDashboard::publish(TelemetrySnapshot sample, std::vector<std::string> ids,
                               std::vector<std::string> names, unsigned interval) {
  std::lock_guard lock(mutex);
  if (adapters != ids) {
    // DXGI can replace or reorder adapters without changing their count.
    state.dmon = {};
    state.customHistory.gpus.clear();
    state.processes.device.reset();
    state.llmFrozen.reset();
    state.customGpuProcesses.clear();
    adapters = std::move(ids);
  }
  state.gpuDeviceNames = std::move(names);
  state.customGpuCount = sample.gpus.size();
  sample.inference = std::move(state.latest.inference);
  sample.cpuMax = maxCpuCoreUsage(sample.cpuCores);
  if (sample.ram) {
    sample.ramPct = Sample{sample.ram->usedPct, "%", "RAM"};
    sample.ramText = ramAmount(sample.ram->usedGiB, sample.ram->totalGiB, 60);
  }
  state.latest = std::move(sample);
  ++state.tick;
  // The speed control is session-only. Never persist it as a side effect
  // of saving an inference connection.
  auto cadence = cfg;
  cadence.refreshMs = refreshMs = interval;
  updateDashboardHistory(state, cadence);
}

void WindowsDashboard::processes(std::vector<ProcessEntry> rows) {
  std::vector<CpuProcessInfo> cpu;
  for (const auto& p : rows)
    cpu.push_back({p.pid, p.name, {}, p.cpuPct, p.ramBytes, p.startTicks});
  auto ram = cpu;
  std::ranges::sort(cpu, std::greater{}, &CpuProcessInfo::cpuPct);
  std::ranges::sort(ram, std::greater{}, &CpuProcessInfo::ramBytes);
  std::erase_if(rows, [](const auto& p) { return !p.gpuUtilPct.value_or(0) && !p.vramUsedGiB.value_or(0); });
  std::lock_guard lock(mutex);
  state.customCpuProcesses = std::move(cpu);
  state.customRamProcesses = std::move(ram);
  state.customGpuProcesses = std::move(rows);
}

void WindowsDashboard::monitorServers() {
  // One worker owns the monitor's counter baselines. Never wait for HTTP
  // under the collector lock, or publish a reply for a previous connection.
  if (pending.valid()) {
    if (requested != cfg.inference) stop.request_stop();
    if (pending.wait_for(0s) != std::future_status::ready) return;
    try {
      auto servers = pending.get();
      if (!stop.stop_requested()) state.latest.inference = std::move(servers);
    } catch (const std::exception&) {
      state.latest.inference.clear();
    }
  }
  const auto now = SampleClock::now();
  if (!cfg.inference.enabled || (cfg.inference.endpoint.empty() && cfg.inference.logFile.empty())) return;
  if (requested == cfg.inference && now < nextRequest) return;
  requested = cfg.inference;
  nextRequest = now + 1s;
  stop = std::stop_source{};
  pending = std::async(std::launch::async, [this, settings = requested, token = stop.get_token()] {
    return monitor.sample(settings, token);
  });
}

void WindowsDashboard::configure(std::string_view settings) {
  const auto input = Json::parse(settings, nullptr, false);
  auto next = cfg;
  auto& options = next.inference;
  for (auto [key, target] : {std::pair{"logFile", &options.logFile},
                             {"generationCounter", &options.generationCounter},
                             {"promptCounter", &options.promptCounter}}) {
    if (!input.contains(key) || !input.at(key).is_string()) { message = "Invalid settings"; return; }
    *target = input.at(key);
    if (target->size() > 2048 || target->find_first_of("\r\n\0", 0, 3) != target->npos) {
      message = "Use a single line up to 2048 bytes.";
      return;
    }
  }
  if (!options.logFile.empty()) options.enabled = options.logs = true;
  if (!next.save()) { message = "Could not save inference settings."; return; }
  cfg = std::move(next);
  resetInference(state);
}

Json WindowsDashboard::read(std::string_view screen, int width, std::string_view command) {
  std::lock_guard lock(mutex);
  using C = Command;
  auto run = [&](C cmd) { applyCommand(state, cfg, cmd, {140, 26}); };
  const auto previous = state.screen;
  if (screen == "Overview") state.screen = Screen::Overview;
  else if (screen == "Inference") state.screen = Screen::Llm;
  else if (screen == "MemoryMap") state.screen = Screen::MemoryMap;
  else if (screen == "Custom") {
    if (state.screen != Screen::Custom && state.screen != Screen::CustomPicker) run(C::ChooseCustomView);
  } else throw std::invalid_argument("Unknown desktop page");
  if (previous != state.screen || !command.empty()) message.clear();

  auto split = [](std::string_view text) {
    const auto space = text.find(' ');
    return std::pair{text.substr(0, space), space == text.npos ? std::string_view{} : text.substr(space + 1)};
  };
  const auto [key, arg] = split(command);
  int index = -1;
  if (!arg.empty()) {
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, index);
    if (parsed.ec != std::errc{} || parsed.ptr != end) index = -1;
  }
  if (key == "server" && isInferenceDashboard(state.screen)) {
    auto [action, data] = split(arg);
    connections.command(action, data, state, cfg);
  } else if (key == "configure" && isInferenceDashboard(state.screen)) configure(arg);
  else if (key == "device" && index >= 0 && index <= static_cast<int>(state.latest.gpus.size())) {
    if (index) state.processes.device = index - 1;
    else state.processes.device.reset();
  } else if (key == "space" && isInferenceDashboard(state.screen)) run(C::Toggle);
  else if (screen == "Custom") {
    if (key == "menu" || key == "refresh") {
      state.customViews = loadCustomViews(directory);
      run(C::ChooseCustomView);
    } else if (key == "choose" && index >= 0 && index < static_cast<int>(state.customViews.size())) {
      state.customViewSel = index;
      run(C::Activate);
    } else if (key == "5") run(C::CycleCustomViews);
    else if (key == "meters") run(C::CycleCpuMeters);
    else if (key == "fold") {
      if (!state.foldedTimelines.erase(std::string(arg))) state.foldedTimelines.emplace(arg);
    } else if (key == "import" && state.screen == Screen::CustomPicker && !importing.valid()) {
      state.customImportPending = true;
      importing = std::async(std::launch::async, [this, source = std::string(arg)] {
        return importCustomView(source, directory, cancel);
      });
    }
  }
  if (importing.valid() && importing.wait_for(0s) == std::future_status::ready) {
    state.customImportPending = false;
    auto result = importing.get();
    if (result.entry) state.customViews = loadCustomViews(directory);
    if (screen == "Custom") message = result.entry ? "Imported " + result.entry->title : result.error;
  }
  connections.finish(state, cfg);
  monitorServers();
  auto display = cfg;
  display.refreshMs = refreshMs;
  auto model = page(state, display, std::clamp(width, 320, 7680));
  if (isInferenceDashboard(state.screen)) {
    model["connection"] = connections.model(cfg);
    model["settings"] = {{"logFile", cfg.inference.logFile}, {"generationCounter", cfg.inference.generationCounter},
                         {"promptCounter", cfg.inference.promptCounter}};
  }
  if (!message.empty()) model["message"] = message;
  return model;
}
}  // namespace aiz::desktop
