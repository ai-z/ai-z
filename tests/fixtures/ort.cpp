// A tiny ORT table for deterministic loader and cleanup tests.
#include <onnxruntime_c_api.h>
#include "ort_product.h"

#include <atomic>
#include <array>
#include <chrono>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>

struct OrtEnv {};
struct OrtSessionOptions {};
struct OrtStatus {};
struct OrtSession {};
struct OrtMemoryInfo {};
struct OrtValue { float* data; };
struct OrtTensorTypeAndShapeInfo {};

namespace {
std::atomic<int> firstUses, outstanding;
struct stat descriptor {};
OrtEnv env;
OrtSessionOptions options;
OrtStatus error;
OrtSession session;
OrtMemoryInfo memory;
OrtTensorTypeAndShapeInfo shape;
FixtureProduct productMode = FixtureProduct::SessionError;
int runs;
constexpr int size = 512;
std::array<float, size * size> product;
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
      if (productMode != FixtureProduct::SessionError) return static_cast<OrtStatus*>(nullptr);
      ++outstanding;
      return &error;
    };
    t.CreateSessionFromArray = [](const OrtEnv*, const void*, size_t, const OrtSessionOptions*, OrtSession** out)
        noexcept -> OrtStatus* { *out = &session; runs = 0; return nullptr; };
    t.ReleaseSession = [](OrtSession*) {};
    t.CreateCpuMemoryInfo = [](OrtAllocatorType, OrtMemType, OrtMemoryInfo** out) noexcept -> OrtStatus* {
      *out = &memory;
      return nullptr;
    };
    t.ReleaseMemoryInfo = [](OrtMemoryInfo*) {};
    t.CreateTensorWithDataAsOrtValue = [](const OrtMemoryInfo*, void* data, size_t, const int64_t*, size_t,
        ONNXTensorElementDataType, OrtValue** out) noexcept -> OrtStatus* {
      *out = new OrtValue{static_cast<float*>(data)};
      ++outstanding;
      return nullptr;
    };
    t.Run = [](OrtSession*, const OrtRunOptions*, const char* const*, const OrtValue* const* inputs, size_t,
               const char* const*, size_t, OrtValue** out) noexcept -> OrtStatus* {
      ++runs;
      if (runs == 1 || (runs == 2 && productMode != FixtureProduct::Stale)) {
        product.fill(0);
        for (int row = 0; row < size; ++row)
          for (int k = 0; k < size; ++k)
            for (int col = 0; col < size; ++col)
              product[row * size + col] += inputs[0]->data[row * size + k] * inputs[1]->data[k * size + col];
        if (runs == 2 && productMode == FixtureProduct::WrongCorner) ++product.back();
      }
      *out = new OrtValue{product.data()};
      ++outstanding;
      return nullptr;
    };
    t.ReleaseValue = [](OrtValue* value) { delete value; --outstanding; };
    t.GetTensorTypeAndShape = [](const OrtValue*, OrtTensorTypeAndShapeInfo** out) noexcept -> OrtStatus* {
      *out = &shape;
      ++outstanding;
      return nullptr;
    };
    t.ReleaseTensorTypeAndShapeInfo = [](OrtTensorTypeAndShapeInfo*) { --outstanding; };
    t.GetTensorElementType = [](const OrtTensorTypeAndShapeInfo*, ONNXTensorElementDataType* out)
        noexcept -> OrtStatus* { *out = ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT; return nullptr; };
    t.GetDimensionsCount = [](const OrtTensorTypeAndShapeInfo*, size_t* out)
        noexcept -> OrtStatus* { *out = 2; return nullptr; };
    t.GetDimensions = [](const OrtTensorTypeAndShapeInfo*, int64_t* out, size_t) noexcept -> OrtStatus* {
      out[0] = size;
      out[1] = productMode == FixtureProduct::WrongShape ? size - 1 : size;
      return nullptr;
    };
    t.GetTensorMutableData = [](OrtValue* value, void** out) noexcept -> OrtStatus* {
      *out = value->data;
      return nullptr;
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

extern "C" void aizOrtProduct(FixtureProduct mode) { productMode = mode; }
