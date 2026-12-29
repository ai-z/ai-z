#pragma once

#include "ncurses_sampler.h"
#include "../metrics/process_usage.h"

#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/disk_bandwidth.h>
#include <aiz/metrics/network_bandwidth.h>
#include <aiz/tui/tui_core.h>

namespace aiz {

struct ProcessRequest {
  bool showProcesses = false;
  bool gpuTable = false;
  int cpuRows = 0;
  int ramRows = 0;
  std::set<ProcessLifetime> memoryServers{};
  bool gpu() const { return showProcesses || gpuTable || !memoryServers.empty(); }
  bool any() const { return gpu() || cpuRows || ramRows; }
};

struct HostPoll {
  TelemetrySnapshot latest;
  std::vector<CpuProcessInfo> cpuProcesses, ramProcesses;
  std::vector<ProcessEntry> processRows;
  std::map<ProcessLifetime, ServerMemoryUsage> serverMemory;

  void selectProcesses(std::vector<metrics::UserProcess> processes, const ProcessRequest& request);
};

class HostSampler {
public:
  explicit HostSampler(const GpuInventory& inventory) : processes_(inventory) {}
  HostPoll sample(const ProcessRequest& request);

private:
  CpuUsageCollector cpu_;
  CpuCoreUsageCollector cores_;
  DiskBandwidthCollector disk_;
  NetworkBandwidthCollector net_{NetworkBandwidthMode::Rx};
  metrics::UserProcessSampler processes_;
};

void publishHost(TuiState& state, const Config& cfg, const ProcessRequest& request, HostPoll poll);
void publishGpu(TuiState& state, const Config& cfg, ncurses::GpuPoll poll,
                std::chrono::milliseconds interval = ncurses::GpuTelemetrySampler::interval);
void expireGpu(TuiState& state, SampleClock::time_point now);

}  // namespace aiz
