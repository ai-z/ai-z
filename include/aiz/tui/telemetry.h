#pragma once

#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/gpu_sensors.h>
#include <aiz/metrics/ram_usage.h>

#include <optional>
#include <string>
#include <vector>

namespace aiz {

struct GpuTelemetrySnapshot : GpuSensors {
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
