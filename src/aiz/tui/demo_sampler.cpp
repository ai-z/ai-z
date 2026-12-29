#include "demo_sampler.h"

#include <cmath>

namespace aiz {

static std::vector<metrics::UserProcess> demoProcesses(
    const std::vector<std::optional<metrics::GpuTelemetry>>& gpus, const ModelMemory& memory) {
  std::vector<metrics::UserProcess> processes;
  const char* names[] = {"inference", "renderer", "terminal", "editor", "worker", "indexer",
                         "compositor", "file-manager", "audio", "sync", "agent", "shell"};
  for (int i = 0; i < 12; ++i) {
    auto& row = processes.emplace_back();
    row.cpu = {1000 + i, names[i], {}, 83.0 / (i + 1), 1024ull * 1024 * (64 + i * 36)};
    if (!i) {
      row.cpu.cmdline = "llama-server --model demo-8b.gguf --ctx-size 32768 --port 8080";
      // Only part of the mapped file is resident. Both GPU rows belong to this PID.
      if (memory.buffers.contains("CPU_Mapped")) row.cpu.ramBytes += 256ull << 20;
      for (unsigned device = 0; device < 2; ++device) {
        const auto it = memory.buffers.find("CUDA" + std::to_string(device));
        if (it == memory.buffers.end()) continue;
        double gib = 0.125;  // Runtime overhead
        for (const auto& [_, size] : it->second) gib += size;
        row.gpus.push_back({device, *gpus[device]->utilPct * 0.75, gib, {}});
      }
      continue;
    }
    if (i < 8 && !gpus.empty()) {
      const auto index = static_cast<unsigned>(i % gpus.size());
      const auto& gpu = gpus[index];
      const double share = i > 1 && static_cast<unsigned>(i) < gpus.size() ? 0.75 : 0.1;
      if (gpu && gpu->utilPct && gpu->vramUsedGiB)
        row.gpus.push_back({index, *gpu->utilPct * share, *gpu->vramUsedGiB * share, {}});
    }
  }
  return processes;
}

// Start with a loaded model, then replay an unload and staged reload.
static bool demoMemory(ModelMemory& memory, std::uint64_t tick) {
  using Kind = ModelMemory::Kind;
  const auto step = (tick + 6) % 60;
  if (tick >= 54) memory.events.push_back({Kind::Unloaded, {}});
  if (step < 2) return false;
  memory.events.push_back({Kind::Loading, {}});
  const auto report = [&](Kind kind, const char* backend, double gib) {
    memory.buffers[backend][kind] = gib;
    memory.events.push_back({kind, backend, gib});
  };
  report(Kind::Weights, "CPU_Mapped", 0.75);
  for (unsigned i = 0; i < 4; ++i) memory.layers[i] = "CPU";
  if (step == 2) return false;
  report(Kind::Weights, "CUDA0", 2);
  for (unsigned i = 4; i < 20; ++i) memory.layers[i] = "CUDA0";
  if (step == 3) return false;
  report(Kind::Weights, "CUDA1", 1.5);
  for (unsigned i = 20; i < 32; ++i) memory.layers[i] = "CUDA1";
  memory.offloaded = {28, 32};
  if (step == 4) return false;
  report(Kind::Kv, "CUDA0", 0.5);
  report(Kind::Kv, "CUDA1", 0.375);
  if (step == 5) return false;
  report(Kind::Compute, "CUDA0", 0.25);
  report(Kind::Compute, "CUDA1", 0.125);
  report(Kind::Output, "CPU", 1.0 / 1024);
  memory.events.push_back({Kind::Ready, {}});
  return true;
}

DemoPoll DemoSampler::sample(const ProcessRequest& request) {
  DemoPoll poll;
  auto& latest = poll.host.latest;
  auto& gpuTel = poll.gpu.devices;
  gpuTel.resize(gpuCount);
  ++uiTick;
  const double cpuVal = dbgCpu.next();
  latest.cpu = Sample{cpuVal, "%", "debug"};
  const double maxBusy = std::max(cpuVal, dbgCpuMax.next());
  for (unsigned int i = 0; i < 8; ++i) {
    latest.cpuCores.push_back({0, i, maxBusy * (1.0 - i / 10.0)});
  }
  latest.diskRead = Sample{dbgDiskR.next(), units::mebibytesPerSecond, ""};
  latest.diskWrite = Sample{dbgDiskW.next(), units::mebibytesPerSecond, ""};
  latest.netRx = Sample{dbgNetRx.next(), units::mebibytesPerSecond, ""};
  latest.netTx = Sample{dbgNetTx.next(), units::mebibytesPerSecond, ""};

  const double totalRam = readRamTotalGiB().value_or(16.0);
  const double ramPctV = dbgRamPct.next();
  const double usedRam = (ramPctV / 100.0) * totalRam;
  latest.ram = RamUsage{usedRam, totalRam, ramPctV};

  const double util = dbgGpu.next();
  metrics::GpuTelemetry gt;
  gt.utilPct = util;
  gt.smActivePct = util * (0.6 + 0.3 * std::sin(uiTick * 0.14));
  gt.memUtilPct = gt.memActivityPct = util * 0.8;
  gt.vramUsedGiB = 4.0 + (dbgVramPct.next() / 100.0) * 20.0;
  gt.vramTotalGiB = 24.0;
  gt.watts = dbgGpuW.next();
  gt.tempC = dbgGpuTemp.next();
  gt.gpuClockMHz = static_cast<unsigned int>(1500 + util * 5);
  gt.memClockMHz = static_cast<unsigned int>(8000 + util * 10);
  gt.encoderUtilPct = util * 0.3;
  gt.decoderUtilPct = util * 0.2;
  gt.hotspotC = *gt.tempC + 12;
  gt.memoryTempC = *gt.tempC + 6;
  gt.powerLimitWatts = 300;
  gt.voltageMv = static_cast<unsigned int>(650 + 4 * util);
  gt.fanRpm = static_cast<unsigned int>(800 + 24 * util);
  gt.fanPct = 20 + 0.6 * util;
  gt.gttUsedGiB = 0.5 + util * 0.02;
  gt.gttTotalGiB = 16;
  gt.visibleVramUsedGiB = gt.vramUsedGiB;
  gt.visibleVramTotalGiB = gt.vramTotalGiB;
  gt.socClockMHz = 900;
  gt.fabricClockMHz = 1250;
  gt.dclkMHz = 25 + static_cast<unsigned>(util * 8);
  gt.socVoltageMv = 825;
  gt.memVoltageMv = 1250;
  gt.vrGfxTempC = *gt.tempC + 3;
  gt.vrSocTempC = *gt.tempC - 2;
  gt.vrMemTempC = *gt.tempC + 1;
  gt.sampleCycles = uiTick * 500ULL;
  gt.pptCycles = uiTick * 5ULL;
  gt.prochotCycles = gt.socketThermalCycles = gt.vrThermalCycles = gt.hbmThermalCycles = 0;
  gt.videoActivityPct = util * 0.4;
  gt.throttled = *gt.tempC > 88;
  gt.eccCorrectable = 0;
  gt.eccUncorrectable = 0;
  gt.eccDeferred = 0;
  gt.pcieLinkGen = 4;
  gt.pcieLinkWidth = 16;
  gt.pcieRxMBps = dbgPcieRx.next();
  gt.pcieTxMBps = dbgPcieTx.next();
  gt.source = "nvml";
  gt.pstate = util > 10 ? "P2" : "P8";
  gt.jpegUtilPct = util * 0.05;
  gt.ofaUtilPct = util * 0.08;
  gt.videoClockMHz = 1200 + static_cast<unsigned>(util * 5);
  gt.powerAverageWatts = gt.watts;
  gt.powerInstantWatts = *gt.watts * (1 + 0.04 * std::sin(uiTick * 0.3));
  gt.energyMilliJoules = uiTick * 75000ULL;
  gt.powerCapNs = uiTick * 1000ULL;
  gt.thermalThrottleNs = gt.swThermalSlowdownNs = gt.hwThermalSlowdownNs = gt.hwPowerBrakeNs = 0;
  gt.pcieReplayCount = 0;
  gt.bar1UsedBytes = 96ULL << 20;
  gt.bar1TotalBytes = 24ULL << 30;
  const auto simulateEngines = [](auto& gpu) {
    const double busy = *gpu.utilPct;
    gpu.computeUtilPct = busy * 0.8;
    gpu.renderUtilPct = busy * 0.3;
    gpu.copyUtilPct = busy * 0.2;
    gpu.mediaEnhancementUtilPct = busy * 0.1;
    gpu.euActivePct = busy * 0.75;
    gpu.euStallPct = busy * 0.25;
    gpu.euIdlePct = 100 - busy;
    gpu.memoryReadMBps = busy * 800;
    gpu.memoryWriteMBps = busy * 400;
    gpu.memoryBandwidthPct = busy * 0.6;
    gpu.throttleReason = *gpu.throttled ? "thermal" : "none";
    gpu.rasErrors["reset_uncorrectable"] = 0;
    gpu.powerMaxLimitWatts = 300;
  };
  simulateEngines(gt);
  gpuTel[0] = gt;
  for (unsigned int i = 1; i < gpuCount; ++i) {
    auto device = gt;
    device.utilPct = std::clamp(util + (i % 2 == 0 ? 11.0 : -14.0) * i, 0.0, 100.0);
    device.smActivePct = *device.utilPct * (0.6 + 0.3 * std::sin(uiTick * 0.14 + i));
    device.memUtilPct = device.memActivityPct = *device.utilPct * 0.8;
    device.encoderUtilPct = *device.utilPct * 0.3;
    device.decoderUtilPct = *device.utilPct * 0.2;
    device.pcieRxMBps = *gt.pcieRxMBps / (i + 1);
    device.pcieTxMBps = *gt.pcieTxMBps / (i + 1);
    device.watts = *gt.watts * (1.0 - 0.15 * i);
    device.tempC = *gt.tempC + i * 2.0;
    device.hotspotC = *device.tempC + 8;
    device.throttled = *device.tempC > 88;
    device.memoryTempC = *device.tempC + 4;
    // Exercise both video layouts in simulated GPUs.
    if (i == 1) {
      device.encoderUtilPct.reset();
      device.decoderUtilPct.reset();
    }
    device.videoActivityPct = *device.utilPct * 0.4;
    device.vramUsedGiB = *gt.vramUsedGiB * (1.0 - 0.12 * i);
    device.gpuClockMHz = *gt.gpuClockMHz - i * 100;
    simulateEngines(device);
    gpuTel[i] = device;
  }

  latest.cpuTempsC = {dbgGpuTemp.next()};
  poll.gpu.sequence = uiTick;
  poll.gpu.acquired = SampleClock::now();
  poll.gpu.wallTime = std::chrono::system_clock::now();

  auto& demo = poll.server;
  demo.id = "demo";
  demo.engine = "llama.cpp";
  demo.pid = 1000;
  demo.address = ":8080";
  demo.source = "simulated";
  const bool ready = demoMemory(demo.memory, uiTick);
  if (request.any()) poll.host.selectProcesses(demoProcesses(gpuTel, demo.memory), request);
  if (!ready) return poll;
  demo.model = "Demo 8B";
  demo.generation = 45.0 + 6 * std::sin(uiTick * 0.25);
  demo.prompt = uiTick % 40 < 4 ? 924.8 : 0.0;
  demo.lastGeneration = 46.3;
  demo.lastPrompt = 924.8;
  demo.active = 1;
  demo.queued = uiTick % 40 < 4 ? 2 : 0;
  demo.contextUsed = 9200 + uiTick % 1000;
  demo.contextSize = 32768;
  demo.kvPct = 43 + 12 * std::sin(uiTick * 0.035);
  demo.prefixHitPct = 78.6;
  demo.draftAcceptedPct = 56.3;
  demo.meanFirstMs = 194;
  demo.meanTokenMs = 21.5;
  demo.meanQueueMs = 12;
  demo.meanRequestMs = 5680;
  demo.requests = 82 + uiTick / 40;
  demo.promptTokens = 186142 + (uiTick / 40) * 1200;
  demo.outputTokens = 21034 + uiTick * 23;
  demo.preemptions = 0;
  return poll;
}

}  // namespace aiz
