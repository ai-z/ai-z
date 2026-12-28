// SPDX-License-Identifier: MIT
#include "driver_probe.h"

#include <cerrno>
#include <cstdlib>
#include <dlfcn.h>
#include <filesystem>
#include <sys/socket.h>

namespace aiz::platform::probe {
namespace {

struct Header {
  std::uint32_t protocol, size;
};
constexpr std::size_t maxReply = 16 * 1024 * 1024;

std::string helperPath() {
  namespace fs = std::filesystem;
  if (const char* path = std::getenv("AI_Z_PROBE_PATH"); path && *path == '/') return path;

  // A wheel carries the helper beside its extension. An executable may have
  // been invoked by relative path or through a symlink, so resolve the image.
  Dl_info info{};
  static const int marker = 0;
  std::error_code ec;
  fs::path path;
  if (dladdr(&marker, &info) && info.dli_fname) path = info.dli_fname;
  if (!path.is_absolute()) path = fs::read_symlink("/proc/self/exe", ec);
  if (ec || !path.is_absolute()) return {};
  const auto image = fs::canonical(path, ec);
  if (ec) return {};
  return (image.parent_path() / "ai-z-probe").string();
}

bool writeAll(const void* data, std::size_t size) {
  const auto* cursor = static_cast<const char*>(data);
  while (size) {
    const auto n = send(Subprocess::probeFd, cursor, size, MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    cursor += n;
    size -= n;
  }
  return true;
}

}  // namespace

std::vector<std::byte> Client::query(const Request& request) {
#if !defined(AI_Z_ENABLE_NVML)
  if (request.operation != Operation::RocmCount && request.operation != Operation::RocmDevice) return {};
#endif
  const auto deadline = Subprocess::Clock::now() + std::chrono::milliseconds(700);
  if (!child_.running()) {
    const auto path = helperPath();
    if (path.empty() || !child_.start({path, "--probe"}, true)) return {};
  }
  Header header{};
  if (child_.send(&request, sizeof(request), deadline) &&
      child_.receive(&header, sizeof(header), deadline) &&
      header.protocol == version && header.size <= maxReply) {
    std::vector<std::byte> data(header.size);
    if (child_.receive(data.data(), data.size(), deadline)) return data;
  }
  child_.stop();
  return {};
}

std::optional<std::string> Client::text(Request request) {
  auto data = query(request);
  if (data.empty()) return {};
  return std::string(reinterpret_cast<const char*>(data.data()), data.size());
}

bool reply(const void* data, std::size_t size) {
  if (size > maxReply) return false;
  const Header header{version, static_cast<std::uint32_t>(size)};
  return writeAll(&header, sizeof(header)) && writeAll(data, size);
}

}  // namespace aiz::platform::probe
