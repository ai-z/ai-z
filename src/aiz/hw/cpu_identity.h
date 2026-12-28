#pragma once

#include <string>

namespace aiz::hw {

// Lightweight metadata for callers that do not need a full hardware report.
struct CpuIdentity {
  std::string name;
  std::string logicalCores;
};

CpuIdentity cpuIdentity();

}  // namespace aiz::hw
