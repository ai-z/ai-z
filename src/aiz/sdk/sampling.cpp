// SPDX-License-Identifier: MIT
#include <aiz/sdk/sampling.h>

#include <aiz/metrics/disk_bandwidth.h>
#include <aiz/metrics/network_bandwidth.h>
#include "../metrics/gpu_reader.h"
#if defined(AI_Z_PLATFORM_LINUX)
#include "../metrics/process_usage.h"
#endif

#include <mutex>
#include <stdexcept>
#include <thread>

namespace aiz {
namespace {

std::optional<double> value(const std::optional<Sample>& reading) {
  if (!reading) return {};
  return reading->value;
}

std::chrono::steady_clock::duration checkedInterval(std::chrono::duration<double> interval,
                                                     std::optional<std::int64_t> count) {
  using Duration = std::chrono::steady_clock::duration;
  if (!std::isfinite(interval.count()) || interval.count() <= 0 || interval >= Duration::max())
    throw std::invalid_argument("interval must be a representable positive duration");
  if (count && *count <= 0) throw std::invalid_argument("count must be positive");
  return std::chrono::ceil<Duration>(interval);
}

}  // namespace

std::optional<double> sampleCpu() {
  thread_local CpuUsageCollector collector;
  return value(collector.sample());
}

std::optional<double> sampleCpuMaxCore() {
  thread_local CpuMaxCoreUsageCollector collector;
  return value(collector.sample());
}

std::vector<CpuCoreUsage> sampleCpuCores() {
  thread_local CpuCoreUsageCollector collector;
  return collector.sample();
}

std::vector<double> sampleCpuTemperatures() { return metrics::readCpuTemperatures(); }

std::optional<double> sampleDiskRead() {
  thread_local DiskBandwidthCollector collector(DiskBandwidthMode::Read);
  return value(collector.sample());
}

std::optional<double> sampleDiskWrite() {
  thread_local DiskBandwidthCollector collector(DiskBandwidthMode::Write);
  return value(collector.sample());
}

std::optional<double> sampleNetworkRx() {
  thread_local NetworkBandwidthCollector collector(NetworkBandwidthMode::Rx);
  return value(collector.sample());
}

std::optional<double> sampleNetworkTx() {
  thread_local NetworkBandwidthCollector collector(NetworkBandwidthMode::Tx);
  return value(collector.sample());
}

IoRates sampleIo() {
  thread_local DiskBandwidthCollector disk;
  thread_local NetworkBandwidthCollector network(NetworkBandwidthMode::Rx);
  const auto io = disk.sampleBoth();
  const auto net = network.sampleBoth();
  return {value(io.input), value(io.output), value(net.input), value(net.output)};
}

struct GpuSampler::Impl {
  metrics::GpuSamplingSession session;
  std::mutex mutex;
};

GpuSampler::GpuSampler() : impl_(std::make_unique<Impl>()) {}
GpuSampler::~GpuSampler() = default;
std::vector<GpuTelemetry> GpuSampler::sample() {
  std::lock_guard lock(impl_->mutex);
  return impl_->session.sample();
}

void Metrics::prime() const {
  sampleCpu();
  sampleCpuMaxCore();
  sampleIo();
  if (sampler_) sampler_->sample();
}

MetricsSample Metrics::sample() const {
  return {sampleIo(), sampleCpu(), sampleCpuMaxCore(), readRamUsage(),
          sampler_ ? sampler_->sample() : sampleAllGpuTelemetry()};
}

DmonStream::DmonStream(std::chrono::duration<double> interval, std::optional<std::int64_t> count)
    : interval_(checkedInterval(interval, count)), remaining_(count) {}

std::optional<std::vector<GpuTelemetry>> DmonStream::next() {
  if (remaining_ == 0) return {};
  using Clock = std::chrono::steady_clock;
  auto now = Clock::now();
  if (deadline_) {
    const auto target = *deadline_ > Clock::time_point::max() - interval_
                            ? Clock::time_point::max() : *deadline_ + interval_;
    if (target > now) std::this_thread::sleep_until(target);
    now = std::max(now, target);
  }
  deadline_ = now;
  auto rows = sampler_.sample();
  if (remaining_) --*remaining_;
  return rows;
}

#if defined(AI_Z_PLATFORM_LINUX)
struct UserProcessSampler::Impl {
  metrics::UserProcessSampler session;
  std::mutex mutex;
};
UserProcessSampler::UserProcessSampler() : impl_(std::make_unique<Impl>()) {}
UserProcessSampler::~UserProcessSampler() = default;
std::vector<UserProcess> UserProcessSampler::sample(std::optional<std::size_t> limit) {
  std::lock_guard lock(impl_->mutex);
  auto rows = impl_->session.sample();
  if (limit && rows.size() > *limit) rows.resize(*limit);
  return rows;
}
#endif

}  // namespace aiz
