#include <aiz/bench/bench.h>
#include <aiz/dyn/onnxruntime.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
#include <onnxruntime_c_api.h>
#endif

namespace aiz {
namespace {

#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
#include "onnxruntime_matmul_model.inc"

// Each C API object is owned from the moment its creation succeeds.
template <typename T, typename Release>
auto own(T* ptr, Release release) {
  return std::unique_ptr<T, Release>(ptr, release);
}

void ORT_API_CALL quietLogger(void*, OrtLoggingLevel, const char*, const char*, const char*, const char*) {}

BenchResult matMul(const OrtApi& ort) {
  constexpr std::int64_t size = 512;
  constexpr int iterations = 20;
  const auto check = [&](OrtStatus* status, const char* operation) {
    if (!status) return;
    auto error = own(status, ort.ReleaseStatus);
    const auto* message = ort.GetErrorMessage(error.get());
    throw std::runtime_error(std::string("ORT ") + operation + " failed: " + (message ? message : "unknown error"));
  };

  OrtEnv* rawEnv = nullptr;
  check(ort.CreateEnvWithCustomLogger(quietLogger, nullptr, ORT_LOGGING_LEVEL_ERROR, "ai-z", &rawEnv), "CreateEnv");
  auto env = own(rawEnv, ort.ReleaseEnv);

  OrtSessionOptions* rawOptions = nullptr;
  check(ort.CreateSessionOptions(&rawOptions), "CreateSessionOptions");
  auto options = own(rawOptions, ort.ReleaseSessionOptions);
  check(ort.SetSessionGraphOptimizationLevel(options.get(), ORT_ENABLE_ALL), "SetSessionGraphOptimizationLevel");

  OrtSession* rawSession = nullptr;
  check(ort.CreateSessionFromArray(env.get(), kAizOnnxMatMulDynamicModel, kAizOnnxMatMulDynamicModelLen,
                                   options.get(), &rawSession), "CreateSessionFromArray");
  auto session = own(rawSession, ort.ReleaseSession);

  OrtMemoryInfo* rawMemory = nullptr;
  check(ort.CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &rawMemory), "CreateCpuMemoryInfo");
  auto memory = own(rawMemory, ort.ReleaseMemoryInfo);

  const std::int64_t shape[]{size, size};
  const auto tensor = [&](std::vector<float>& data) {
    OrtValue* value = nullptr;
    check(ort.CreateTensorWithDataAsOrtValue(memory.get(), data.data(), data.size() * sizeof(float), shape, 2,
                                             ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &value), "CreateTensor");
    return own(value, ort.ReleaseValue);
  };
  std::vector<float> a(size * size, 1.0f), b(size * size, 1.0f);
  auto left = tensor(a);
  auto right = tensor(b);
  const char* inputs[] = {"A", "B"};
  const OrtValue* values[] = {left.get(), right.get()};
  const char* outputs[] = {"Y"};
  const auto run = [&] {
    OrtValue* raw = nullptr;
    auto* status = ort.Run(session.get(), nullptr, inputs, values, 2, outputs, 1, &raw);
    auto output = own(raw, ort.ReleaseValue);
    check(status, "Run");
    if (!output) throw std::runtime_error("ORT returned no output");
    return output;
  };

  // For all-ones inputs each output element must equal the inner dimension.
  {
    auto warmup = run();
    void* data = nullptr;
    check(ort.GetTensorMutableData(warmup.get(), &data), "GetTensorMutableData");
    if (!data || *static_cast<const float*>(data) != size)
      return {false, "ORT matrix product verification failed"};
  }

  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < iterations; ++i) run();
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  if (seconds <= 0) return {false, "Invalid matrix multiplication timing"};
  const double gflops = 2.0 * size * size * size * iterations / seconds / 1e9;
  std::ostringstream summary;
  summary << std::fixed << std::setprecision(2) << gflops << " GFLOPS";
  return {true, summary.str(), gflops};
}
#endif

class OrtCpuMatMulBenchmark final : public IBenchmark {
public:
  std::string name() const override { return "ONNX FP32 MatMul"; }
  bool isAvailable() const override { return dyn::onnxruntime::api() != nullptr; }
  std::string unavailableReason() const override {
    std::string error;
    dyn::onnxruntime::api(&error);
    return error;
  }

  BenchResult run() override {
#if defined(AI_Z_HAS_ONNXRUNTIME_C_API)
    if (const auto* ort = dyn::onnxruntime::api()) {
      try {
        return matMul(*ort);
      } catch (const std::runtime_error& error) {
        return {false, error.what()};
      }
    }
#endif
    return {false, unavailableReason()};
  }
};

// This measures single-threaded host memory traffic and requires no ONNX session.
class CpuMemoryBandwidthBenchmark final : public IBenchmark {
public:
  std::string name() const override { return "CPU memory copy"; }
  bool isAvailable() const override { return true; }

  BenchResult run() override {
    constexpr std::size_t bytes = 128u * 1024 * 1024;
    constexpr unsigned repeats = 10;
    std::vector<std::uint8_t> src(bytes, 0x5a), dst(bytes, 0);
    for (std::size_t i = 0; i < bytes; i += 4096) src[i] = static_cast<std::uint8_t>(i / 4096);

    // Indirect calls keep the compiler from eliding repeated identical copies.
    auto* volatile copy = &std::memcpy;
    copy(dst.data(), src.data(), bytes);
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < repeats; ++i) {
      src.front() = static_cast<std::uint8_t>(i + 1);
      copy(dst.data(), src.data(), bytes);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (seconds <= 0) return {false, "Invalid CPU copy timing"};
    if (src != dst) return {false, "CPU memory copy verification failed"};

    // Count bytes read and written, excluding the warmup and verification.
    const double rate = (2.0 * bytes * repeats) / seconds / 1e9;
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << rate << " GB/s (read + write)";
    return {true, out.str(), rate};
  }
};

}  // namespace

// Factory functions
std::unique_ptr<IBenchmark> makeOrtCpuMatMulBenchmark() {
  return std::make_unique<OrtCpuMatMulBenchmark>();
}

std::unique_ptr<IBenchmark> makeOrtCpuMemoryBandwidthBenchmark() {
  return std::make_unique<CpuMemoryBandwidthBenchmark>();
}

}  // namespace aiz
