#pragma once

#include "../platform/windows/process_inventory.h"
#include <nlohmann/json.hpp>
#include <chrono>
#include <map>

class WindowsProcesses {
public:
  nlohmann::json sample();
private:
  std::map<uint32_t, aiz::platform::WindowsProcess> previous_;
  std::optional<uint64_t> systemTime_;
  std::chrono::steady_clock::time_point sampled_{};
};
