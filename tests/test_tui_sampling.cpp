#include "test_framework.h"
#include "../src/aiz/tui/demo_sampler.h"

#include <condition_variable>
#include <stdexcept>

using namespace aiz;
using namespace std::chrono_literals;

TEST_CASE("A failed GPU read leaves other adapters live and the worker recovers") {
  std::mutex mutex;
  std::condition_variable ready;
  std::vector<ncurses::GpuPoll> polls;
  int attempts = 0;
  ncurses::GpuTelemetrySampler sampler(2, {0, {}}, [&](unsigned gpu) {
    if (gpu == 0 && ++attempts == 1) throw std::runtime_error("device resetting");
    metrics::GpuTelemetry result;
    result.utilPct = 37;
    return result;
  });
  sampler.start([&](ncurses::GpuPoll poll) {
    std::lock_guard lock(mutex);
    polls.push_back(std::move(poll));
    ready.notify_one();
  });
  {
    std::unique_lock lock(mutex);
    REQUIRE(ready.wait_for(lock, 5s, [&] { return polls.size() >= 2; }));
  }
  sampler.stop();
  REQUIRE(!polls[0].devices[0]);
  REQUIRE(polls[0].devices[1]->utilPct == 37);
  REQUIRE(polls[1].devices[0]->utilPct == 37);
  REQUIRE(polls[1].devices[1]->utilPct == 37);
  REQUIRE(polls[1].sequence == polls[0].sequence + 1);
  REQUIRE(polls[1].acquired > polls[0].acquired);
}

TEST_CASE("Replaying a GPU poll never refreshes its age or appends a DMON row") {
  TuiState state;
  Config cfg;
  ncurses::GpuPoll data;
  data.sequence = 1;
  auto& gpu = data.devices.emplace_back().emplace();
  gpu.utilPct = 0;
  gpu.pcieRxMBps = 5;
  gpu.pcieTxMBps = 0;
  gpu.source = "nvml";
  publishGpu(state, cfg, data);
  data.acquired += 500ms;
  publishGpu(state, cfg, data);
  expireGpu(state, SampleClock::time_point{} + 999ms);
  REQUIRE(state.latest.gpus[0].utilPct == 0);
  REQUIRE(state.latest.pcieTx->value == 0);
  expireGpu(state, SampleClock::time_point{} + 1s);
  REQUIRE(!state.latest.gpus[0].utilPct);
  REQUIRE(!state.latest.pcieRx);
  REQUIRE(state.dmon.samples.size() == 1);
  REQUIRE(state.dmon.samples.front().gpus[0].utilPct == 0);
  REQUIRE(state.customHistory.gpuTimes.size() == 1);
}

TEST_CASE("Dashboard totals count available PCIe directions independently and retain a reported zero") {
  TuiState state;
  Config cfg;
  ncurses::GpuPoll poll;
  poll.sequence = 1;
  auto& first = poll.devices.emplace_back().emplace();
  first.source = "nvml";
  first.pcieRxMBps = 15;
  auto& second = poll.devices.emplace_back().emplace();
  second.source = "nvml";
  second.pcieTxMBps = 0;
  publishGpu(state, cfg, poll);
  REQUIRE(state.latest.pcieRx.has_value());
  REQUIRE(state.latest.pcieTx.has_value());
  REQUIRE(state.latest.pcieRx->value == 15);
  REQUIRE(state.latest.pcieTx->value == 0);
  REQUIRE(state.customHistory.pcieRx.values().back() == 15);
  REQUIRE(state.customHistory.pcieTx.values().back() == 0);
  ++poll.sequence;
  second.pcieTxMBps.reset();
  second.pcieRxMBps = 2;
  second.pcieEstimated = true;
  second.source = "amdgpu-sysfs";
  publishGpu(state, cfg, poll);
  REQUIRE(state.latest.pcieRx->value == 17);
  REQUIRE(state.latest.pcieRx->label == "mixed");
  REQUIRE(!state.latest.pcieTx);
}

TEST_CASE("Demo and live samples share host, GPU and process publication") {
  Config cfg;
  TuiState state;
  DemoSampler sampler;
  ProcessRequest request{false, true, 2, 3};
  auto poll = sampler.sample(request);
  publishGpu(state, cfg, std::move(poll.gpu));
  publishHost(state, cfg, request, std::move(poll.host));
  REQUIRE(state.latest.gpus.size() == DemoSampler::gpuCount);
  REQUIRE(state.latest.pcieRx.has_value());
  REQUIRE(state.latest.ramPct.has_value());
  REQUIRE(state.customCpuProcesses.size() == 2);
  REQUIRE(state.customRamProcesses.size() == 3);
  REQUIRE(state.customGpuProcesses.size() == 9);
  REQUIRE(state.customGpuProcesses[0].pid == 1000);
  REQUIRE(state.customGpuProcesses[1].pid == 1000);
  REQUIRE(state.customGpuProcesses[1].gpuIndex == 1);
  REQUIRE(state.customCpuProcesses.front().pid == 1000);
  REQUIRE(state.customRamProcesses.front().pid == 1011);
}

TEST_CASE("Memory Map samples one RSS per process lifetime and separate per-GPU VRAM") {
  ProcessRequest request;
  request.memoryServers.emplace(42, 123);
  REQUIRE(request.gpu());
  HostPoll poll;
  poll.selectProcesses({{{42, "worker", {}, 0, 2ull << 30, 123}, {{0, {}, 0, {}}, {1, {}, 3, {}}, {2, {}, {}, {}}}},
                        {{42, "other", {}, 0, 5ull << 30, 124}, {}}}, request);
  REQUIRE(poll.processRows.empty());
  TuiState state;
  publishHost(state, Config{}, request, std::move(poll));
  REQUIRE(state.serverMemory.size() == 1);
  const auto& usage = state.serverMemory.at({42, 123});
  REQUIRE(usage.ramGiB == 2);
  REQUIRE(usage.vramGiB.size() == 2);
  REQUIRE(usage.vramGiB.at(0) == 0);
  REQUIRE(usage.vramGiB.at(1) == 3);
  publishHost(state, Config{}, request, {});
  REQUIRE(state.serverMemory.empty());
}
