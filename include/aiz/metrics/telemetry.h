#pragma once

#include <aiz/metrics/gpu_sensors.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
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
      rate = std::max(rate, units::toGigabytesPerSecond(*value));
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

  bool hasCombinedVideoOnly() const {
    return videoActivityPct.has_value() && !encoderUtilPct && !decoderUtilPct;
  }
};

// Server reports have their own device identities. Neither backend names
// nor per-card sizes imply a mapping to the local GPU inventory.
struct ModelMemory {
  struct Footprint {
    std::string name;
    std::optional<double> vramPerGpuGiB, hostWeightsGiB;
    std::optional<bool> serving, parked;
    std::optional<double> loads, unloads;
  };
  std::vector<Footprint> models;

  // llama.cpp log reports.

  enum class Kind { Weights, Kv, Compute, Output, Loading, Ready, Unloaded };
  struct Event {
    Kind kind;
    std::string backend;
    double gib = 0;
  };
  std::map<std::string, std::map<Kind, double>> buffers;
  std::map<unsigned, std::string> layers;
  std::optional<std::pair<unsigned, unsigned>> offloaded;  // count, total
  std::vector<Event> events;  // Oldest first, including reports from the previous load.

  bool empty() const { return models.empty() && buffers.empty() && layers.empty() && !offloaded && events.empty(); }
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
  std::uint64_t startTicks = 0;  // Local PID lifetime, shared with process sampling.
  ModelMemory memory;
};

}  // namespace aiz
