// SPDX-License-Identifier: MIT
#include <aiz/metrics/gpu_sampler.h>

#include "gpu_inventory.h"
#include "../bench/gpu_identity.h"
#if defined(AI_Z_PLATFORM_WINDOWS)
#include "telemetry_readings.h"
#endif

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

GpuTelemetry sample(const GpuInventory& inventory, unsigned int index) {
  auto t = gpuMetadata(inventory, index);
  if (const auto* dev = inventory.device(index)) {
#if defined(AI_Z_PLATFORM_WINDOWS)
    if (dev->luid) {
      if (const auto reading = metrics::readWindowsGpuTelemetry(index, dev->luid, dev->pciSlotName)) {
        static_cast<GpuSensors&>(t) = *reading;
        t.powerWatts = reading->watts;
        t.source = reading->source;
      }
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

  if (auto nvml = readNvmlTelemetryForGpu(index)) {
    static_cast<GpuDeviceCounters&>(t) = *nvml;
    t.utilPct = nvml->gpuUtilPct;
    t.memActivityPct = nvml->memUtilPct;
    t.vramUsedGiB = nvml->memUsedGiB;
    t.vramTotalGiB = nvml->memTotalGiB;
    t.powerWatts = nvml->powerWatts;
    t.tempC = nvml->tempC;
    t.pstate = nvml->pstate;
    if (nvml->gpuClockMHz) t.gpuClockMHz = nvml->gpuClockMHz;
    if (nvml->memClockMHz) t.memClockMHz = nvml->memClockMHz;
    if (nvml->encoderUtilPct >= 0) t.encoderUtilPct = nvml->encoderUtilPct;
    if (nvml->decoderUtilPct >= 0) t.decoderUtilPct = nvml->decoderUtilPct;
  } else if (auto link = readNvmlPcieLinkForGpu(index)) {
    t.pcieLinkGen = link->generation;
    t.pcieLinkWidth = link->width;
  }
  if (auto rates = readNvmlPcieThroughputForGpu(index)) {
    t.pcieRxMBps = rates->rxMBps;
    t.pcieTxMBps = rates->txMBps;
  }
  return t;
}

}  // namespace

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
