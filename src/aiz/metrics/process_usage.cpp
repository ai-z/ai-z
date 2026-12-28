#include "process_usage.h"

#include <limits>
#include <unordered_map>

namespace aiz::metrics {

std::vector<UserProcess> joinProcesses(std::vector<CpuProcessInfo> processes,
                                       std::span<const AmdProcessInfo> amd,
                                       std::span<const NvmlProcessInfo> nvidia) {
  std::vector<UserProcess> rows;
  rows.reserve(processes.size());
  std::unordered_map<int, std::size_t> byPid;
  for (auto& process : processes) {
    byPid.emplace(process.pid, rows.size());
    rows.push_back({std::move(process), {}});
  }
  for (const auto& gpu : amd) {
    if (auto it = byPid.find(gpu.pid); it != byPid.end())
      rows[it->second].gpus.push_back({gpu.gpuIndex, gpu.gpuUtilPct, gpu.vramGiB, gpu.gttGiB});
  }
  for (const auto& gpu : nvidia) {
    if (auto it = byPid.find(static_cast<int>(gpu.pid)); it != byPid.end()) {
      const auto vram = gpu.vramReported ? std::optional{gpu.vramUsedGiB} : std::nullopt;
      rows[it->second].gpus.push_back({gpu.gpuIndex, gpu.gpuUtilPct, vram, {}});
    }
  }
  return rows;
}

std::vector<UserProcess> UserProcessSampler::sample(bool withGpu) {
  auto processes = cpu_.sampleTop(std::numeric_limits<std::size_t>::max());
  if (!withGpu) {
    resetGpu();
    return joinProcesses(std::move(processes), {}, {});
  }
  const auto amd = amd_.sample(processes);
  const auto nvidia = nvidia_ ? readNvmlProcessInfo() : std::vector<NvmlProcessInfo>{};
  return joinProcesses(std::move(processes), amd, nvidia);
}

}  // namespace aiz::metrics
