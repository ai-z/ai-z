#include <aiz/dyn/onnxruntime.h>
#include <aiz/platform/dynlib.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
#include <onnxruntime_c_api.h>
#if defined(AI_Z_PLATFORM_LINUX)
#include "../platform/linux/subprocess.h"
#endif
#endif

namespace aiz::dyn::onnxruntime {
namespace {

struct Runtime {
  std::unique_ptr<platform::DynamicLibrary> handle;
  const OrtApi* api = nullptr;
  bool cuda = false;
  std::string error;
};

#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
std::unique_ptr<platform::DynamicLibrary> findLibrary(std::string& error) {
  std::vector<const char*> paths;
  if (const auto* path = std::getenv("AI_Z_ONNXRUNTIME_PATH"); path && *path) paths.push_back(path);
  paths.push_back(platform::onnxruntimeLibraryName());
#if defined(AI_Z_PLATFORM_LINUX)
  paths.insert(paths.end(), {"libonnxruntime.so.1", "libonnxruntime.so.1.18",
                            "/usr/lib/libonnxruntime.so", "/usr/lib/x86_64-linux-gnu/libonnxruntime.so",
                            "/usr/local/lib/libonnxruntime.so", "/opt/onnxruntime/lib/libonnxruntime.so"});
#endif
  if (auto library = platform::loadLibrary(paths, &error)) return library;
#if defined(AI_Z_PLATFORM_LINUX)
  // Only ask Python as a last resort. Locate versioned wheels without
  // importing the runtime or loading any of its execution providers.
  auto path = platform::commandOutput({"python3", "-c", R"(
import importlib.util, pathlib
spec = importlib.util.find_spec("onnxruntime")
if spec and spec.origin:
    capi = pathlib.Path(spec.origin).parent / "capi"
    print(next(iter(sorted(capi.glob("libonnxruntime.so*"))), ""))
)"});
  if (path && !path->empty()) {
    if (path->back() == '\n') path->pop_back();
    if (!path->empty() && path->front() == '/' && path->find('\n') == std::string::npos)
      return platform::loadLibrary({path->c_str()}, &error);
  }
#endif
  return nullptr;
}
#endif

Runtime load() {
  Runtime runtime;
#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
  auto library = findLibrary(runtime.error);
  if (!library) return runtime;
  decltype(&OrtGetApiBase) getBase = nullptr;
  if (!library->loadRequired("OrtGetApiBase", getBase, runtime.error)) return runtime;
  const auto* base = getBase();
  // Every operation we use is in v18. Asking once also avoids probing
  // unsupported newer versions, which some runtimes log directly to stderr.
  if (!base || !base->GetApi || !(runtime.api = base->GetApi(18))) {
    runtime.error = "ONNX Runtime API v18 is unavailable";
    return runtime;
  }
  runtime.cuda = library->getSymbol("OrtSessionOptionsAppendExecutionProvider_CUDA") != nullptr;
  runtime.handle = std::move(library);
  runtime.error.clear();
#else
  runtime.error = "AI-Z was built without ONNX Runtime C API support";
#endif
  return runtime;
}

const Runtime& get(std::string* error) {
  // Publish the whole result, including failures, once per process.
  static const Runtime runtime = load();
  if (error) *error = runtime.error;
  return runtime;
}

}  // namespace

const OrtApi* api(std::string* err) { return get(err).api; }
bool hasCudaProvider(std::string* err) { return get(err).cuda; }

}  // namespace aiz::dyn::onnxruntime
