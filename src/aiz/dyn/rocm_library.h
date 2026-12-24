#pragma once

#include <aiz/platform/dynlib.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace aiz::dyn {

// ROCm installations are not always registered with ldconfig. Only accept
// absolute prefixes so launching AI-Z in a different directory is safe.
inline std::unique_ptr<platform::DynamicLibrary> loadRocmLibrary(const std::string& name) {
  if (const char* root = std::getenv("ROCM_PATH"); root && *root == '/') {
    const auto path = std::string(root) + "/lib/" + name;
    if (auto lib = platform::loadLibrary({path.c_str()})) return lib;
  }
  const auto path = "/opt/rocm/lib/" + name;
  if (name.find('/') != std::string::npos) return platform::loadLibrary({path.c_str()});
  return platform::loadLibrary({name.c_str(), path.c_str()});
}

// HIP, HIPRTC and the management tools have their own version numbers.
// Only use ROCm distribution metadata from the requested installation.
inline std::string rocmVersionAt(const std::filesystem::path& libDir) {
  if (!libDir.is_absolute()) return {};
  for (const char* file : {".info/version", "core/.info/version"}) {
    std::ifstream in(libDir.parent_path() / file);
    std::string value;
    if (!(in >> value)) continue;
    const auto release = value.substr(0, value.find_first_of("-+"));
    if (release.find_first_not_of("0123456789.") == std::string::npos &&
        release.find('.') != std::string::npos && release.front() != '.' &&
        release.back() != '.' && release.find("..") == std::string::npos) return release;
  }
  const auto path = (libDir / "librocm-core.so.1").string();
  auto core = platform::loadLibrary({path.c_str()});
  int (*version)(unsigned*, unsigned*, unsigned*) = nullptr;
  unsigned major = 0, minor = 0, patch = 0;
  if (core && core->loadSymbol("getROCmVersion", version) && version(&major, &minor, &patch) == 0 && major)
    return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
  return {};
}

}  // namespace aiz::dyn
