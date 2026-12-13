#pragma once

#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/gpu_sensors.h>

#include <optional>
#include <string>
#include <vector>

namespace aiz {

struct GpuTelemetrySnapshot : GpuSensors {
  std::optional<double> memUtilPct;
  std::optional<double> watts;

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
  std::optional<Sample> gpu;
  std::optional<Sample> gpuMemUtil;
  std::optional<Sample> gpuClock;
  std::optional<Sample> gpuMemClock;
  std::optional<Sample> gpuEnc;
  std::optional<Sample> gpuDec;
  std::optional<Sample> pcieRx;
  std::optional<Sample> pcieTx;

  // Optional per-GPU details for header/status rendering.
  std::vector<GpuTelemetrySnapshot> gpus;

  // One representative package temperature per detected CPU device.
  std::vector<double> cpuTempsC;

  // Percent (0..100).
  std::optional<Sample> ramPct;
  std::optional<Sample> vramPct;

  // Pre-formatted memory strings are okay for now; we can refactor to typed later.
  std::string ramText;
  std::string vramText;
};

}  // namespace aiz
