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
    t.name = readNvmlGpuNameForGpu(index).value_or("NVIDIA GPU");
    if (const auto pci = readNvmlPciBusIdForGpu(index)) t.pciSlotName = bench::pciSlotName(*pci);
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

GpuTelemetry sample(const GpuInventory& inventory, unsigned int index) {
  auto t = gpuMetadata(inventory, index);
  if (const auto* dev = inventory.device(index)) {
#if defined(AI_Z_PLATFORM_WINDOWS)
    if (dev->luid) {
      if (auto reading = metrics::readWindowsGpuTelemetry(index, dev->luid, dev->pciSlotName))
        applyReading(t, std::move(*reading));
    }
    if (!t.vramTotalGiB && dev->dedicatedBytes)
      t.vramTotalGiB = static_cast<double>(dev->dedicatedBytes) / (1ULL << 30);
#else
    if (const auto reading = readLinuxGpuTelemetry(inventory.drm, index - inventory.nvmlCount)) {
      static_cast<GpuSensors&>(t) = *reading;
      t.powerWatts = reading->watts;
      t.source = reading->source;
      if (!reading->name.empty()) t.name = reading->name;
    }
#endif
    return t;
  }

  if (auto reading = metrics::readNvmlGpuTelemetry(index, {}, true)) applyReading(t, std::move(*reading));
  return t;
}

}  // namespace

metrics::GpuSamplingSession::GpuSamplingSession(const GpuInventory& inventory)
    : reader_(inventory.nvmlCount, inventory.drm) {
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
  for (auto& gpu : result) {
    if (auto reading = reader_.read(gpu.index)) applyReading(gpu, std::move(*reading));
  }
  return result;
}

unsigned int gpuCount() { return detectGpus().size(); }

std::optional<GpuTelemetry> sampleGpuTelemetry(unsigned int index) {
  const auto inventory = detectGpus();
  if (index >= inventory.size()) return std::nullopt;
  return sample(inventory, index);
}

std::vector<GpuTelemetry> sampleAllGpuTelemetry() {
  const auto inventory = detectGpus();
  std::vector<GpuTelemetry> result;
  result.reserve(inventory.size());
  for (unsigned int i = 0; i < inventory.size(); ++i) result.push_back(sample(inventory, i));
  return result;
}

}  // namespace aiz
