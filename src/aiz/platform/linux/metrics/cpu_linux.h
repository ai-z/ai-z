#pragma once

#include <aiz/metrics/cpu_usage.h>
#include <aiz/platform/metrics/cpu.h>

#include <iosfwd>
#include <map>

namespace aiz::platform {

std::optional<CpuTimes> parseCpuTimes(std::istream& stat);

class ProcStatCoreSampler {
public:
  std::vector<CpuCoreUsage> sample(std::istream& stat);

private:
  std::map<unsigned int, CpuTimes> previous_;
};

}  // namespace aiz::platform
