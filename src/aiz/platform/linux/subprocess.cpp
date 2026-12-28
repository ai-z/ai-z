// SPDX-License-Identifier: MIT
#include "subprocess.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace aiz::platform {
namespace {
using namespace std::chrono_literals;
using Clock = Subprocess::Clock;

bool closeInheritedFiles(posix_spawn_file_actions_t& actions, int first) {
  // A manylinux wheel may run on a newer libc than the one it was built with.
  using CloseFrom = int (*)(posix_spawn_file_actions_t*, int);
  static const auto closeFrom = reinterpret_cast<CloseFrom>(
      dlsym(RTLD_DEFAULT, "posix_spawn_file_actions_addclosefrom_np"));
  if (closeFrom) return closeFrom(&actions, first) == 0;

  // Older libc has only individual close actions. Leave the parent's flags
  // untouched and skip files already marked close-on-exec.
  auto* files = opendir("/proc/self/fd");
  if (!files) return false;
  bool ok = true;
  while (ok) {
    errno = 0;
    const auto* entry = readdir(files);
    if (!entry) {
      ok = errno == 0;
      break;
    }
    const int fd = std::atoi(entry->d_name);
    if (fd >= first && fcntl(fd, F_GETFD) == 0)
      ok = posix_spawn_file_actions_addclose(&actions, fd) == 0;
  }
  closedir(files);
  return ok;
}

bool ready(int fd, short events, Clock::time_point deadline) {
  pollfd item{fd, events, 0};
  for (;;) {
    const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    if (remaining <= 0ms) return false;
    const int rc = poll(&item, 1, static_cast<int>(remaining.count()));
    if (rc >= 0 || errno != EINTR) return rc > 0;
  }
}

// A task stuck in uninterruptible kernel I/O may outlive SIGKILL. Reap on
// subsequent starts without ever blocking the caller in waitpid.
void reapLater(pid_t pid = -1) {
  static std::mutex mutex;
  static std::vector<pid_t> pending;
  std::lock_guard lock(mutex);
  if (pid > 0) pending.push_back(pid);
  std::erase_if(pending, [](pid_t child) {
    const auto rc = waitpid(child, nullptr, WNOHANG);
    return rc == child || (rc < 0 && errno == ECHILD);
  });
}

}  // namespace

Subprocess::~Subprocess() { stop(); }

bool Subprocess::start(std::vector<std::string> args, bool probe) {
  if (args.empty() || running()) return false;
  reapLater();
  std::vector<char*> argv;
  for (auto& arg : args) argv.push_back(arg.data());
  argv.push_back(nullptr);

  int pair[2];
  if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) return false;
  const int target = probe ? probeFd : STDOUT_FILENO;
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attrs;
  const bool haveActions = posix_spawn_file_actions_init(&actions) == 0;
  const bool haveAttrs = posix_spawnattr_init(&attrs) == 0;
  // Duplicate the socket first, including when a host has closed standard fds.
  bool ok = haveActions && haveAttrs &&
            posix_spawnattr_setflags(&attrs, POSIX_SPAWN_SETPGROUP) == 0 &&
            posix_spawnattr_setpgroup(&attrs, 0) == 0 &&
            posix_spawn_file_actions_adddup2(&actions, pair[1], target) == 0 &&
            posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0 &&
            posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0;
  if (ok && probe)
    ok = posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDOUT_FILENO) == 0;
  if (ok) ok = closeInheritedFiles(actions, probe ? probeFd + 1 : 3);
  pid_t pid = -1;
  if (ok) ok = posix_spawnp(&pid, argv[0], &actions, &attrs, argv.data(), environ) == 0;
  if (haveAttrs) posix_spawnattr_destroy(&attrs);
  if (haveActions) posix_spawn_file_actions_destroy(&actions);
  close(pair[1]);
  if (!ok) {
    close(pair[0]);
    return false;
  }
  socket_ = pair[0];
  pid_ = pid;
  probe_ = probe;
  return true;
}

bool Subprocess::send(const void* bytes, std::size_t size, Clock::time_point deadline) {
  auto* cursor = static_cast<const char*>(bytes);
  while (size && ready(socket_, POLLOUT, deadline)) {
    const auto n = ::send(socket_, cursor, size, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (n <= 0) return false;
    cursor += n;
    size -= n;
  }
  return size == 0;
}

bool Subprocess::receive(void* bytes, std::size_t size, Clock::time_point deadline) {
  auto* cursor = static_cast<char*>(bytes);
  while (size && ready(socket_, POLLIN, deadline)) {
    const auto n = recv(socket_, cursor, size, MSG_DONTWAIT);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (n <= 0) return false;
    cursor += n;
    size -= n;
  }
  return size == 0;
}

bool Subprocess::wait(Clock::time_point deadline) {
  for (;;) {
    int status{};
    const pid_t result = waitpid(pid_, &status, WNOHANG);
    if (result == pid_ || (result < 0 && errno == ECHILD)) {
      pid_ = -1;
      return result > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
    if (Clock::now() >= deadline || (result < 0 && errno != EINTR)) return false;
    std::this_thread::sleep_for(1ms);
  }
}

void Subprocess::stop() {
  if (socket_ >= 0) {
    close(socket_);
    socket_ = -1;
  }
  if (!running()) return;
  // Give probes time to release driver handles after EOF. Keep the leader
  // waitable until we stop any descendants that still hold the socket.
  const auto deadline = Clock::now() + (probe_ ? 10ms : 0ms);
  for (;;) {
    siginfo_t info{};
    if (waitid(P_PID, pid_, &info, WEXITED | WNOHANG | WNOWAIT) < 0) {
      if (errno == EINTR) continue;
      break;  // No longer our child. Its process group may have been reused.
    }
    if (info.si_pid || Clock::now() >= deadline) {
      kill(-pid_, SIGKILL);
      break;
    }
    std::this_thread::sleep_for(1ms);
  }
  wait(Clock::now() + 10ms);
  if (running()) {
    reapLater(pid_);
    pid_ = -1;
  }
}

std::optional<std::string> commandOutput(std::vector<std::string> args, std::chrono::milliseconds timeout) {
  const auto deadline = Clock::now() + timeout;
  Subprocess child;
  if (!child.start(std::move(args))) return {};
  std::string output;
  std::array<char, 4096> buffer;
  while (ready(child.socket_, POLLIN, deadline)) {
    const auto n = recv(child.socket_, buffer.data(), buffer.size(), MSG_DONTWAIT);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (n < 0) return {};
    if (!n) return child.wait(deadline) ? std::optional(std::move(output)) : std::nullopt;
    if (output.size() + n > 64 * 1024) return {};
    output.append(buffer.data(), n);
  }
  return {};
}

}  // namespace aiz::platform
