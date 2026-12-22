#include "../clipboard.h"

#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace aiz::platform {
namespace {

// Keep prompt text out of the shell and process arguments. Fill the pipe
// before spawning so an unavailable helper cannot trigger SIGPIPE.
bool copyWith(std::string_view text, const char* helper, const char* opt = nullptr, const char* arg = nullptr) {
  int input[2];
  if (text.size() > PIPE_BUF || pipe2(input, O_CLOEXEC)) return false;
  const auto written = write(input[1], text.data(), text.size());
  close(input[1]);
  posix_spawn_file_actions_t actions;
  if (written != static_cast<ssize_t>(text.size()) || posix_spawn_file_actions_init(&actions)) {
    close(input[0]);
    return false;
  }
  char* args[] = {const_cast<char*>(helper), const_cast<char*>(opt), const_cast<char*>(arg), nullptr};
  pid_t pid;
  const bool started = !posix_spawn_file_actions_adddup2(&actions, input[0], STDIN_FILENO) &&
      !posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0) &&
      !posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO) &&
      !posix_spawnp(&pid, helper, &actions, nullptr, args, environ);
  posix_spawn_file_actions_destroy(&actions);
  close(input[0]);
  if (!started) return false;

  // Clipboard helpers normally detach once they own the selection.
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
  int status = 0;
  while (std::chrono::steady_clock::now() < deadline) {
    const auto result = waitpid(pid, &status, WNOHANG);
    if (result == pid) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (result < 0 && errno != EINTR) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  kill(pid, SIGKILL);
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  return false;
}

std::string base64(std::string_view text) {
  constexpr char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string result;
  unsigned int buffer = 0;
  int bits = 0;
  for (const unsigned char byte : text) {
    buffer = (buffer << 8) | byte;
    bits += 8;
    while (bits >= 6) {
      bits -= 6;
      result += digits[(buffer >> bits) & 63];
    }
  }
  if (bits) result += digits[(buffer << (6 - bits)) & 63];
  while (result.size() % 4) result += '=';
  return result;
}

}  // namespace

CopyResult copyToClipboard(std::string_view text) {
  if (std::getenv("WAYLAND_DISPLAY") && copyWith(text, "wl-copy")) return CopyResult::Copied;
  if (std::getenv("DISPLAY") && (copyWith(text, "xclip", "-selection", "clipboard") ||
                                 copyWith(text, "xsel", "--clipboard", "--input"))) return CopyResult::Copied;

  // OSC 52 also works over SSH. Terminals may block it without acknowledging the request.
  if (isatty(STDOUT_FILENO) && std::printf("\033]52;c;%s\a", base64(text).c_str()) > 0 &&
      std::fflush(stdout) == 0) return CopyResult::TerminalRequest;
  return CopyResult::Unavailable;
}

}  // namespace aiz::platform
