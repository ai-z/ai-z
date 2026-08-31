#pragma once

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

}  // namespace aiz
