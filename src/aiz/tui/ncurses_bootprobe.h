#pragma once

#include <aiz/hw/hardware_info.h>

#include <atomic>
#include <functional>
#include <thread>
#include <vector>

namespace aiz::ncurses {

// One producer and one UI consumer. Publishing ready makes all the collected
// fields visible, so the UI never waits on a running hardware query.
class BootHardwareProbe {
public:
  void start(std::function<void()> notify);
  bool tryConsume(HardwareInfo& hw, std::vector<std::string>& lines);

private:
  std::atomic<bool> ready_{false};
  HardwareInfo hw_;
  std::vector<std::string> lines_;
  std::jthread thread_;
};

}  // namespace aiz::ncurses
