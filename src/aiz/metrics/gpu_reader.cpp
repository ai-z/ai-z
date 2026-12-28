#include "gpu_reader.h"

#include <algorithm>

#if defined(AI_Z_PLATFORM_WINDOWS)
#include <objbase.h>
#endif

namespace aiz::metrics {

GpuReader::GpuReader(const GpuInventory& inventory, GpuReadOptions options)
    : inventory_(inventory), options_(options) {
  intel_.resize(inventory.drm.size());
#if defined(AI_Z_PLATFORM_LINUX)
  amdPcie_.resize(inventory.drm.size());
#elif defined(AI_Z_PLATFORM_WINDOWS)
  smCounters_.resize(inventory.nvmlCount());
  for (const auto& dev : inventory.nvml) adapters_.push_back({dev.luid, dev.dedicatedBytes});
  for (const auto& dev : inventory.drm) adapters_.push_back({dev.luid, dev.dedicatedBytes});
  coInited_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
#endif
}

GpuReader::~GpuReader() {
#if defined(AI_Z_PLATFORM_WINDOWS)
  if (coInited_) CoUninitialize();
#endif
}

bool GpuReader::matches(const GpuInventory& inventory) const {
  return inventory_.nvml == inventory.nvml &&
      std::equal(inventory_.drm.begin(), inventory_.drm.end(), inventory.drm.begin(), inventory.drm.end(),
                 [](const auto& a, const auto& b) {
                   return a.pciSlotName == b.pciSlotName && a.drmCard == b.drmCard && a.luid == b.luid &&
                          a.vendor == b.vendor && a.driver == b.driver && a.name == b.name &&
                          a.dedicatedBytes == b.dedicatedBytes;
                 });
}

std::optional<GpuTelemetry> GpuReader::read(unsigned int index) {
#if defined(AI_Z_PLATFORM_WINDOWS)
  return read(index, readWindowsAdapterCounters());
#else
  return readSensors(index);
#endif
}

#if defined(AI_Z_PLATFORM_WINDOWS)
std::optional<GpuTelemetry> GpuReader::read(unsigned index, const WindowsAdapterMap& counters) {
  if (index >= adapters_.size()) return {};
  auto gpu = readSensors(index);
  const auto& adapter = adapters_[index];
  if (!adapter.luid) return gpu;
  if (!gpu) {
    if (!adapter.dedicatedBytes && !counters.contains(*adapter.luid)) return {};
    gpu.emplace();
  }
  applyAdapterCounters(*gpu, adapter, counters);
  if (gpu->source.empty()) gpu->source = "dxgi";
  return gpu;
}
#endif

std::optional<GpuTelemetry> GpuReader::readSensors(unsigned index) {
  if (index < inventory_.nvmlCount()) {
#if defined(AI_Z_PLATFORM_LINUX)
    return readNvmlStream(nvmlClient_, index, options_.counters, options_.pcieTraffic,
                          !options_.oneShot && options_.smActivity);
#else
    auto gpu = readNvmlGpuTelemetry(index, options_.counters, options_.pcieTraffic);
    if (!options_.oneShot && options_.smActivity && gpu) {
      auto& counter = smCounters_[index];
      if (!counter) counter = makeNvmlSmSampler(index);
      if (*counter) gpu->smActivePct = (*counter)();
    }
    return gpu;
#endif
  }

  const auto local = index - inventory_.nvmlCount();
  const IntelReadOptions intelOptions{.pcieTraffic = options_.pcieTraffic,
                                     .engines = options_.smActivity || options_.intelBandwidth,
                                     .bandwidth = options_.intelBandwidth, .ras = options_.intelRas,
                                     .eu = options_.intelEu};
#if defined(AI_Z_PLATFORM_LINUX)
  if (local >= inventory_.drm.size()) return std::nullopt;
  const auto& device = inventory_.drm[local];
  const bool amd = device.vendor == GpuVendor::Amd || device.driver == "amdgpu";
  const bool intel = device.vendor == GpuVendor::Intel || device.driver == "i915" || device.driver == "xe";
  std::optional<LinuxGpuTelemetry> reading;
  if (options_.oneShot) reading = readLinuxGpuTelemetry(inventory_.drm, local);
  else if (amd) reading = sampleAmdGpu(device, &amdPcie_[local], options_.pcieTraffic);
  else if (intel) reading = sampleIntelGpu(device, &intel_[local], intelOptions);
  else reading = readLinuxGpuTelemetry(inventory_.drm, local);
  std::optional<GpuTelemetry> gpu;
  if (reading) {
    auto& t = gpu.emplace();
    t.memUtilPct = reading->memActivityPct;
    t.watts = reading->watts;
    t.source = std::move(reading->source);
    t.name = std::move(reading->name);
    static_cast<GpuSensors&>(t) = std::move(*reading);
  }
  return gpu;
#elif defined(AI_Z_PLATFORM_WINDOWS)
  if (local >= inventory_.drm.size() || !inventory_.drm[local].luid) return std::nullopt;
  return readWindowsGpuTelemetry(*inventory_.drm[local].luid, inventory_.drm[local].pciSlotName,
                                 options_.oneShot ? nullptr : &intel_[local], intelOptions);
#endif
}

}  // namespace aiz::metrics
