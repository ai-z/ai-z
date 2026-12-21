#include "gpu_benchmarks.h"
#include "gpu_memory.h"
#include "gpu_memory_kernel.h"

#include <aiz/platform/dynlib.h>

#define __HIP_PLATFORM_AMD__
#include <hip/hip_runtime_api.h>
#include <hip/hiprtc.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace aiz {
namespace {

namespace vram = bench::vram;

std::unique_ptr<platform::DynamicLibrary> load(const std::string& name) {
  const auto soname = name + "." + std::to_string(HIP_VERSION_MAJOR);
  const auto path = "/opt/rocm/lib/" + soname;
  return platform::loadLibrary({soname.c_str(), path.c_str(), name.c_str()});
}

struct Hip {
  std::unique_ptr<platform::DynamicLibrary> runtime = load("libamdhip64.so");
  std::unique_ptr<platform::DynamicLibrary> rtc = load("libhiprtc.so");
  hipError_t (*allocate)(void**, size_t) = nullptr;
  hipError_t (*pinned)(void**, size_t, unsigned) = nullptr;

  template <typename T>
  T symbol(const std::unique_ptr<platform::DynamicLibrary>& lib, const char* name) {
    T fn = nullptr;
    if (lib) lib->loadSymbol(name, fn);
    return fn;
  }
#define HIP_FN(api) decltype(&api) api##Fn = symbol<decltype(&api)>(runtime, #api)
  HIP_FN(hipDeviceGetByPCIBusId);
  HIP_FN(hipGetDevice);
  HIP_FN(hipSetDevice);
  HIP_FN(hipGetDevicePropertiesR0600);
  HIP_FN(hipGetErrorString);
  HIP_FN(hipFree);
  HIP_FN(hipHostFree);
  HIP_FN(hipMemcpy);
  HIP_FN(hipModuleLoadData);
  HIP_FN(hipModuleUnload);
  HIP_FN(hipModuleGetFunction);
  HIP_FN(hipModuleLaunchKernel);
  HIP_FN(hipDeviceSynchronize);
  HIP_FN(hipEventCreate);
  HIP_FN(hipEventRecord);
  HIP_FN(hipEventSynchronize);
  HIP_FN(hipEventElapsedTime);
  HIP_FN(hipEventDestroy);
#undef HIP_FN
#define RTC_FN(api) decltype(&api) api##Fn = symbol<decltype(&api)>(rtc, #api)
  RTC_FN(hiprtcCreateProgram);
  RTC_FN(hiprtcDestroyProgram);
  RTC_FN(hiprtcCompileProgram);
  RTC_FN(hiprtcGetCodeSize);
  RTC_FN(hiprtcGetCode);
  RTC_FN(hiprtcGetProgramLogSize);
  RTC_FN(hiprtcGetProgramLog);
#undef RTC_FN

  Hip() {
    allocate = symbol<decltype(allocate)>(runtime, "hipMalloc");
    pinned = symbol<decltype(pinned)>(runtime, "hipHostMalloc");
  }

  bool available(BenchMetric test) const {
    if (!hipDeviceGetByPCIBusIdFn || !hipGetDeviceFn || !hipSetDeviceFn || !hipGetErrorStringFn ||
        !allocate || !hipFreeFn || !hipMemcpyFn) return false;
    if (test == BenchMetric::Pcie) return pinned && hipHostFreeFn && hipDeviceSynchronizeFn;
    if (!hipEventCreateFn || !hipEventRecordFn || !hipEventSynchronizeFn ||
        !hipEventElapsedTimeFn || !hipEventDestroyFn) return false;
    return hipGetDevicePropertiesR0600Fn && hipModuleLoadDataFn && hipModuleUnloadFn &&
           hipModuleGetFunctionFn && hipModuleLaunchKernelFn && hipDeviceSynchronizeFn &&
           hiprtcCreateProgramFn && hiprtcDestroyProgramFn && hiprtcCompileProgramFn &&
           hiprtcGetCodeSizeFn && hiprtcGetCodeFn && hiprtcGetProgramLogSizeFn && hiprtcGetProgramLogFn;
  }

  void check(hipError_t status) const {
    if (status != hipSuccess) throw std::runtime_error(hipGetErrorStringFn(status));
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
#elif defined(INT4)
using T = int;
#ifdef MIXED_SIGN
#define STEP(a,b,c) __builtin_amdgcn_sudot8(true,a,true,b,c,false)
#else
#define STEP(a,b,c) __builtin_amdgcn_sdot8(a,b,c,false)
#endif
#else
using T = int;
#ifdef MIXED_SIGN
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
  hipEvent_t startEvent{}, stopEvent{};
  hiprtcProgram program = nullptr;
  hipModule_t module = nullptr;

  ~Run() {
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
    // Pinned, synchronous transfers, one warmup followed by timed copies.
    constexpr size_t bytes = 32 * 1024 * 1024;
    constexpr int repeats = 16;
    hip.check(hip.allocate(&device, bytes));
    hip.check(hip.pinned(&host, bytes, 0));
    std::memset(host, 0x5a, bytes);
    const auto rate = [&](void* dst, const void* src, hipMemcpyKind direction) {
      hip.check(hip.hipMemcpyFn(dst, src, bytes, direction));
      hip.check(hip.hipDeviceSynchronizeFn());
      auto start = std::chrono::steady_clock::now();
      for (int i = 0; i < repeats; ++i) hip.check(hip.hipMemcpyFn(dst, src, bytes, direction));
      hip.check(hip.hipDeviceSynchronizeFn());
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      if (seconds <= 0) throw std::runtime_error("Invalid HIP transfer timing");
      return bytes * repeats / (1e9 * seconds);
    };
    const auto rx = rate(device, host, hipMemcpyHostToDevice);
    std::memset(host, 0, bytes);
    const auto tx = rate(host, device, hipMemcpyDeviceToHost);
    auto data = static_cast<unsigned char*>(host);
    if (!std::all_of(data, data + bytes, [](auto v) { return v == 0x5a; }))
      throw std::runtime_error("HIP transfer verification failed");
    std::ostringstream result;
    result << std::fixed << std::setprecision(2) << "RX " << rx << " GB/s  TX " << tx << " GB/s";
    return {true, result.str(), rx, tx};
  }

  hipFunction_t compile(BenchMetric test, int index) {
    const bool memory = vram::isMemory(test);
    hipDeviceProp_tR0600 props{};
    hip.check(hip.hipGetDevicePropertiesR0600Fn(&props, index));
    const std::string arch = props.gcnArchName;
    const auto target = "--gpu-architecture=" + arch;
    const auto mode = std::string("-D") + bench::metricName(test);
    const char* options[] = {target.c_str(), mode.c_str(), "-DMIXED_SIGN"};
    const bool mixed = arch.starts_with("gfx11") || arch.starts_with("gfx12");
    const auto source = memory ? vram::kernel : kernel;
    if (hip.hiprtcCreateProgramFn(&program, source, "aiz.hip", 0, nullptr, nullptr) != HIPRTC_SUCCESS)
      throw std::runtime_error("Cannot create HIPRTC program");
    if (hip.hiprtcCompileProgramFn(program, memory ? 1 : (mixed ? 3 : 2), options) != HIPRTC_SUCCESS) {
      size_t size = 0;
      hip.hiprtcGetProgramLogSizeFn(program, &size);
      std::vector<char> log(size + 1);
      if (size) hip.hiprtcGetProgramLogFn(program, log.data());
      throw std::runtime_error("HIPRTC " + arch + ": " + std::string(log.data()).substr(0, 240));
    }
    size_t size = 0;
    if (hip.hiprtcGetCodeSizeFn(program, &size) != HIPRTC_SUCCESS || !size)
      throw std::runtime_error("No compiled HIP code");
    std::vector<char> code(size);
    if (hip.hiprtcGetCodeFn(program, code.data()) != HIPRTC_SUCCESS)
      throw std::runtime_error("Cannot retrieve HIP code");
    hip.check(hip.hipModuleLoadDataFn(&module, code.data()));
    hipFunction_t function{};
    hip.check(hip.hipModuleGetFunctionFn(&function, module, memory ? "bandwidth" : "compute"));
    return function;
  }

  void launch(hipFunction_t function, void** args) {
    hip.check(hip.hipModuleLaunchKernelFn(function, bench::workItems / 128, 1, 1, 128, 1, 1, 0, nullptr, args, nullptr));
  }

  double measure(hipFunction_t function, void** args) {
    hip.check(hip.hipEventCreateFn(&startEvent));
    hip.check(hip.hipEventCreateFn(&stopEvent));
    for (int i = 0; i < bench::warmups; ++i) launch(function, args);
    hip.check(hip.hipEventRecordFn(startEvent, nullptr));
    for (int i = 0; i < bench::repeats; ++i) launch(function, args);
    hip.check(hip.hipEventRecordFn(stopEvent, nullptr));
    hip.check(hip.hipEventSynchronizeFn(stopEvent));
    float ms = 0;
    hip.check(hip.hipEventElapsedTimeFn(&ms, startEvent, stopEvent));
    return ms * 1e-3;
  }

  BenchResult memory(BenchMetric test, int index) {
    const auto function = compile(test, index);
    vram::Plan plan(test);
    hip.check(hip.allocate(&device, plan.bytes()));
    hip.check(hip.allocate(&scratch, plan.scratchBytes()));
    auto mode = vram::write;
    void* args[]{&device, &scratch, &mode, &plan.passes};
    if (plan.mode != vram::write) launch(function, args);
    mode = plan.mode;
    const auto seconds = measure(function, args);
    vram::Samples samples{};
    const auto* buffer = static_cast<const unsigned char*>(mode == vram::write ? device : scratch);
    for (std::size_t i = 0; i < samples.size(); ++i) {
      hip.check(hip.hipMemcpyFn(samples[i].data(), buffer + plan.sampleOffset(i), sizeof(samples[i]),
                                hipMemcpyDeviceToHost));
    }
    return vram::result(plan, seconds, samples);
  }

  BenchResult compute(BenchMetric test, int index) {
    const auto function = compile(test, index);
    hip.check(hip.allocate(&device, bench::workItems * sizeof(std::uint32_t)));
    auto count = bench::iterations;
    auto factor = bench::multiplier(test);
    void* args[]{&device, &count, &factor};
    const auto seconds = measure(function, args);
    bench::Sample sample{};
    hip.check(hip.hipMemcpyFn(sample.data(), device, sizeof(sample), hipMemcpyDeviceToHost));
    return bench::computeResult(test, seconds, sample, false);
  }
};

class HipBenchmark final : public IBenchmark {
  BenchMetric test_;
  std::string slot_;

  static const Hip& api() {
    static const Hip instance;
    return instance;
  }

public:
  HipBenchmark(BenchMetric test, std::string slot) : test_(test), slot_(std::move(slot)) {}
  std::string name() const override {
    if (test_ == BenchMetric::Pcie) return "HIP PCIe bandwidth";
    auto title = std::string("HIP ") + bench::metricName(test_);
    if (!vram::isMemory(test_)) title += bench::integer(test_) ? " dot" : " FMA";
    return title;
  }
  bool isAvailable() const override {
    int index = -1;
    return !slot_.empty() && api().available(test_) &&
           api().hipDeviceGetByPCIBusIdFn(&index, slot_.c_str()) == hipSuccess && index >= 0;
  }
  BenchResult run() override {
    if (!isAvailable()) return {false, "HIP runtime, compiler or GPU unavailable"};
    const auto& hip = api();
    try {
      int index = -1;
      hip.check(hip.hipDeviceGetByPCIBusIdFn(&index, slot_.c_str()));
      Run run{hip};
      hip.check(hip.hipGetDeviceFn(&run.previous));
      hip.check(hip.hipSetDeviceFn(index));
      if (vram::isMemory(test_)) return run.memory(test_, index);
      return test_ == BenchMetric::Pcie ? run.pcie() : run.compute(test_, index);
    } catch (const std::exception& e) {
      return {false, e.what()};
    }
  }
};

}  // namespace

GpuBenchmarks makeHipBenchmarks(const std::string& pciSlot) {
  GpuBenchmarks result;
  for (auto metric : {BenchMetric::Pcie, BenchMetric::VramRead, BenchMetric::VramWrite, BenchMetric::VramCopy,
                      BenchMetric::Fp16, BenchMetric::Fp32, BenchMetric::Fp64, BenchMetric::Int8, BenchMetric::Int4}) {
    result.push_back({metric, "HIP", std::make_unique<HipBenchmark>(metric, pciSlot)});
  }
  return result;
}

}  // namespace aiz
