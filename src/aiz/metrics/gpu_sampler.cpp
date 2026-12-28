// SPDX-License-Identifier: MIT
#include <aiz/metrics/gpu_sampler.h>

#include "gpu_inventory.h"
#include "../bench/gpu_identity.h"
#include "gpu_reader.h"

#include <algorithm>

namespace aiz {

std::vector<NvmlAdapter> detectNvmlAdapters() {
  std::vector<NvmlAdapter> devices;
  for (const auto& id : nvml::identities())
    devices.push_back({id.name, bench::pciSlotName(id.pci)});
  return devices;
}

GpuInventory::GpuInventory(std::vector<NvmlAdapter> nvidia, std::vector<LinuxGpuDevice> devices)
    : nvml(std::move(nvidia)), drm(std::move(devices)) {
  if (nvml.empty()) return;
  std::erase_if(drm, [&](const LinuxGpuDevice& device) {
    if (device.vendor != GpuVendor::Nvidia) return false;
    // Keep an OS-only NVIDIA card when it is distinct from every NVML
    // ordinal. An unknown identity cannot rule out a duplicate.
    const auto slot = bench::parsePciAddress(device.pciSlotName);
    return std::any_of(nvml.begin(), nvml.end(), [&](const auto& adapter) {
      if (device.luid && adapter.luid) return device.luid == adapter.luid;
      const auto other = bench::parsePciAddress(adapter.pciSlotName);
      return !slot || !other || slot == other;
    });
  });
}

#if defined(AI_Z_PLATFORM_LINUX)
GpuInventory detectGpus() {
  return {detectNvmlAdapters(), enumerateLinuxGpus()};
}
#endif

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
    const auto& adapter = inventory.nvml.at(index);
    t.name = adapter.name.empty() ? "NVIDIA GPU" : adapter.name;
    t.pciSlotName = adapter.pciSlotName;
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
    : reader_(inventory, options) {
  devices_.reserve(inventory.size());
  for (unsigned i = 0; i < inventory.size(); ++i) devices_.push_back(gpuMetadata(inventory, i));
}

bool metrics::GpuSamplingSession::matches(const GpuInventory& inventory) const {
  return reader_.matches(inventory);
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
  metrics::GpuReader reader(inventory, {.oneShot = true});
  auto gpu = gpuMetadata(inventory, index);
  if (auto reading = reader.read(index)) applyReading(gpu, std::move(*reading));
  return gpu;
}

std::vector<GpuTelemetry> sampleAllGpuTelemetry() {
  return metrics::GpuSamplingSession(detectGpus(), {.oneShot = true}).sample();
}

}  // namespace aiz
