#pragma once

#include "telemetry_readings.h"
#include "gpu_inventory.h"
#if defined(AI_Z_PLATFORM_WINDOWS)
#include "windows_adapter.h"
#endif
#include <aiz/metrics/gpu_sampler.h>
#include "nvidia_gpm.h"
#if defined(AI_Z_PLATFORM_LINUX)
#include "amd_pcie.h"
#include "../platform/linux/metrics/driver_probe.h"
#endif

#include <aiz/metrics/linux_gpu_sysfs.h>

#include <optional>
#include <string>
#include <vector>

namespace aiz::metrics {

struct GpuReadOptions {
  bool smActivity = true;
  bool pcieTraffic = true;
  bool intelBandwidth = true;
  bool intelRas = true;
  bool intelEu = true;
  nvml::CounterSelection counters{};
  bool oneShot = false;
};

// One polling session per thread. Keep each adapter's counter baselines across
// reads, whether the caller is the dashboard worker or the dmon command.
class GpuReader {
public:
  explicit GpuReader(const GpuInventory& inventory, GpuReadOptions options = {});
  ~GpuReader();
  GpuReader(const GpuReader&) = delete;
  GpuReader& operator=(const GpuReader&) = delete;

  std::optional<GpuTelemetry> read(unsigned int index);
  // PDH advances all adapters' rate baselines together. Share that collection
  // across the selected devices, regardless of the order in which they appear.
  auto beginPoll() {
#if defined(AI_Z_PLATFORM_WINDOWS)
    return [this, counters = readWindowsAdapterCounters()](unsigned i) { return read(i, counters); };
#else
    return [this](unsigned i) { return read(i); };
#endif
  }
#if defined(AI_Z_PLATFORM_WINDOWS)
  const WindowsAdapter& adapter(unsigned index) const { return adapters_.at(index); }
  std::optional<GpuTelemetry> read(unsigned index, const WindowsAdapterMap& counters);
#endif
  bool matches(const GpuInventory& inventory) const;

private:
  std::optional<GpuTelemetry> readSensors(unsigned index);
  const GpuInventory inventory_;
  GpuReadOptions options_;
  std::vector<IntelGpuSampler> intel_;
#if defined(AI_Z_PLATFORM_LINUX)
  platform::probe::Client nvmlClient_;
  std::vector<AmdPcieSampler> amdPcie_;
#elif defined(AI_Z_PLATFORM_WINDOWS)
  std::vector<std::optional<NvmlSmSampler>> smCounters_;
  std::vector<WindowsAdapter> adapters_;
  bool coInited_ = false;
#endif
};

// Reuse inventory and per-device baselines across polls. Only identity and
// fallback source are cached. A lost sensor never repeats the previous value.
class GpuSamplingSession {
public:
  explicit GpuSamplingSession(const GpuInventory& inventory = detectGpus(), GpuReadOptions options = {});
  std::vector<aiz::GpuTelemetry> sample();
  bool matches(const GpuInventory& inventory) const;

private:
  GpuReader reader_;
  std::vector<aiz::GpuTelemetry> devices_;
};

}  // namespace aiz::metrics
