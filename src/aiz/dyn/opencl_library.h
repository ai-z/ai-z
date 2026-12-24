#pragma once

#include <aiz/platform/dynlib.h>

#if defined(AI_Z_PLATFORM_LINUX)
#include "rocm_library.h"
#endif

namespace aiz::dyn {

// Hardware reporting and benchmarks must query the same OpenCL provider.
// Keep it loaded for the lifetime of cached platform and device handles.
inline const auto& openClLibrary() {
  static const auto library = [] {
#if defined(AI_Z_PLATFORM_LINUX)
    auto loader = platform::loadLibrary({platform::openclLibraryName(), "libOpenCL.so"});
    // A standalone ROCm install can ship the AMD provider without registering
    // its ICD. Prefer registered platforms and respect explicit ICD selection.
    if (std::getenv("OCL_ICD_VENDORS") || std::getenv("OCL_ICD_FILENAMES") ||
        std::getenv("OPENCL_VENDOR_PATH")) return loader;
    int (*platforms)(unsigned, void**, unsigned*) = nullptr;
    unsigned count = 0;
    if (loader && loader->loadSymbol("clGetPlatformIDs", platforms) &&
        platforms(0, nullptr, &count) == 0 && count) return loader;
    if (auto amd = loadRocmLibrary("opencl/libamdocl64.so")) return amd;
    if (auto amd = loadRocmLibrary("libamdocl64.so")) return amd;
    return loader;
#else
    return platform::loadLibrary({platform::openclLibraryName()});
#endif
  }();
  return library;
}

}  // namespace aiz::dyn
