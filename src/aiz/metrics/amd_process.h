#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>
#include <aiz/metrics/process_list.h>

#include <chrono>
#include <filesystem>
#include <map>
#include <tuple>

namespace aiz {

struct AmdProcessInfo {
  int pid;
  unsigned int gpuIndex;
  std::optional<double> gpuUtilPct;
  std::optional<double> vramGiB;
  std::optional<double> gttGiB;
};

// The caller supplies the current user's process list. File descriptors for a
// single DRM client can be duplicated, so sample each client once per PID.
class AmdProcessSampler {
public:
  using Clock = std::chrono::steady_clock;
  AmdProcessSampler(const std::vector<LinuxGpuDevice>& devices, unsigned int firstIndex);
  void reset() { previous_.clear(); }
  std::vector<AmdProcessInfo> sample(const std::vector<CpuProcessInfo>& processes,
                                     Clock::time_point now = Clock::now(),
                                     const std::filesystem::path& proc = "/proc");

private:
  std::map<std::string, unsigned int> adapters_;
  using Key = std::tuple<int, std::uint64_t, unsigned int, std::uint64_t>;
  struct Counters {
    std::optional<std::uint64_t> gfx, compute;
  };
  Clock::time_point previousTime_{};
  std::map<Key, Counters> previous_;
};

}  // namespace aiz
