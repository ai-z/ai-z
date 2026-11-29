#pragma once

#include "ncurses_telemetry.h"

#include <aiz/metrics/linux_gpu_sysfs.h>

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace aiz::ncurses {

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
