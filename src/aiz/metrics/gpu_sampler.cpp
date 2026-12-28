// SPDX-License-Identifier: MIT
#include <aiz/metrics/gpu_sampler.h>

#include "gpu_inventory.h"
#include "../bench/gpu_identity.h"
#include "gpu_reader.h"

namespace aiz {

GpuTelemetry gpuMetadata(const GpuInventory& inventory, unsigned int index) {
  GpuTelemetry t;
  t.index = index;
  if (const auto* dev = inventory.device(index)) {
    t.vendor = dev->vendor;
    t.name = dev->name.empty() ? dev->driver + " (" + dev->drmCard + ")" : dev->name;
    t.pciSlotName = dev->pciSlotName;
#if defined(AI_Z_PLATFORM_WINDOWS)
    t.source = "dxgi";
#else
    t.source = "sysfs";
#endif
  } else {
    t.vendor = GpuVendor::Nvidia;
    t.source = "nvml";
    const auto identity = nvml::identity(index);
    t.name = identity && *identity->name ? identity->name : "NVIDIA GPU";
    if (identity) t.pciSlotName = bench::pciSlotName(identity->pci);
  }
  return t;
}

namespace {

void applyReading(GpuTelemetry& gpu, metrics::GpuTelemetry reading) {
  gpu.powerWatts = reading.watts;
  gpu.smActivePct = reading.smActivePct;
  if (!reading.name.empty()) gpu.name = std::move(reading.name);
  if (!reading.source.empty()) gpu.source = std::move(reading.source);
  static_cast<GpuSensors&>(gpu) = std::move(reading);
}

}  // namespace

metrics::GpuSamplingSession::GpuSamplingSession(const GpuInventory& inventory, GpuReadOptions options)
    : reader_(inventory.nvmlCount, inventory.drm, options) {
  devices_.reserve(inventory.size());
  for (unsigned i = 0; i < inventory.size(); ++i) devices_.push_back(gpuMetadata(inventory, i));
}

bool metrics::GpuSamplingSession::matches(const GpuInventory& inventory) const {
  if (!reader_.matches(inventory)) return false;
  for (unsigned i = 0; i < inventory.nvmlCount; ++i) {
    const auto pci = readNvmlPciBusIdForGpu(i);
    if (pci && bench::pciSlotName(*pci) != devices_[i].pciSlotName) return false;
  }
  return true;
}

std::vector<GpuTelemetry> metrics::GpuSamplingSession::sample() {
  auto result = devices_;
#if defined(AI_Z_PLATFORM_WINDOWS)
  const auto counters = readWindowsAdapterCounters();
#endif
  for (auto& gpu : result) {
#if defined(AI_Z_PLATFORM_WINDOWS)
    auto reading = reader_.read(gpu.index, counters);
#else
    auto reading = reader_.read(gpu.index);
#endif
    if (reading) applyReading(gpu, std::move(*reading));
  }
  return result;
}

unsigned int gpuCount() { return detectGpus().size(); }

std::optional<GpuTelemetry> sampleGpuTelemetry(unsigned int index) {
  const auto inventory = detectGpus();
  if (index >= inventory.size()) return std::nullopt;
  metrics::GpuReader reader(inventory.nvmlCount, inventory.drm, {.oneShot = true});
  auto gpu = gpuMetadata(inventory, index);
  if (auto reading = reader.read(index)) applyReading(gpu, std::move(*reading));
  return gpu;
}

std::vector<GpuTelemetry> sampleAllGpuTelemetry() {
  return metrics::GpuSamplingSession(detectGpus(), {.oneShot = true}).sample();
}

}  // namespace aiz
