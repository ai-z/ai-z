#include "atomic_file.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <string>

#if defined(AI_Z_PLATFORM_LINUX)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace aiz::platform {
namespace fs = std::filesystem;

bool writeFileAtomically(const fs::path& path, std::string_view data) {
  std::error_code ec;
  const auto dest = fs::is_symlink(fs::symlink_status(path, ec)) ? fs::canonical(path, ec) : path;
  if (ec && ec != std::errc::no_such_file_or_directory) return false;
  if (dest.empty()) return false;
  const auto existing = fs::status(dest, ec);
  if (existing.type() != fs::file_type::not_found && !fs::is_regular_file(existing)) return false;

  const auto seed = std::chrono::steady_clock::now().time_since_epoch().count();
  for (int i = 0; i < 32; ++i) {
    auto temp = dest;
    temp += ".tmp." + std::to_string(seed) + "." + std::to_string(i);
#if defined(AI_Z_PLATFORM_LINUX)
    const int fd = ::open(temp.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (fd < 0) {
      if (errno == EEXIST) continue;
      return false;
    }
    FILE* file = ::fdopen(fd, "wb");
    if (!file) {
      ::close(fd);
      fs::remove(temp, ec);
      return false;
    }
#else
    FILE* file = ::_wfopen(temp.c_str(), L"wbx");
    if (!file) {
      if (errno == EEXIST) continue;
      return false;
    }
#endif
    const bool written = std::fwrite(data.data(), 1, data.size(), file) == data.size();
    if (std::fclose(file) == 0 && written) {
      ec.clear();
#if defined(AI_Z_PLATFORM_LINUX)
      if (fs::exists(existing)) fs::permissions(temp, existing.permissions() & fs::perms::all, ec);
#endif
      if (!ec) fs::rename(temp, dest, ec);
      if (!ec) return true;
    }
    fs::remove(temp, ec);
    return false;
  }
  return false;
}

}  // namespace aiz::platform
