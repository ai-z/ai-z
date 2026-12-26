#pragma once

#include "ncurses_telemetry.h"
#include "../metrics/nvidia_gpm.h"
#if defined(AI_Z_PLATFORM_LINUX)
#include "../metrics/amd_pcie.h"
#endif

#include <aiz/metrics/linux_gpu_sysfs.h>

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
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

struct GpuPcieThroughput {
  double rxMBps = 0.0;
  double txMBps = 0.0;
  std::string source;
};

class GpuTelemetrySampler {
public:
  GpuTelemetrySampler(unsigned int gpuCount, unsigned int nvmlCount, std::vector<LinuxGpuDevice> linuxGpus);
  ~GpuTelemetrySampler();

  GpuTelemetrySampler(const GpuTelemetrySampler&) = delete;
  GpuTelemetrySampler& operator=(const GpuTelemetrySampler&) = delete;

  void start();
  void stop();

  void snapshot(std::vector<std::optional<GpuTelemetry>>& outGpu,
                std::optional<GpuPcieThroughput>& outPcie) const;

  static bool isPcieThroughputSupported();

private:
  void run();

  unsigned int gpuCount_ = 0;
  unsigned int nvmlCount_ = 0;
  std::vector<LinuxGpuDevice> linuxGpus_;

  mutable std::mutex mu_;
  std::vector<std::optional<GpuTelemetry>> cachedGpu_;
  std::optional<GpuPcieThroughput> cachedPcie_;

  std::atomic<bool> stop_{false};
  std::thread thread_;
};

}  // namespace aiz::ncurses
