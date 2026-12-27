#pragma once

#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/ram_usage.h>
#include <aiz/metrics/telemetry.h>
#include <vector>

namespace aiz {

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
