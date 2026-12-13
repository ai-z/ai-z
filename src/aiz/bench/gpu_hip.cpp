#include "gpu_benchmarks.h"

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

enum class Test { Pcie, Fp16, Fp32, Fp64, Int4, Int8 };
constexpr const char* titles[] = {"HIP PCIe bandwidth", "HIP FP16 FMA", "HIP FP32 FMA",
                                  "HIP FP64 FMA", "HIP INT4 dot", "HIP INT8 dot"};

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

  bool available(Test test) const {
    if (!hipDeviceGetByPCIBusIdFn || !hipGetDeviceFn || !hipSetDeviceFn || !hipGetErrorStringFn ||
        !allocate || !hipFreeFn || !hipMemcpyFn) return false;
    if (test == Test::Pcie) return pinned && hipHostFreeFn && hipDeviceSynchronizeFn;
    return hipGetDevicePropertiesR0600Fn && hipModuleLoadDataFn && hipModuleUnloadFn &&
           hipModuleGetFunctionFn && hipModuleLaunchKernelFn && hipDeviceSynchronizeFn &&
           hiprtcCreateProgramFn && hiprtcDestroyProgramFn && hiprtcCompileProgramFn &&
           hiprtcGetCodeSizeFn && hiprtcGetCodeFn && hiprtcGetProgramLogSizeFn && hiprtcGetProgramLogFn;
  }

  void check(hipError_t status) const {
    if (status != hipSuccess) throw std::runtime_error(hipGetErrorStringFn(status));
  }
};

// Four independent accumulators per work item. The runtime multiplier prevents
// constant folding. Packed signed dots perform 8 (INT4) or 4 (INT8) MACs.
constexpr char kernel[] = R"HIP(
#if TEST == 1
using T = _Float16;
#define STEP(a,b,c) __builtin_fmaf16(a,b,c)
#elif TEST == 2
using T = float;
#define STEP(a,b,c) __builtin_fmaf(a,b,c)
#elif TEST == 3
using T = double;
#define STEP(a,b,c) __builtin_fma(a,b,c)
#elif TEST == 4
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

extern "C" __global__ void compute(float* out, int factor, int iterations) {
  const unsigned i = blockIdx.x * blockDim.x + threadIdx.x;
  T v[4];
  #pragma unroll
  for (int j = 0; j < 4; ++j) v[j] = T(j + (i & 3));
  #pragma unroll 16
  for (int k = 0; k < iterations; ++k) {
    #pragma unroll
    for (int j = 0; j < 4; ++j) {
#if TEST <= 3
      v[j] = STEP(v[j], T(factor), T(j + 1 + (i & 3)));
#else
      v[j] = STEP(T(factor + j + (i & 3)), factor, v[j]);
#endif
    }
  }
  out[i] = float(v[0]) + float(v[1]) + float(v[2]) + float(v[3]);
}
)HIP";

struct Run {
  const Hip& hip;
  int previous = -1;
  void* device = nullptr;
  void* host = nullptr;
  hiprtcProgram program = nullptr;
  hipModule_t module = nullptr;

  ~Run() {
    if (module) (void)hip.hipModuleUnloadFn(module);
    if (program) (void)hip.hiprtcDestroyProgramFn(&program);
    if (device) (void)hip.hipFreeFn(device);
    if (host) (void)hip.hipHostFreeFn(host);
    if (previous >= 0) (void)hip.hipSetDeviceFn(previous);
  }

  std::string pcie() {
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
    return result.str();
  }

  std::string compute(Test test, int index) {
    hipDeviceProp_tR0600 props{};
    hip.check(hip.hipGetDevicePropertiesR0600Fn(&props, index));
    const std::string arch = props.gcnArchName;
    const auto target = "--gpu-architecture=" + arch;
    const auto mode = "-DTEST=" + std::to_string(static_cast<int>(test));
    const char* options[] = {target.c_str(), mode.c_str(), "-DMIXED_SIGN"};
    const bool mixed = arch.starts_with("gfx11") || arch.starts_with("gfx12");
    if (hip.hiprtcCreateProgramFn(&program, kernel, "aiz.hip", 0, nullptr, nullptr) != HIPRTC_SUCCESS)
      throw std::runtime_error("Cannot create HIPRTC program");
    if (hip.hiprtcCompileProgramFn(program, mixed ? 3 : 2, options) != HIPRTC_SUCCESS) {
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
    hip.check(hip.hipModuleGetFunctionFn(&function, module, "compute"));
    constexpr unsigned count = 1u << 19;
    int iterations = 256;
    int factor = test == Test::Int4 ? 0x11111111 : test == Test::Int8 ? 0x01010101 : 1;
    const int lanes = test == Test::Int4 ? 8 : test == Test::Int8 ? 4 : 1;
    hip.check(hip.allocate(&device, count * sizeof(float)));
    void* args[] = {&device, &factor, &iterations};
    const auto launch = [&]() {
      hip.check(hip.hipModuleLaunchKernelFn(function, count / 256, 1, 1, 256, 1, 1, 0, nullptr, args, nullptr));
    };
    launch();
    hip.check(hip.hipDeviceSynchronizeFn());
    constexpr int repeats = 32;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < repeats; ++i) launch();
    hip.check(hip.hipDeviceSynchronizeFn());
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    float values[4]{};
    hip.check(hip.hipMemcpyFn(values, device, sizeof(values), hipMemcpyDeviceToHost));
    for (int i = 0; i < 4; ++i) {
      const int initial = 6 + 4 * i;
      if (values[i] != initial + iterations * (initial + 4 * lanes))
        throw std::runtime_error("HIP arithmetic verification failed");
    }
    const double ops = static_cast<double>(count) * repeats * iterations * 4 * lanes * 2;
    std::ostringstream result;
    result << std::fixed << std::setprecision(2) << ops / (seconds * 1e9)
           << (lanes == 1 ? " GFLOPS" : " GOPS");
    return result.str();
  }
};

class HipBenchmark final : public IBenchmark {
  Test test_;
  std::string slot_;

  static const Hip& api() {
    static const Hip instance;
    return instance;
  }

public:
  HipBenchmark(Test test, std::string slot) : test_(test), slot_(std::move(slot)) {}
  std::string name() const override { return titles[static_cast<int>(test_)]; }
  bool isAvailable() const override { return !slot_.empty() && api().available(test_); }
  BenchResult run() override {
    if (!isAvailable()) return {false, "HIP runtime, compiler or GPU unavailable"};
    const auto& hip = api();
    try {
      int index = -1;
      hip.check(hip.hipDeviceGetByPCIBusIdFn(&index, slot_.c_str()));
      Run run{hip};
      hip.check(hip.hipGetDeviceFn(&run.previous));
      hip.check(hip.hipSetDeviceFn(index));
      return {true, test_ == Test::Pcie ? run.pcie() : run.compute(test_, index)};
    } catch (const std::exception& e) {
      return {false, e.what()};
    }
  }
};

}  // namespace

GpuBenchmarks makeHipBenchmarks(const std::string& pciSlot) {
  GpuBenchmarks result;
  for (auto test : {Test::Pcie, Test::Fp16, Test::Fp32, Test::Fp64, Test::Int4, Test::Int8})
    result.push_back(std::make_unique<HipBenchmark>(test, pciSlot));
  return result;
}

}  // namespace aiz
