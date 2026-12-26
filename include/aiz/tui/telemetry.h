#pragma once

#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/gpu_sensors.h>
#include <aiz/metrics/ram_usage.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace aiz {

// PCIe is full duplex. Compare the busier direction with the negotiated
// one-way capacity at this poll, before zoom or aggregation can mix link speeds.
inline std::optional<double> pcieLoadPct(const GpuSensors& gpu) {
  const auto capacity = gpu.pcieCapacityGBps();
  if (!capacity || *capacity <= 0) return std::nullopt;
  double rate = -1;
  for (const auto value : {gpu.pcieRxMBps, gpu.pcieTxMBps}) {
    if (value && std::isfinite(*value) && *value >= 0)
      rate = std::max(rate, *value * (1024.0 * 1024.0 / 1e9));
  }
  // With only a combined reading, half the total is a lower bound on
  // the busier direction. Mark the resulting percentage as an estimate.
  if (rate < 0 && gpu.pcieCombinedGBps && std::isfinite(*gpu.pcieCombinedGBps))
    rate = *gpu.pcieCombinedGBps / 2;
  if (rate < 0) return std::nullopt;
  return std::min(100.0, 100 * rate / *capacity);
}

inline bool estimatedPcieLoad(const GpuSensors& gpu) {
  return gpu.pcieEstimated || (gpu.pcieCombinedGBps && !gpu.pcieRxMBps && !gpu.pcieTxMBps);
}

struct GpuTelemetrySnapshot : GpuSensors {
  std::string source;
  std::optional<double> memUtilPct;
  std::optional<double> watts;
  std::optional<double> smActivePct;  // Busy streaming multiprocessors, 0–100%.

  std::optional<double> vramPercent() const {
    if (!vramUsedGiB || !vramTotalGiB || *vramTotalGiB <= 0.0) return std::nullopt;
    return 100.0 * *vramUsedGiB / *vramTotalGiB;
  }

  bool hasCombinedVideoOnly() const {
    return videoActivityPct.has_value() && !encoderUtilPct && !decoderUtilPct;
  }
};

// Rates are per server. Completed llama.cpp timings remain visible while idle.
struct InferenceTelemetry {
  std::string id;
  std::string engine;
  std::string model;
  std::string source;
  std::string address;
  int pid = 0;
  std::optional<double> generation;
  std::optional<double> prompt;
  std::optional<double> lastGeneration;
  std::optional<double> lastPrompt;
  std::optional<double> active;
  std::optional<double> queued;
  std::optional<double> kvPct;
  std::optional<double> ttftMs;
  std::optional<double> contextUsed;
  std::optional<double> contextSize;

  // Engine capacity and model limit are independent of the current slot buffers.
  std::optional<double> modelLimit;
  std::optional<double> kvMaxTokens;
  std::optional<double> kvMaxGiB;
  std::string kvType;
  std::optional<double> prefixHitPct;
  std::optional<double> draftAcceptedPct;
  std::optional<double> preemptions;
  std::optional<double> requests;
  std::optional<double> promptTokens;
  std::optional<double> outputTokens;
  // Cumulative histogram means. ttftMs above covers only the latest interval.
  std::optional<double> meanFirstMs;
  std::optional<double> meanTokenMs;
  std::optional<double> meanQueueMs;
  std::optional<double> meanRequestMs;
};

struct TelemetrySnapshot {
  std::vector<InferenceTelemetry> inference;
  std::optional<Sample> cpu;
  std::optional<Sample> cpuMax;
  std::vector<CpuCoreUsage> cpuCores;
  std::optional<Sample> disk;
  std::optional<Sample> diskRead;
  std::optional<Sample> diskWrite;
  std::optional<Sample> netRx;
  std::optional<Sample> netTx;
  // Directional totals for adapters that report separate counters.
  std::optional<Sample> pcieRx;
  std::optional<Sample> pcieTx;

  // Optional per-GPU details for header/status rendering.
  std::vector<GpuTelemetrySnapshot> gpus;

  // One representative package temperature per detected CPU device.
  std::vector<double> cpuTempsC;

  std::optional<RamUsage> ram;
  std::optional<Sample> ramPct;

  // Pre-formatted memory strings are okay for now; we can refactor to typed later.
  std::string ramText;
  std::string vramText;
};

}  // namespace aiz
