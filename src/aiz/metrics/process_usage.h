#pragma once

#include "amd_process.h"
#include "gpu_inventory.h"
#include <span>

namespace aiz::metrics {

struct ProcessGpuUsage {
  unsigned index;
  std::optional<double> utilPct, vramUsedGiB, gttUsedGiB;
};

struct UserProcess {
  CpuProcessInfo cpu;
  std::vector<ProcessGpuUsage> gpus;
};

std::vector<UserProcess> joinProcesses(std::vector<CpuProcessInfo> processes,
                                       std::span<const AmdProcessInfo> amd,
                                       std::span<const NvmlProcessInfo> nvidia);

// One CPU scan and one set of counter baselines, before any UI or Python
// limits. Dropping out of a top-N table must not reset a client's usage.
class UserProcessSampler {
public:
  explicit UserProcessSampler(const GpuInventory& inventory = detectGpus())
      : amd_(inventory.drm, inventory.nvmlCount()), nvidia_(inventory.nvmlCount() > 0) {}
  std::vector<UserProcess> sample(bool withGpu = true);
  void resetGpu() { amd_.reset(); }

private:
  ProcessSampler cpu_;
  AmdProcessSampler amd_;
  bool nvidia_;
};

}  // namespace aiz::metrics
