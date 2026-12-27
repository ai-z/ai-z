// SPDX-License-Identifier: MIT
#pragma once

#include <cerrno>
#include <chrono>
#include <poll.h>

namespace aiz::platform {

// Embedding applications can already have more than FD_SETSIZE open files.
// A signal must not restart the driver probe's entire timeout.
inline bool waitForProbePipe(int fd, std::chrono::steady_clock::time_point deadline) {
  using namespace std::chrono;
  pollfd pipe{fd, POLLIN, 0};
  for (;;) {
    const auto remaining = ceil<milliseconds>(deadline - steady_clock::now());
    const int timeout = remaining.count() > 0 ? static_cast<int>(remaining.count()) : 0;
    const int result = ::poll(&pipe, 1, timeout);
    if (result >= 0 || errno != EINTR || timeout == 0) return result > 0;
  }
}

}  // namespace aiz::platform
