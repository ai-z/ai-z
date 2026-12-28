#pragma once

#include <cstdint>
#include <optional>

namespace aiz::platform {

struct CpuTimes {
  std::uint64_t idle = 0;
  std::uint64_t total = 0;

  std::optional<double> busySince(const CpuTimes& previous) const {
    if (total <= previous.total || idle < previous.idle) return {};
    const auto elapsed = total - previous.total;
    const auto resting = idle - previous.idle;
    if (resting > elapsed) return {};
    return 100.0 * static_cast<double>(elapsed - resting) / elapsed;
  }
};

std::optional<CpuTimes> readCpuTimes();

}  // namespace aiz::platform
