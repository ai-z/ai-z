#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aiz::hw {

// NVML queries run in a timeout-protected child on Linux. Keep this payload
// trivially copyable. An empty string or zero means the spec was not reported.
struct NvidiaSpecs {
  char name[128]{};
  char pci[32]{};
  char vbios[96]{};
  std::uint64_t memoryBytes = 0;
  unsigned architecture = 0, cores = 0, sms = 0, major = 0, minor = 0;
  unsigned busBits = 0, l2Bytes = 0;
  unsigned graphicsMaxMHz = 0, memoryMaxMHz = 0, transferMaxMTs = 0;
  unsigned powerLimitMw = 0, minPowerMw = 0, maxPowerMw = 0;
  unsigned linkGen = 0, linkWidth = 0, maxLinkGen = 0, maxLinkWidth = 0;
};

unsigned maxTransferRateMTs(std::string_view performanceModes);
std::optional<NvidiaSpecs> readNvmlSpecs(unsigned index);
void appendNvidiaSpecs(std::vector<std::string>& lines, unsigned index, const NvidiaSpecs& specs);
std::vector<std::string> probeNvidiaGpus(unsigned count);

}  // namespace aiz::hw
