#pragma once

#include "../tui/ncurses_telemetry.h"
#include "nvidia_gpm.h"
#if defined(AI_Z_PLATFORM_LINUX)
#include "amd_pcie.h"
#endif

#include <aiz/metrics/linux_gpu_sysfs.h>

#include <optional>
#include <string>
#include <vector>

namespace aiz::ncurses {

struct GpuReadOptions {
  bool smActivity = true;
  bool pcieTraffic = true;
  bool intelBandwidth = true;
  bool intelRas = true;
  bool intelEu = true;
  nvml::CounterSelection counters{};
};

// One polling session per thread. Keep each adapter's counter baselines across
// reads, whether the caller is the dashboard worker or the dmon command.
class GpuReader {
public:
  GpuReader(unsigned int nvmlCount, const std::vector<LinuxGpuDevice>& devices, GpuReadOptions options = {});
  ~GpuReader();
  GpuReader(const GpuReader&) = delete;
  GpuReader& operator=(const GpuReader&) = delete;

  std::optional<GpuTelemetry> read(unsigned int index);

private:
  const std::vector<LinuxGpuDevice>& devices_;
  GpuReadOptions options_;
  std::vector<std::optional<NvmlSmSampler>> smCounters_;
  std::vector<IntelGpuSampler> intel_;
#if defined(AI_Z_PLATFORM_LINUX)
  std::vector<AmdPcieSampler> amdPcie_;
#elif defined(AI_Z_PLATFORM_WINDOWS)
  bool coInited_ = false;
#endif
};

}  // namespace aiz::ncurses
