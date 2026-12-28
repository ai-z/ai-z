#pragma once

#include "metrics/gpu_inventory.h"
#include "metrics/telemetry_readings.h"

#include <chrono>
#include <functional>
#include <iosfwd>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aiz::dmon {

struct Options {
  std::vector<unsigned> ids;
  std::chrono::milliseconds delay{1000};
  unsigned count = 0;  // Continuous unless explicitly limited.
  std::string groups = "puc";
  bool date = false;
  bool time = false;
  bool csv = false;
  bool header = true;
  bool units = true;
  bool repeatHeader = false;
};

using ReadGpu = std::function<std::optional<metrics::GpuTelemetry>(unsigned)>;
using BeginPoll = std::function<ReadGpu()>;

std::string parse(std::span<const std::string_view> args, Options& options);
int monitor(const Options& options, const GpuInventory& inventory, const BeginPoll& beginPoll,
            std::ostream& out, std::ostream& error);
int run(int argc, char** argv);

}  // namespace aiz::dmon
