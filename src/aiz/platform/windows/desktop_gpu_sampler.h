#pragma once

#include "../../metrics/gpu_reader.h"
#include <memory>

namespace aiz::platform {
struct DesktopGpuReading {
  std::string id, name;
  std::optional<metrics::GpuTelemetry> sensors;
  metrics::WindowsAdapterCounters counters;
};

// Own the reader and its per-adapter baselines for one DXGI topology.
class DesktopGpuSampler {
public:
  DesktopGpuSampler();
  ~DesktopGpuSampler();
  std::vector<DesktopGpuReading> sample();
private:
  struct Session;
  std::unique_ptr<Session> session_;
};
}  // namespace aiz::platform
