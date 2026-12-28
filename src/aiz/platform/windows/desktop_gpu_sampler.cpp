#include "desktop_gpu_sampler.h"
#include "../../metrics/gpu_inventory.h"

#include <chrono>
#include <dxgi.h>

namespace aiz::platform {
namespace {
struct ReleaseFactory {
  void operator()(IDXGIFactory1* factory) const { factory->Release(); }
};
std::unique_ptr<IDXGIFactory1, ReleaseFactory> createFactory() {
  IDXGIFactory1* factory = nullptr;
  CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory));
  return std::unique_ptr<IDXGIFactory1, ReleaseFactory>(factory);
}
}  // namespace

struct DesktopGpuSampler::Session {
  // Observe before enumeration so a device change during discovery is caught on the next tick.
  std::unique_ptr<IDXGIFactory1, ReleaseFactory> factory = createFactory();
  std::chrono::steady_clock::time_point created = std::chrono::steady_clock::now();
  GpuInventory inventory = detectGpus();
  metrics::GpuReader reader{inventory};
  std::vector<DesktopGpuReading> devices;

  Session() {
    for (unsigned i = 0; i < inventory.size(); ++i) {
      auto& device = devices.emplace_back();
      const auto luid = reader.adapter(i).luid;
      if (const auto* adapter = inventory.device(i)) {
        device.name = adapter->name;
        if (!adapter->luid) device.id = "dxgi-index:" + std::to_string(i);
      } else {
        const auto& nvidia = inventory.nvml[i];
        device.name = nvidia.name.empty() ? "NVIDIA GPU" : nvidia.name;
        if (!luid) device.id = "nvml:" + (nvidia.pciSlotName.empty() ? std::to_string(i) : nvidia.pciSlotName);
      }
      if (luid) device.id = "dxgi:" + std::to_string(*luid);
    }
  }
  bool current() const {
    return factory ? factory->IsCurrent() != FALSE
                   : std::chrono::steady_clock::now() - created < std::chrono::seconds(5);
  }
};

DesktopGpuSampler::DesktopGpuSampler() = default;
DesktopGpuSampler::~DesktopGpuSampler() = default;

std::vector<DesktopGpuReading> DesktopGpuSampler::sample() {
  if (!session_ || !session_->current()) session_ = std::make_unique<Session>();
  const auto counters = metrics::readWindowsAdapterCounters();
  auto readings = session_->devices;
  for (unsigned i = 0; i < readings.size(); ++i) {
    readings[i].sensors = session_->reader.read(i, counters);
    if (const auto luid = session_->reader.adapter(i).luid) {
      if (const auto it = counters.find(*luid); it != counters.end()) readings[i].sharedGiB = it->second.sharedGiB;
    }
  }
  return readings;
}
}  // namespace aiz::platform
