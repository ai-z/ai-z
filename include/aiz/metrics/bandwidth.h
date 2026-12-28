#pragma once

#include <aiz/metrics/collectors.h>
#include <aiz/metrics/units.h>
#include <aiz/platform/metrics/io.h>

#include <chrono>
#include <utility>

namespace aiz {

struct BandwidthSample {
  std::optional<Sample> input;
  std::optional<Sample> output;
};

namespace detail {

class BandwidthTracker {
public:
  using Clock = std::chrono::steady_clock;

  BandwidthSample update(platform::DeviceBytes current, const std::string& label,
                         Clock::time_point now = Clock::now()) {
    const double seconds = std::chrono::duration<double>(now - time_).count();
    auto previous = std::exchange(devices_, std::move(current));
    time_ = now;
    if (previous.empty() || seconds <= 0) return {};

    // Only compare devices present on both sides of the interval. A reset in
    // one direction invalidates that rate without discarding the other one.
    const auto rate = [&](auto field) -> std::optional<Sample> {
      double bytes = 0;
      bool matched = false;
      for (const auto& [id, value] : devices_) {
        const auto old = previous.find(id);
        if (old == previous.end()) continue;
        if (value.*field < old->second.*field) return {};
        bytes += static_cast<double>(value.*field - old->second.*field);
        matched = true;
      }
      if (!matched) return {};
      return Sample{bytes / units::bytesPerMiB / seconds, units::mebibytesPerSecond, label};
    };
    return {rate(&platform::IoBytes::input), rate(&platform::IoBytes::output)};
  }

private:
  platform::DeviceBytes devices_;
  Clock::time_point time_{};
};

}  // namespace detail
}  // namespace aiz
