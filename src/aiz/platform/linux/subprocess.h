// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>
#include <sys/types.h>

namespace aiz::platform {

// Single owner, no fork-time user code. The parent has a nonblocking socket
// to the child's stdout (command) or a private duplex descriptor (probe).
class Subprocess {
public:
  using Clock = std::chrono::steady_clock;
  static constexpr int probeFd = 3;
  Subprocess() = default;
  Subprocess(const Subprocess&) = delete;
  Subprocess& operator=(const Subprocess&) = delete;
  ~Subprocess();

  bool start(std::vector<std::string> args, bool probe = false);
  bool running() const { return pid_ > 0; }
  bool send(const void* bytes, std::size_t size, Clock::time_point deadline);
  bool receive(void* bytes, std::size_t size, Clock::time_point deadline);
  void stop();

private:
  pid_t pid_ = -1;
  int socket_ = -1;
  bool probe_ = false;
  bool wait(Clock::time_point deadline);
  friend std::optional<std::string> commandOutput(std::vector<std::string>, std::chrono::milliseconds);
};

std::optional<std::string> commandOutput(std::vector<std::string> args,
                                         std::chrono::milliseconds timeout = std::chrono::milliseconds(700));

}  // namespace aiz::platform
