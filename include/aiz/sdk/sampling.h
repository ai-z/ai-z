// SPDX-License-Identifier: MIT
#pragma once

#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/gpu_sampler.h>
#include <aiz/metrics/process_list.h>
#include <aiz/metrics/ram_usage.h>
#include <aiz/metrics/telemetry.h>

#include <chrono>
#include <memory>
#include <string_view>

namespace aiz {

// Rate baselines belong to the calling thread. Independent direction calls
// and paired I/O sampling each maintain their own baselines.
std::optional<double> sampleCpu();
std::optional<double> sampleCpuMaxCore();
std::vector<CpuCoreUsage> sampleCpuCores();
std::vector<double> sampleCpuTemperatures();
std::optional<double> sampleDiskRead();
std::optional<double> sampleDiskWrite();
std::optional<double> sampleNetworkRx();
std::optional<double> sampleNetworkTx();

struct IoRates {
  std::optional<double> diskReadMiBs, diskWriteMiBs, networkRxMiBs, networkTxMiBs;
};
IoRates sampleIo();

class GpuSampler {
public:
  GpuSampler();
  ~GpuSampler();
  std::vector<GpuTelemetry> sample();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

struct MetricsSample : IoRates {
  std::optional<double> cpuPct, cpuMaxCorePct;
  std::optional<RamUsage> ram;
  std::vector<GpuTelemetry> gpus;
};

class Metrics {
public:
  Metrics() = default;
  // The sampler must outlive this Metrics object.
  explicit Metrics(GpuSampler& sampler) : sampler_(&sampler) {}
  void prime() const;
  MetricsSample sample() const;

private:
  GpuSampler* sampler_ = nullptr;
};

// Pull one round at a time. The first next() samples immediately and
// subsequent deadlines include the time spent processing the previous round.
class DmonStream {
public:
  explicit DmonStream(std::chrono::duration<double> interval = std::chrono::seconds{1},
                      std::optional<std::int64_t> count = {});
  std::optional<std::vector<GpuTelemetry>> next();

private:
  std::chrono::steady_clock::duration interval_;
  std::optional<std::int64_t> remaining_;
  std::optional<std::chrono::steady_clock::time_point> deadline_;
  GpuSampler sampler_;
};

#if defined(AI_Z_PLATFORM_LINUX)
class UserProcessSampler {
public:
  UserProcessSampler();
  ~UserProcessSampler();
  std::vector<UserProcess> sample(std::optional<std::size_t> limit = {});

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
#endif

class InferenceSampler {
public:
  InferenceSampler();
  ~InferenceSampler();
  // Use one instance per server. Replay timestamps are seconds and must increase.
  std::optional<InferenceTelemetry> sample(std::string_view metrics = {}, std::string_view slots = {},
                                           std::optional<double> timestamp = {});

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace aiz
