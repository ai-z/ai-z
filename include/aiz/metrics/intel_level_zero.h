#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace aiz {

struct IntelLevelZeroMemory {
  double usedGiB = 0.0;
  double totalGiB = 0.0;
};

// Reads device-local memory through the public Level Zero Sysman API.
// Returns nullopt when the loader, driver, device, or metric is unavailable.
std::optional<IntelLevelZeroMemory> readIntelLevelZeroMemoryForPci(const std::string& pciSlotName);

struct IntelLevelZeroPcieCounters {
  std::uint64_t rxBytes;
  std::uint64_t txBytes;
  std::uint64_t timestampUs;
};

struct IntelLevelZeroPcieReading {
  std::optional<IntelLevelZeroPcieCounters> counters;
  bool permissionDenied = false;
};

IntelLevelZeroPcieReading readIntelLevelZeroPcieForPci(const std::string& pciSlotName);

struct IntelLevelZeroPcieRate {
  double rxMBps;
  double txMBps;
};

// Keep a separate baseline per PCI device. Missing samples break the interval.
class IntelLevelZeroPcieRateSampler {
public:
  std::optional<IntelLevelZeroPcieRate> sample(std::optional<IntelLevelZeroPcieCounters> counters);

private:
  std::optional<IntelLevelZeroPcieCounters> previous_;
};

}  // namespace aiz
