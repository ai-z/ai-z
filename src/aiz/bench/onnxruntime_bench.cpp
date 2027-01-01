#include <aiz/bench/bench.h>
#include <aiz/dyn/onnxruntime.h>
#include "gpu_benchmarks.h"
#include "matmul_workload.h"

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

BenchResult matMul(const OrtApi& ort, BenchMetric metric) {
  constexpr int callsPerBatch = 4;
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

  bench::MatMulWorkload work(bench::matMulPlan(metric));
  const auto tensor = [&](std::vector<float>& data, unsigned rows, unsigned cols) {
    const std::int64_t shape[]{rows, cols};
    OrtValue* value = nullptr;
    check(ort.CreateTensorWithDataAsOrtValue(memory.get(), data.data(), data.size() * sizeof(float), shape, 2,
                                             ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &value), "CreateTensor");
    return own(value, ort.ReleaseValue);
  };
  auto left = tensor(work.a, work.plan.rows, work.plan.depth);
  auto right = tensor(work.b, work.plan.depth, work.plan.cols);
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

  run();  // Warmup. Change a checked input before the first measured call.
  work.a[0] += 8;
  const auto verified = [&](OrtValue* output) {
    OrtTensorTypeAndShapeInfo* rawShape = nullptr;
    check(ort.GetTensorTypeAndShape(output, &rawShape), "GetTensorTypeAndShape");
    auto info = own(rawShape, ort.ReleaseTensorTypeAndShapeInfo);
    ONNXTensorElementDataType type{};
    std::size_t rank{};
    check(ort.GetTensorElementType(info.get(), &type), "GetTensorElementType");
    check(ort.GetDimensionsCount(info.get(), &rank), "GetDimensionsCount");
    if (type != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || rank != 2) return false;
    std::int64_t dims[2]{};
    check(ort.GetDimensions(info.get(), dims, 2), "GetDimensions");
    if (dims[0] != work.plan.rows || dims[1] != work.plan.cols) return false;
    void* data = nullptr;
    check(ort.GetTensorMutableData(output, &data), "GetTensorMutableData");
    return data && work.verified(static_cast<const float*>(data));
  };

  std::array<double, bench::batchCount> samples{};
  for (auto& seconds : samples) {
    const auto start = std::chrono::steady_clock::now();
    for (int i = 1; i < callsPerBatch; ++i) run();
    auto last = run();
    seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (!(seconds > 0)) return {false, "Invalid matrix multiplication timing"};
    if (!verified(last.get())) return {false, "ORT matrix product verification failed"};
  }
  return work.result(bench::summarizeBatches(samples, callsPerBatch), metric == BenchMetric::MatMul
                     ? "ORT default threads" : "ORT default threads, host elapsed");
}
#endif

class OrtCpuMatMulBenchmark final : public IBenchmark {
  BenchMetric metric;
public:
  explicit OrtCpuMatMulBenchmark(BenchMetric metric) : metric(metric) {}
  std::string name() const override { return std::string("ONNX ") + bench::metricName(metric); }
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
        return matMul(*ort, metric);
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
  BenchMetric metric;
public:
  explicit CpuMemoryBandwidthBenchmark(BenchMetric metric) : metric(metric) {}
  std::string name() const override {
    return metric == BenchMetric::Memory ? "CPU memory copy" : std::string("CPU ") + bench::metricName(metric);
  }
  bool isAvailable() const override { return true; }

  BenchResult run() override {
    const std::size_t bytes = metric == BenchMetric::Memory ? 128u << 20 : bench::describe(metric).bytes;
    const int repeats = metric == BenchMetric::Memory ? 10 : static_cast<int>((256u << 20) / bytes);
    std::vector<std::uint8_t> src(bytes, 0x5a), dst(bytes, 0);
    for (std::size_t i = 0; i < bytes; i += 4096) src[i] = static_cast<std::uint8_t>(i / 4096);

    // Indirect calls keep the compiler from eliding repeated identical copies.
    auto* volatile copy = &std::memcpy;
    copy(dst.data(), src.data(), bytes);
    std::array<double, bench::batchCount> samples{};
    const int batches = metric == BenchMetric::Memory ? 1 : bench::batchCount;
    for (int batch = 0; batch < batches; ++batch) {
      const auto start = std::chrono::steady_clock::now();
      for (int i = 0; i < repeats; ++i) {
        src.front() = static_cast<std::uint8_t>(1 + (i + batch) % 251);
        copy(dst.data(), src.data(), bytes);
      }
      samples[batch] = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      if (samples[batch] <= 0) return {false, "Invalid CPU copy timing"};
      if (src != dst) return {false, "CPU memory copy verification failed"};
    }

    // Count bytes read and written, excluding the warmup and verification.
    const auto timing = batches == 1 ? bench::KernelTiming{samples.front(), repeats} : bench::summarizeBatches(samples, repeats);
    const double rate = (2.0 * bytes * repeats) / timing.seconds / 1e9;
    std::ostringstream out;
    std::string workload = "read + write";
    if (metric != BenchMetric::Memory)
      workload = std::to_string(bytes) + " bytes/buffer, " + std::to_string(repeats) + " copies, single thread, read + write";
    out << std::fixed << std::setprecision(2) << rate << " GB/s (" << workload << ")";
    if (batches > 1) timing.describe(out);
    return {true, out.str(), rate, std::nullopt, false, metric == BenchMetric::Memory ? "" : workload};
  }
};

}  // namespace

// Factory functions
std::unique_ptr<IBenchmark> makeOrtCpuMatMulBenchmark() {
  return bench::cpuMatMul(BenchMetric::MatMul);
}

std::unique_ptr<IBenchmark> makeOrtCpuMemoryBandwidthBenchmark() {
  return bench::cpuMemoryCopy(BenchMetric::Memory);
}

std::unique_ptr<IBenchmark> bench::cpuMatMul(BenchMetric metric) {
  return std::make_unique<OrtCpuMatMulBenchmark>(metric);
}

std::unique_ptr<IBenchmark> bench::cpuMemoryCopy(BenchMetric metric) {
  return std::make_unique<CpuMemoryBandwidthBenchmark>(metric);
}

}  // namespace aiz
