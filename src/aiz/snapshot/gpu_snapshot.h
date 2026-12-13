#pragma once

#include <aiz/metrics/gpu_sampler.h>
#include <aiz/snapshot/snapshot.h>

namespace aiz {

DeviceSnapshot gpuSnapshot(const GpuTelemetry& gpu);

}  // namespace aiz
