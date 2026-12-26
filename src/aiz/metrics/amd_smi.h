#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>

namespace aiz {

// Discrete gpu_metrics energy accumulators count 2^-16 joules. Divide first
// to keep the conversion exact even for counts too large to multiply by 1000.
inline std::optional<std::uint64_t> amdEnergyMilliJoules(std::uint64_t ticks) {
  if (ticks == UINT64_MAX) return std::nullopt;
  constexpr std::uint64_t ticksPerJoule = 1ULL << 16;
  return ticks / ticksPerJoule * 1000 + ticks % ticksPerJoule * 1000 / ticksPerJoule;
}

// A single percentage for a multi-instance media block is its busiest
// reported engine. Missing engines must not dilute the reading.
inline void recordAmdActivity(std::optional<double>& peak, unsigned value) {
  if (value <= 100 && (!peak || value > *peak)) peak = value;
}

struct AmdSmiTelemetry : LinuxGpuTelemetry {
  // Content revision of the discrete GPU metrics table (format 1), if read.
  std::optional<unsigned> metricsRevision;
  bool needsFirmwareRead() const;
};

// Returns only fields that the installed AMD SMI library actually supplies.
AmdSmiTelemetry readAmdSmi(const std::string& pciSlotName);
void fillMissingAmdSensors(LinuxGpuTelemetry& target, const LinuxGpuTelemetry& fallback);

}  // namespace aiz
