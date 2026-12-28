#include "ncurses_bootprobe.h"

#include <utility>

namespace aiz::ncurses {

void BootHardwareProbe::start(std::function<void()> notify) {
  if (thread_.joinable()) return;
  thread_ = std::jthread([this, notify = std::move(notify)] {
    try {
      hw_ = HardwareInfo::probe();
      lines_ = hw_.toLines();
    } catch (...) {
      hw_ = {};
      lines_.clear();
    }
    ready_.store(true);
    notify();
  });
}

bool BootHardwareProbe::tryConsume(HardwareInfo& hw, std::vector<std::string>& lines) {
  if (!ready_.exchange(false)) return false;
  thread_.join();
  hw = std::move(hw_);
  lines = std::move(lines_);
  return true;
}

}  // namespace aiz::ncurses
