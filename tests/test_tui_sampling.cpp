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
  REQUIRE(state.customGpuProcesses.size() == 8);
  REQUIRE(state.customCpuProcesses.front().pid == 1000);
  REQUIRE(state.customRamProcesses.front().pid == 1011);
}
