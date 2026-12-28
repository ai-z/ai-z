#pragma once

#include "../metrics/gpu_reader.h"

#include <chrono>
#include <functional>
#include <thread>

namespace aiz::ncurses {

struct GpuPoll {
  std::uint64_t sequence = 0;
  std::chrono::steady_clock::time_point acquired;
  std::chrono::system_clock::time_point wallTime;
  std::vector<std::optional<metrics::GpuTelemetry>> devices;
};

// The worker delivers every completed poll once, independent of redraws.
// Its owner must outlive the callback and any state captured by it.
class GpuTelemetrySampler {
public:
  static constexpr auto interval = std::chrono::milliseconds(500);
  using Read = std::function<std::optional<metrics::GpuTelemetry>(unsigned)>;
  using Publish = std::function<void(GpuPoll)>;

  GpuTelemetrySampler(unsigned gpuCount, GpuInventory inventory, Read read = {});
  GpuTelemetrySampler(const GpuTelemetrySampler&) = delete;
  GpuTelemetrySampler& operator=(const GpuTelemetrySampler&) = delete;
  void start(Publish publish);
  void stop();

private:
  unsigned gpuCount_;
  GpuInventory inventory_;
  Read read_;
  std::uint64_t sequence_ = 0;
  std::jthread worker_;
};

}  // namespace aiz::ncurses
