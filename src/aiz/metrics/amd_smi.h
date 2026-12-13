#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>

namespace aiz {

struct AmdSmiTelemetry : LinuxGpuTelemetry {
  // Content revision of the discrete GPU metrics table (format 1), if read.
  std::optional<unsigned> metricsRevision;
  bool needsFirmwareRead() const;
};

// Returns only fields that the installed AMD SMI library actually supplies.
AmdSmiTelemetry readAmdSmi(const std::string& pciSlotName);
void fillMissingAmdSensors(LinuxGpuTelemetry& target, const LinuxGpuTelemetry& fallback);

}  // namespace aiz
