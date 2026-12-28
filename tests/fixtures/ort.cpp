// A tiny ORT table for deterministic loader and cleanup tests.
#include <onnxruntime_c_api.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>

struct OrtEnv {};
struct OrtSessionOptions {};
struct OrtStatus {};

namespace {
std::atomic<int> firstUses, outstanding;
struct stat descriptor {};
OrtEnv env;
OrtSessionOptions options;
OrtStatus error;
char intel[] = "OpenVINOExecutionProvider", amd[] = "VitisAIExecutionProvider";
char* providers[]{intel, amd};

const OrtApi* getApi(uint32_t version) noexcept {
  if (version != 18) return nullptr;
  ++firstUses;
  static const OrtApi api = [] {
    OrtApi t{};
    t.GetAvailableProviders = [](char*** list, int* count) noexcept -> OrtStatus* {
      *list = providers;
      *count = 2;
      ++outstanding;
      return nullptr;
    };
    t.ReleaseAvailableProviders = [](char**, int) noexcept -> OrtStatus* {
      --outstanding;
      return nullptr;
    };
    t.CreateEnvWithCustomLogger = [](OrtLoggingFunction, void*, OrtLoggingLevel, const char*, OrtEnv** out)
        noexcept -> OrtStatus* {
      *out = &env;
      ++outstanding;
      return nullptr;
    };
    t.ReleaseEnv = [](OrtEnv*) { --outstanding; };
    t.CreateSessionOptions = [](OrtSessionOptions** out) noexcept -> OrtStatus* {
      *out = &options;
      ++outstanding;
      return nullptr;
    };
    t.ReleaseSessionOptions = [](OrtSessionOptions*) { --outstanding; };
    t.SetSessionGraphOptimizationLevel = [](OrtSessionOptions*, GraphOptimizationLevel) noexcept {
      ++outstanding;
      return &error;
    };
    t.GetErrorMessage = [](const OrtStatus*) noexcept { return "fixture session error"; };
    t.ReleaseStatus = [](OrtStatus*) { --outstanding; };
    return t;
  }();
  return &api;
}
}  // namespace

extern "C" const OrtApiBase* OrtGetApiBase() noexcept {
  static const OrtApiBase base{getApi, nullptr};
  fstat(STDERR_FILENO, &descriptor);
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  return &base;
}

extern "C" bool aizOrtCheck() {
  struct stat current {};
  return firstUses == 1 && outstanding == 0 && fstat(STDERR_FILENO, &current) == 0 &&
         current.st_dev == descriptor.st_dev && current.st_ino == descriptor.st_ino;
}
