#include "gpu_reader.h"

#if defined(AI_Z_PLATFORM_WINDOWS)
#include <objbase.h>
#endif

namespace aiz::metrics {

GpuReader::GpuReader(unsigned int nvmlCount, const std::vector<LinuxGpuDevice>& devices, GpuReadOptions options)
    : devices_(devices), options_(options), nvmlCount_(nvmlCount) {
  intel_.resize(devices.size());
#if defined(AI_Z_PLATFORM_LINUX)
  amdPcie_.resize(devices.size());
#elif defined(AI_Z_PLATFORM_WINDOWS)
  smCounters_.resize(nvmlCount);
  adapters_ = windowsNvmlAdapters(nvmlCount);
  for (const auto& dev : devices_) adapters_.push_back({dev.luid, dev.dedicatedBytes});
  coInited_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
#endif
}

GpuReader::~GpuReader() {
#if defined(AI_Z_PLATFORM_WINDOWS)
  if (coInited_) CoUninitialize();
#endif
}

bool GpuReader::matches(const GpuInventory& inventory) const {
  return nvmlCount_ == inventory.nvmlCount &&
      std::equal(devices_.begin(), devices_.end(), inventory.drm.begin(), inventory.drm.end(),
                 [](const auto& a, const auto& b) {
                   return a.pciSlotName == b.pciSlotName && a.drmCard == b.drmCard && a.luid == b.luid &&
                          a.vendor == b.vendor && a.driver == b.driver && a.name == b.name;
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
  if (index < nvmlCount_) {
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

  const auto local = index - static_cast<unsigned int>(nvmlCount_);
  const IntelReadOptions intelOptions{.pcieTraffic = options_.pcieTraffic,
                                     .engines = options_.smActivity || options_.intelBandwidth,
                                     .bandwidth = options_.intelBandwidth, .ras = options_.intelRas,
                                     .eu = options_.intelEu};
#if defined(AI_Z_PLATFORM_LINUX)
  if (local >= devices_.size()) return std::nullopt;
  const auto& device = devices_[local];
  const bool amd = device.vendor == GpuVendor::Amd || device.driver == "amdgpu";
  const bool intel = device.vendor == GpuVendor::Intel || device.driver == "i915" || device.driver == "xe";
  std::optional<LinuxGpuTelemetry> reading;
  if (options_.oneShot) reading = readLinuxGpuTelemetry(devices_, local);
  else if (amd) reading = sampleAmdGpu(device, &amdPcie_[local], options_.pcieTraffic);
  else if (intel) reading = sampleIntelGpu(device, &intel_[local], intelOptions);
  else reading = readLinuxGpuTelemetry(devices_, local);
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
  if (local >= devices_.size() || !devices_[local].luid) return std::nullopt;
  return readWindowsGpuTelemetry(*devices_[local].luid, devices_[local].pciSlotName,
                                 options_.oneShot ? nullptr : &intel_[local], intelOptions);
#endif
}

}  // namespace aiz::metrics
