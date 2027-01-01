#include "gpu_benchmarks.h"
#include "gpu_memory.h"
#include "gpu_matrix.h"
#include "gpu_memory_kernel.h"
#include "llm_suites.h"
#include <map>
#include <stdexcept>
#include "llm_kernels.h"
#include "native_inference.h"
#include "native_inference_kernel.h"
#include "gpu_identity.h"
#include "transfer_check.h"
#include "../dyn/rocm_library.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace aiz {
namespace {

namespace vram = bench::vram;

// Use only scalar and opaque-handle HIP APIs. Distribution builds do not
// require ROCm development headers or a versioned hipDeviceProp_t layout.
using hipError_t = int;
using hipMemcpyKind = int;
using hipEvent_t = struct ihipEvent_t*;
using hipStream_t = struct ihipStream_t*;
using hipModule_t = struct ihipModule_t*;
using hipFunction_t = struct ihipModuleSymbol_t*;
using hiprtcProgram = struct _hiprtcProgram*;
constexpr hipError_t hipSuccess = 0;
constexpr hipError_t hipErrorOutOfMemory = 2;
constexpr hipMemcpyKind hipMemcpyHostToDevice = 1, hipMemcpyDeviceToHost = 2;
constexpr int hipDeviceAttributeIntegrated = 16;
constexpr int HIPRTC_SUCCESS = 0, HIPRTC_ERROR_COMPILATION = 6;

struct Libraries {
  std::unique_ptr<platform::DynamicLibrary> runtime, rtc;

  Libraries() {
    // Keep the HIP and HIPRTC SONAMEs paired. PCIe can run without HIPRTC.
    for (const auto* suffix : {".7", ".6", ""}) {
      runtime = dyn::loadRocmLibrary(std::string("libamdhip64.so") + suffix);
      if (!runtime) continue;
      rtc = dyn::loadRocmLibrary(std::string("libhiprtc.so") + suffix);
      break;
    }
  }

  std::string rocmVersion() const {
    // Resolve the loaded runtime, including LD_LIBRARY_PATH and symlinks.
    // Another ROCm installation may be the default under /opt/rocm.
    Dl_info info{};
    if (!runtime || !dladdr(runtime->getSymbol("hipGetDeviceCount"), &info) || !info.dli_fname) return {};
    std::error_code error;
    const auto path = std::filesystem::canonical(info.dli_fname, error);
    return error ? std::string{} : dyn::rocmVersionAt(path.parent_path());
  }
};

// rocBLAS is optional even when HIP is installed. Restrict lookup to
// the runtime's own directory first to keep ROCm installations paired.
struct RocBlas {
  std::unique_ptr<platform::DynamicLibrary> library;
  int (*create)(void**){};
  int (*destroy)(void*){};
  int (*gemm)(void*, int, int, int, int, int, const void*, const void*, int, int,
              const void*, int, int, const void*, const void*, int, int, void*, int, int,
              int, int, int32_t, uint32_t){};
  bool ready = false;

  explicit RocBlas(const Libraries& libs) {
    if (!libs.runtime) return;
    Dl_info info{};
    if (!dladdr(libs.runtime->getSymbol("hipGetDeviceCount"), &info) || !info.dli_fname) return;
    const auto dir = std::filesystem::path(info.dli_fname).parent_path();
    if (!dir.is_absolute()) return;
    for (const auto* name : {"librocblas.so", "librocblas.so.5", "librocblas.so.4"}) {
      library = platform::loadLibrary({(dir / name).c_str()});
      if (library) break;
    }
    ready = library && library->loadSymbol("rocblas_create_handle", create) &&
            library->loadSymbol("rocblas_destroy_handle", destroy) &&
            library->loadSymbol("rocblas_gemm_ex", gemm);
  }
  static void check(int status) {
    if (status) throw std::runtime_error("rocBLAS error " + std::to_string(status));
  }
};

struct Hip {
  Libraries libs;

  const RocBlas& blas() const {
    static const RocBlas instance(libs);
    return instance;
  }

  template <typename T>
  static T* symbol(const std::unique_ptr<platform::DynamicLibrary>& lib, const char* name) {
    T* fn = nullptr;
    if (lib) lib->loadSymbol(name, fn);
    return fn;
  }
#define HIP_FN(api, ...) hipError_t (*api##Fn)(__VA_ARGS__) = \
    symbol<hipError_t(__VA_ARGS__)>(libs.runtime, #api)
  HIP_FN(hipGetDeviceCount, int*);
  HIP_FN(hipDeviceGetAttribute, int*, int, int);
  HIP_FN(hipDeviceGetPCIBusId, char*, int, int);
  HIP_FN(hipGetDevice, int*);
  HIP_FN(hipSetDevice, int);
  HIP_FN(hipMalloc, void**, size_t);
  HIP_FN(hipHostMalloc, void**, size_t, unsigned);
  HIP_FN(hipFree, void*);
  HIP_FN(hipHostFree, void*);
  HIP_FN(hipMemcpy, void*, const void*, size_t, hipMemcpyKind);
  HIP_FN(hipMemcpyAsync, void*, const void*, size_t, hipMemcpyKind, hipStream_t);
  HIP_FN(hipStreamCreateWithFlags, hipStream_t*, unsigned);
  HIP_FN(hipStreamDestroy, hipStream_t);
  HIP_FN(hipStreamWaitEvent, hipStream_t, hipEvent_t, unsigned);
  HIP_FN(hipStreamSynchronize, hipStream_t);
  HIP_FN(hipModuleLoadData, hipModule_t*, const void*);
  HIP_FN(hipModuleUnload, hipModule_t);
  HIP_FN(hipModuleGetFunction, hipFunction_t*, hipModule_t, const char*);
  HIP_FN(hipModuleLaunchKernel, hipFunction_t, unsigned, unsigned, unsigned, unsigned, unsigned,
         unsigned, unsigned, hipStream_t, void**, void**);
  HIP_FN(hipDeviceSynchronize);
  HIP_FN(hipEventCreate, hipEvent_t*);
  HIP_FN(hipEventRecord, hipEvent_t, hipStream_t);
  HIP_FN(hipEventSynchronize, hipEvent_t);
  HIP_FN(hipEventElapsedTime, float*, hipEvent_t, hipEvent_t);
  HIP_FN(hipEventDestroy, hipEvent_t);
#undef HIP_FN
  const char* (*hipGetErrorStringFn)(hipError_t) =
      symbol<const char*(hipError_t)>(libs.runtime, "hipGetErrorString");
#define RTC_FN(api, ...) int (*api##Fn)(__VA_ARGS__) = symbol<int(__VA_ARGS__)>(libs.rtc, #api)
  RTC_FN(hiprtcCreateProgram, hiprtcProgram*, const char*, const char*, int, const char* const*, const char* const*);
  RTC_FN(hiprtcDestroyProgram, hiprtcProgram*);
  RTC_FN(hiprtcCompileProgram, hiprtcProgram, int, const char* const*);
  RTC_FN(hiprtcGetCodeSize, hiprtcProgram, size_t*);
  RTC_FN(hiprtcGetCode, hiprtcProgram, char*);
  RTC_FN(hiprtcGetProgramLogSize, hiprtcProgram, size_t*);
  RTC_FN(hiprtcGetProgramLog, hiprtcProgram, char*);
#undef RTC_FN

  // Multiple logical devices can share a BDF. Require exactly one visible
  // device with the full address, just like the other compute backends.
  unsigned device(const std::string& slot) const {
    const auto address = bench::parsePciAddress(slot);
    int count = 0;
    if (!address || !hipGetDeviceCountFn || !hipDeviceGetPCIBusIdFn ||
        hipGetDeviceCountFn(&count) != hipSuccess) return bench::noGpu;
    std::vector<bench::GpuIdentity> devices;
    for (int i = 0; i < count; ++i) {
      char pci[32]{};
      if (hipDeviceGetPCIBusIdFn(pci, sizeof(pci), i) != hipSuccess) return bench::noGpu;
      const auto parsed = bench::parsePciAddress(pci);
      if (!parsed) return bench::noGpu;
      devices.push_back({GpuVendor::Amd, parsed});
    }
    return bench::matchGpu({GpuVendor::Amd, address}, devices, false);
  }

  bool available(BenchMetric test) const {
    if (!hipGetDeviceFn || !hipSetDeviceFn || !hipGetErrorStringFn ||
        !hipMallocFn || !hipFreeFn || !hipMemcpyFn) return false;
    if (test == BenchMetric::Pcie)
      return hipHostMallocFn && hipHostFreeFn && hipMemcpyAsyncFn && hipStreamSynchronizeFn && hipDeviceGetAttributeFn;
    if (!hipEventCreateFn || !hipEventRecordFn || !hipEventSynchronizeFn ||
        !hipEventElapsedTimeFn || !hipEventDestroyFn) return false;
    if (bench::advanced(bench::describe(test).category) &&
        (!hipStreamCreateWithFlagsFn || !hipStreamDestroyFn || !hipStreamSynchronizeFn ||
         !hipMemcpyAsyncFn || !hipDeviceGetAttributeFn)) return false;
    if (bench::inference(test)) {
      if (!hipStreamSynchronizeFn || !hipDeviceGetAttributeFn) return false;
      if (!bench::gemvBits(test) && !bench::attentionTokens(test)) {
        const auto plan = bench::matMulPlan(test);
        if (plan.uploads && (!hipHostMallocFn || !hipHostFreeFn || !hipMemcpyAsyncFn)) return false;
        if (plan.overlap && (!hipStreamCreateWithFlagsFn || !hipStreamDestroyFn || !hipStreamWaitEventFn)) return false;
      }
    }
    if (bench::matrix::isGemm(test) || bench::prefill(test)) return blas().ready;
    return hipModuleLoadDataFn && hipModuleUnloadFn &&
           hipModuleGetFunctionFn && hipModuleLaunchKernelFn && hipDeviceSynchronizeFn &&
           hiprtcCreateProgramFn && hiprtcDestroyProgramFn && hiprtcCompileProgramFn &&
           hiprtcGetCodeSizeFn && hiprtcGetCodeFn && hiprtcGetProgramLogSizeFn && hiprtcGetProgramLogFn;
  }

  void check(hipError_t status) const {
    if (status == hipSuccess) return;
    const char* error = hipGetErrorStringFn(status);
    throw std::runtime_error(error ? error : "HIP error " + std::to_string(status));
  }
};

// Same recurrence, packed dot feedback and checksums as the other backends.
constexpr char kernel[] = R"HIP(
#if defined(FP16)
using T = _Float16;
#define STEP(a,b,c) __builtin_fmaf16(a,b,c)
#elif defined(FP32)
using T = float;
#define STEP(a,b,c) __builtin_fmaf(a,b,c)
#elif defined(FP64)
using T = double;
#define STEP(a,b,c) __builtin_fma(a,b,c)
#elif defined(EMULATE)
__device__ int unpackDot(unsigned a, unsigned b, int acc) {
#ifdef INT4
  constexpr unsigned bits = 4;
#else
  constexpr unsigned bits = 8;
#endif
  #pragma unroll
  for (unsigned j = 0; j < 32; j += bits) {
    int x = int(a << (32 - bits - j)) >> (32 - bits);
    int y = int(b << (32 - bits - j)) >> (32 - bits);
    acc += x * y;
  }
  return acc;
}
#define STEP(a,b,c) unpackDot(a,b,c)
#elif defined(INT4)
#if __has_builtin(__builtin_amdgcn_sudot8)
#define STEP(a,b,c) __builtin_amdgcn_sudot8(true,a,true,b,c,false)
#else
#define STEP(a,b,c) __builtin_amdgcn_sdot8(a,b,c,false)
#endif
#else
#if __has_builtin(__builtin_amdgcn_sudot4)
#define STEP(a,b,c) __builtin_amdgcn_sudot4(true,a,true,b,c,false)
#else
#define STEP(a,b,c) __builtin_amdgcn_sdot4(a,b,c,false)
#endif
#endif

extern "C" __global__ void compute(unsigned* out, unsigned iterations, float factor) {
  const unsigned id = blockIdx.x * blockDim.x + threadIdx.x;
#if defined(INT4) || defined(INT8)
  unsigned a = (id * 2654435761u) ^ 0x1234abcdu;
  unsigned b = (id * 2246822519u) ^ 0x0f1e2d3cu;
  int acc = 1;
  for (unsigned i = 0; i < iterations; ++i) {
    acc = STEP(int(a), int(b), acc);
    a ^= unsigned(acc);
    a = (a << 1) | (a >> 31);
    b = (b << 3) | (b >> 29);
  }
  out[id] = unsigned(acc);
#else
  T x[4];
  #pragma unroll
  for (int j = 0; j < 4; ++j) x[j] = T(j + (id & 3));
  for (unsigned i = 0; i < iterations; ++i) {
    #pragma unroll
    for (int j = 0; j < 4; ++j) x[j] = STEP(x[j], T(factor), T(j + 1 + (id & 3)));
  }
  float sum = 0;
  #pragma unroll
  for (int j = 0; j < 4; ++j) {
#ifdef FP64
    x[j] -= double(float(x[j]));
#endif
    sum += float(x[j]);
  }
  out[id] = __float_as_uint(sum);
#endif
}
)HIP";

struct Run {
  const Hip& hip;
  int previous = -1;
  void* device = nullptr;
  void* host = nullptr;
  void* scratch = nullptr;
  void* right = nullptr;
  void* handle = nullptr;
  hipEvent_t startEvent{}, stopEvent{};
  hiprtcProgram program = nullptr;
  hipModule_t module = nullptr;

  bench::InferenceBuffers buffers{};
  hipFunction_t infer{}, combine{};
  hipStream_t transfer{};
  std::array<hipEvent_t, 2> ready{}, consumed{};

  ~Run() {
    if (buffers.input) {
      // Drain enqueued work even if a launch or a copy failed mid-pass.
      if (transfer) hip.hipStreamSynchronizeFn(transfer);
      hip.hipStreamSynchronizeFn(nullptr);
      for (auto e : ready) if (e) hip.hipEventDestroyFn(e);
      for (auto e : consumed) if (e) hip.hipEventDestroyFn(e);
      if (transfer) hip.hipStreamDestroyFn(transfer);
      if (buffers.pinned) hip.hipHostFreeFn(buffers.pinned);
      for (auto ptr : {buffers.input, buffers.weights, buffers.output, buffers.extra}) if (ptr) hip.hipFreeFn(ptr);
    }
    if (handle) hip.blas().destroy(handle);
    if (right) hip.hipFreeFn(right);
    if (startEvent) (void)hip.hipEventDestroyFn(startEvent);
    if (stopEvent) (void)hip.hipEventDestroyFn(stopEvent);
    if (scratch) (void)hip.hipFreeFn(scratch);
    if (module) (void)hip.hipModuleUnloadFn(module);
    if (program) (void)hip.hiprtcDestroyProgramFn(&program);
    if (device) (void)hip.hipFreeFn(device);
    if (host) (void)hip.hipHostFreeFn(host);
    if (previous >= 0) (void)hip.hipSetDeviceFn(previous);
  }

  BenchResult pcie() {
    // Warm up once, then time a batch of pinned transfers through completion.
    constexpr size_t bytes = 32 * 1024 * 1024;
    constexpr int repeats = 16;
    hip.check(hip.hipMallocFn(&device, bytes));
    hip.check(hip.hipHostMallocFn(&host, bytes, 0));
    std::memset(host, 0, bytes);
    const auto rate = [&](void* dst, const void* src, hipMemcpyKind direction) {
      hip.check(hip.hipMemcpyFn(dst, src, bytes, direction));
      hip.check(hip.hipStreamSynchronizeFn(nullptr));
      if (direction == hipMemcpyHostToDevice) bench::prepareTransfer(host, bytes);
      else std::memset(host, 0, bytes);
      auto start = std::chrono::steady_clock::now();
      hipError_t status = hipSuccess;
      for (int i = 0; i < repeats && status == hipSuccess; ++i)
        status = hip.hipMemcpyAsyncFn(dst, src, bytes, direction, nullptr);
      hip.check(hip.hipStreamSynchronizeFn(nullptr));
      hip.check(status);
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      if (seconds <= 0 || !std::isfinite(seconds)) throw std::runtime_error("Invalid HIP transfer timing");
      return bytes * repeats / (1e9 * seconds);
    };
    const auto rx = rate(device, host, hipMemcpyHostToDevice);
    const auto tx = rate(host, device, hipMemcpyDeviceToHost);
    if (!bench::verifyTransfer(host, bytes))
      throw std::runtime_error("HIP transfer verification failed");
    const auto workload = bench::transferWorkload(bytes, repeats, "pinned");
    std::ostringstream result;
    result << std::fixed << std::setprecision(2) << "RX " << rx << " GB/s  TX " << tx << " GB/s (" << workload << ")";
    return {true, result.str(), rx, tx, false, workload};
  }

  bool emulated = false;

  hipFunction_t compile(const char* entry, std::optional<BenchMetric> test = std::nullopt,
                        const char* custom = bench::nativeInferenceKernel) {
    // HIPRTC targets the current device, selected with hipSetDevice below.
    const bool memory = test && vram::isMemory(*test);
    const auto mode = test ? std::string("-D") + bench::metricName(*test) : std::string{};
    const char* options[] = {mode.c_str(), "-DEMULATE"};
    const auto source = !test ? custom : memory ? vram::kernel : kernel;
    const auto build = [&] {
      if (hip.hiprtcCreateProgramFn(&program, source, "aiz.hip", 0, nullptr, nullptr) != HIPRTC_SUCCESS)
        throw std::runtime_error("Cannot create HIPRTC program");
      const int count = !test || memory ? 0 : emulated ? 2 : 1;
      return hip.hiprtcCompileProgramFn(program, count, count ? options : nullptr);
    };
    auto status = build();
    if (status == HIPRTC_ERROR_COMPILATION && test && bench::integer(*test)) {
      // Targets without packed dots need a fresh program. Reusing a failed
      // HIPRTC program can retain objects and cause duplicate definitions.
      if (hip.hiprtcDestroyProgramFn(&program) != HIPRTC_SUCCESS)
        throw std::runtime_error("Cannot reset HIPRTC program");
      program = nullptr;
      emulated = true;
      status = build();
    }
    if (status != HIPRTC_SUCCESS) {
      size_t size = 0;
      hip.hiprtcGetProgramLogSizeFn(program, &size);
      std::vector<char> log(size + 1);
      if (size) hip.hiprtcGetProgramLogFn(program, log.data());
      throw std::runtime_error("HIPRTC error " + std::to_string(status) + ": " + std::string(log.data()).substr(0, 240));
    }
    size_t size = 0;
    if (hip.hiprtcGetCodeSizeFn(program, &size) != HIPRTC_SUCCESS || !size)
      throw std::runtime_error("No compiled HIP code");
    std::vector<char> code(size);
    if (hip.hiprtcGetCodeFn(program, code.data()) != HIPRTC_SUCCESS)
      throw std::runtime_error("Cannot retrieve HIP code");
    hip.check(hip.hipModuleLoadDataFn(&module, code.data()));
    hipFunction_t function{};
    hip.check(hip.hipModuleGetFunctionFn(&function, module, entry));
    return function;
  }

  void launch(hipFunction_t function, void** args) {
    hip.check(hip.hipModuleLaunchKernelFn(function, bench::workItems / 128, 1, 1, 128, 1, 1, 0, nullptr, args, nullptr));
  }

  template <class Dispatch>
  bench::KernelTiming time(void* destination, Dispatch dispatch) {
    hip.check(hip.hipEventCreateFn(&startEvent));
    hip.check(hip.hipEventCreateFn(&stopEvent));
    return bench::measureKernels([&](int dispatches) {
      hip.check(hip.hipEventRecordFn(startEvent, nullptr));
      for (int i = 0; i < dispatches; ++i) dispatch();
      hip.check(hip.hipEventRecordFn(stopEvent, nullptr));
      hip.check(hip.hipEventSynchronizeFn(stopEvent));
      float ms = 0;
      hip.check(hip.hipEventElapsedTimeFn(&ms, startEvent, stopEvent));
      return ms * 1e-3;
    }, [&] {
      hip.check(hip.hipMemcpyFn(destination, &bench::unwritten, sizeof(bench::unwritten), hipMemcpyHostToDevice));
    });
  }

  void alloc(void*& ptr, size_t bytes) { hip.check(hip.hipMallocFn(&ptr, bytes)); }
  void pin(size_t bytes) { hip.check(hip.hipHostMallocFn(&buffers.pinned, bytes, 0)); }
  void upload(void* dst, const void* src, size_t bytes) {
    hip.check(hip.hipMemcpyFn(dst, src, bytes, hipMemcpyHostToDevice));
  }
  void download(void* dst, const void* src, size_t bytes) {
    hip.check(hip.hipMemcpyFn(dst, src, bytes, hipMemcpyDeviceToHost));
  }

  unsigned subgroup(const bench::MatMulPlan&) const { return 0; }
  void resetPass() {}  // HIP events are re-recorded in stream order.

  template<class... Args>
  void dispatch(hipFunction_t fn, unsigned groups, Args... values) {
    void* args[]{&values...};
    hip.check(hip.hipModuleLaunchKernelFn(fn, groups, 1, 1, 128, 1, 1, 0, nullptr, args, nullptr));
  }

  std::string prepareProjection(const bench::MatMulPlan& p) {
    if (p.overlap) {
      // Non-blocking avoids implicit synchronization with the default
      // compute stream. Events below are the only cross-stream dependencies.
      hip.check(hip.hipStreamCreateWithFlagsFn(&transfer, 1));
      for (auto& e : ready) hip.check(hip.hipEventCreateFn(&e));
      for (auto& e : consumed) hip.check(hip.hipEventCreateFn(&e));
    }
    if (p.rows > 1) {
      RocBlas::check(hip.blas().create(&handle));
      return "rocBLAS GEMM";
    }
    infer = compile("decode");
    return "HIP wave32 reduction";
  }

  void projectionStep(const bench::MatMulPlan& p, const bench::ProjectionStep& step) {
    if (p.rows == 1) {
      dispatch(infer, p.tileCols(), step.a, step.b, step.out, p.depth);
      return;
    }
    // Column-major C^T = B^T * A^T. B is stored as contiguous columns,
    // and ldc spans the whole output, including neighboring tiles.
    constexpr int transpose = 112, none = 111, fp16 = 150, fp32 = 151;
    const int type = p.fp16 ? fp16 : fp32;
    const float alpha = 1, beta = 0;
    RocBlas::check(hip.blas().gemm(handle, transpose, none, p.tileCols(), p.rows, p.depth,
                                  &alpha, step.b, type, p.depth, step.a, type, p.depth,
                                  &beta, step.out, fp32, p.cols, step.out, fp32, p.cols, fp32, 0, 0, 0));
  }

  bench::KernelTiming timeProjection(const bench::MatMulPlan& p) {
    const bench::ProjectionStep step(buffers, p, 0);
    return time(buffers.output, [&] { projectionStep(p, step); });
  }

  void project(const bench::MatMulPlan& p) {
    for (unsigned i = p.firstGpuStep(); i < p.steps(); ++i) {
      const bench::ProjectionStep step(buffers, p, i);
      const auto slot = i % 2;
      if (step.upload) {
        if (p.overlap && i >= 2) hip.check(hip.hipStreamWaitEventFn(transfer, consumed[slot], 0));
        hip.check(hip.hipMemcpyAsyncFn(step.b, step.upload, p.stepBytes(), hipMemcpyHostToDevice, transfer));
        if (p.overlap) {
          hip.check(hip.hipEventRecordFn(ready[slot], transfer));
          hip.check(hip.hipStreamWaitEventFn(nullptr, ready[slot], 0));
        }
      }
      projectionStep(p, step);
      if (p.overlap) hip.check(hip.hipEventRecordFn(consumed[slot], nullptr));
    }
    hip.check(hip.hipStreamSynchronizeFn(nullptr));
  }

  void prepareGemv(unsigned) { infer = compile("quantized"); }
  void gemv(unsigned bits) {
    dispatch(infer, bench::QuantizedGemv::width, buffers.input, buffers.weights, buffers.output, buffers.extra, bits);
    hip.check(hip.hipStreamSynchronizeFn(nullptr));
  }

  void prepareAttention(unsigned) {
    infer = compile("attention");
    hip.check(hip.hipModuleGetFunctionFn(&combine, module, "combine"));
  }
  void attention(unsigned tokens) {
    dispatch(infer, tokens / 128, buffers.input, buffers.weights, buffers.extra, tokens);
    dispatch(combine, bench::Attention::width, buffers.extra, buffers.output, tokens / 128);
    hip.check(hip.hipStreamSynchronizeFn(nullptr));
  }

  BenchResult gemm(BenchMetric metric) {
    const bench::matrix::Plan plan{metric};
    const auto& lib = hip.blas();
    RocBlas::check(lib.create(&handle));
    auto upload = [&](void*& dst, const std::vector<uint8_t>& data) {
      hip.check(hip.hipMallocFn(&dst, data.size()));
      hip.check(hip.hipMemcpyFn(dst, data.data(), data.size(), hipMemcpyHostToDevice));
    };
    upload(scratch, plan.input(true));
    upload(right, plan.input(false));
    hip.check(hip.hipMallocFn(&device, plan.n * plan.n * sizeof(uint32_t)));
    // rocblas_datatype, rocblas_operation_none and rocblas_gemm_algo_standard.
    constexpr int fp16 = 150, fp32 = 151, i8 = 160, i32 = 162, bf16 = 168, none = 111, standard = 0;
    const int input = plan.integer() ? i8 : metric == BenchMetric::GemmFp16 ? fp16 : bf16;
    const int output = plan.integer() ? i32 : fp32;
    const auto timing = time(device, [&] {
      plan.multiply([&](const void* alpha, const void* beta) {
        RocBlas::check(lib.gemm(handle, none, none, plan.n, plan.n, plan.n, alpha, scratch, input, plan.n,
                                right, input, plan.n, beta, device, output, plan.n, device, output, plan.n,
                                output, standard, 0, 0));
      });
    });
    return plan.result(timing, [&](unsigned offset) {
      uint32_t bits{};
      hip.check(hip.hipMemcpyFn(&bits, static_cast<uint32_t*>(device) + offset, sizeof(bits), hipMemcpyDeviceToHost));
      return bits;
    });
  }

  BenchResult memory(BenchMetric test) {
    const auto function = compile("bandwidth", test);
    auto plan = vram::allocateBuffers(test, device, scratch, [&](void*& ptr, std::size_t bytes) {
      const auto status = hip.hipMallocFn(&ptr, bytes);
      if (status == hipErrorOutOfMemory) return false;
      hip.check(status);
      return true;
    }, [&](void* ptr) { hip.check(hip.hipFreeFn(ptr)); });
    auto mode = vram::write;
    void* args[]{&device, &scratch, &mode, &plan.passes};
    if (plan.mode != vram::write) launch(function, args);
    mode = plan.mode;
    const auto timing = time(mode == vram::write ? device : scratch, [&] { launch(function, args); });
    vram::Samples samples{};
    const auto* buffer = static_cast<const unsigned char*>(mode == vram::write ? device : scratch);
    for (std::size_t i = 0; i < samples.size(); ++i) {
      hip.check(hip.hipMemcpyFn(samples[i].data(), buffer + plan.sampleOffset(i), sizeof(samples[i]),
                                hipMemcpyDeviceToHost));
    }
    return vram::result(plan, timing, samples);
  }

  BenchResult compute(BenchMetric test) {
    const auto function = compile("compute", test);
    hip.check(hip.hipMallocFn(&device, bench::workItems * sizeof(std::uint32_t)));
    auto count = bench::iterations;
    auto factor = bench::multiplier(test);
    void* args[]{&device, &count, &factor};
    if (test == BenchMetric::Fp16) {
      count = 1;
      factor = bench::halfProbeFactor;
      launch(function, args);
      uint32_t bits{};
      hip.check(hip.hipMemcpyFn(&bits, device, sizeof(bits), hipMemcpyDeviceToHost));
      if (!bench::halfProbeVerified(bits)) return {false, "HIP FP16 rounding verification failed"};
      count = bench::iterations;
      factor = bench::multiplier(test);
    }
    const auto timing = time(device, [&] { launch(function, args); });
    bench::Sample sample{};
    const auto* output = static_cast<const std::uint32_t*>(device);
    for (std::size_t i = 0; i < sample.size(); ++i) {
      hip.check(hip.hipMemcpyFn(&sample[i], output + bench::sampleId(i), sizeof(sample[i]), hipMemcpyDeviceToHost));
    }
    return bench::computeResult(test, timing, sample, emulated);
  }
};

// Keep compute and host uploads independent even when the HIP default stream
// synchronizes with other work. The copy worker explicitly selects this GPU.
struct HipSuites final : bench::llm::Device {
  Run& r;
  const Hip& hip;
  int index;
  std::vector<void*> memory;
  std::map<std::string, hipFunction_t> functions;
  hipStream_t compute{}, transfer{};
  void* host{};

  HipSuites(Run& run, int ordinal) : r(run), hip(r.hip), index(ordinal) {}
  ~HipSuites() override {
    for (auto stream : {compute, transfer}) if (stream) {
      hip.hipStreamSynchronizeFn(stream);
      hip.hipStreamDestroyFn(stream);
    }
    if (host) hip.hipHostFreeFn(host);
    for (auto ptr : memory) if (ptr) hip.hipFreeFn(ptr);
  }
  BenchResult run(BenchMetric metric) {
    hip.check(hip.hipStreamCreateWithFlagsFn(&compute, 1));
    hip.check(hip.hipStreamCreateWithFlagsFn(&transfer, 1));
    functions["linear"] = r.compile("linear", std::nullopt, bench::llm::kernels);
    return bench::llm::run(*this, metric);
  }
  void* allocate(std::size_t bytes) override {
    memory.push_back(nullptr);
    r.alloc(memory.back(), bytes);
    return memory.back();
  }
  void* pin(std::size_t bytes) override {
    hip.check(hip.hipHostMallocFn(&host, bytes, 0));
    return host;
  }
  void upload(void* dst, const void* src, std::size_t bytes) override {
    hip.check(hip.hipSetDeviceFn(index));
    hip.check(hip.hipMemcpyAsyncFn(dst, src, bytes, hipMemcpyHostToDevice, transfer));
    hip.check(hip.hipStreamSynchronizeFn(transfer));
  }
  void read(void* dst, void* src, std::size_t bytes) override { r.download(dst, src, bytes); }
  void launch(const char* name, unsigned groups, std::initializer_list<bench::llm::Arg> args) override {
    auto& fn = functions[name];
    if (!fn) hip.check(hip.hipModuleGetFunctionFn(&fn, r.module, name));
    std::array<void*, 16> values{};
    unsigned i = 0;
    for (const auto& arg : args) values.at(i++) = const_cast<void*>(arg.data());
    hip.check(hip.hipModuleLaunchKernelFn(fn, groups, 1, 1, 128, 1, 1, 0, compute, values.data(), nullptr));
    hip.check(hip.hipStreamSynchronizeFn(compute));
  }
};

class HipBenchmark final : public IBenchmark {
  const Hip& hip;
  BenchMetric test_;
  unsigned index_;
  std::string unavailable_;

public:
  HipBenchmark(const Hip& api, BenchMetric test, unsigned index, const std::string& slot)
      : hip(api), test_(test), index_(index) {
    const bool blas = bench::matrix::isGemm(test) || bench::prefill(test);
    if (!hip.libs.runtime) unavailable_ = "HIP runtime (libamdhip64) missing";
    else if (index == bench::noGpu) unavailable_ = "No unique visible HIP device at " + slot;
    else if (blas && !hip.blas().ready) unavailable_ = "rocBLAS unavailable";
    else if (test != BenchMetric::Pcie && !blas && !hip.libs.rtc) unavailable_ = "HIP compiler (libhiprtc) missing";
    else if (!hip.available(test)) unavailable_ = "Required HIP functions missing";
    else if (test == BenchMetric::Pcie || bench::inference(test) || bench::advanced(bench::describe(test).category)) {
      int integrated = 0;
      if (hip.hipDeviceGetAttributeFn(&integrated, hipDeviceAttributeIntegrated, static_cast<int>(index)) != hipSuccess)
        unavailable_ = "Cannot determine HIP memory type";
      else if (bench::advanced(bench::describe(test).category))
        unavailable_ = bench::llm::unavailable(test, !integrated, SIZE_MAX, hip.hipHostMallocFn && hip.hipHostFreeFn);
      else if (bench::inference(test)) unavailable_ = bench::inferenceMemoryUnavailable(test, integrated, SIZE_MAX);
      else if (integrated) unavailable_ = "Integrated GPU shares host memory";
    }
  }

  std::string name() const override {
    if (test_ == BenchMetric::Pcie) return "ROCm HIP host transfer";
    if (bench::matrix::isGemm(test_)) return std::string("ROCm HIP rocBLAS ") + bench::metricName(test_);
    auto title = std::string("ROCm HIP ") + bench::metricName(test_);
    if (bench::inference(test_) || bench::advanced(bench::describe(test_).category)) return title;
    if (!vram::isMemory(test_)) title += bench::integer(test_) ? " dot" : " FMA";
    return title;
  }
  bool isAvailable() const override { return unavailable_.empty(); }
  std::string unavailableReason() const override { return unavailable_; }

  BenchResult run() override {
    if (!isAvailable()) return {false, unavailable_};
    try {
      Run run{hip};
      hip.check(hip.hipGetDeviceFn(&run.previous));
      hip.check(hip.hipSetDeviceFn(static_cast<int>(index_)));
      if (bench::advanced(bench::describe(test_).category)) return HipSuites(run, static_cast<int>(index_)).run(test_);
      if (bench::inference(test_)) return bench::nativeInference(run, test_);
      if (bench::matrix::isGemm(test_)) return run.gemm(test_);
      if (vram::isMemory(test_)) return run.memory(test_);
      return test_ == BenchMetric::Pcie ? run.pcie() : run.compute(test_);
    } catch (const std::exception& e) {
      return {false, e.what()};
    }
  }
};

}  // namespace

GpuBenchmarks makeHipBenchmarks(const std::string& pciSlot, BenchCategory category) {
  static const Hip hip;
  const auto index = hip.device(pciSlot);
  const auto version = index == bench::noGpu ? std::string{} : hip.libs.rocmVersion();
  GpuBenchmarks result;
  for (auto metric : bench::nativeMetrics(category)) {
    result.push_back({metric, "ROCm", std::make_unique<HipBenchmark>(hip, metric, index, pciSlot), version});
  }
  return result;
}

}  // namespace aiz
