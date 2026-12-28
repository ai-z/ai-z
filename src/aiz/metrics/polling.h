#pragma once

#include <algorithm>
#include <chrono>

namespace aiz::metrics {

// Schedule from the last deadline, accounting for time spent sampling.
// After an overrun start the next poll now, without replaying missed polls.
inline std::chrono::steady_clock::time_point nextPoll(
    std::chrono::steady_clock::time_point previous, std::chrono::milliseconds interval,
    std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) {
  return std::max(previous + interval, now);
}

}  // namespace aiz::metrics
