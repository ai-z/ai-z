#include <aiz/bench/bench.h>

#ifdef AI_Z_ENABLE_CUDA

#include "gpu_memory.h"
#include "gpu_matrix.h"
#include "gpu_identity.h"
#include <aiz/platform/dynlib.h>
#include <aiz/dyn/cuda.h>

#include <sstream>
#include <stdexcept>

namespace aiz {
namespace {
namespace cu = dyn::cuda;
namespace vram = bench::vram;

void check(cu::CUresult result, const char* operation) {
  if (result != cu::CUDA_SUCCESS)
    throw std::runtime_error(std::string(operation) + ": " + cu::errToString(result));
}

// Generate the same four independent recurrences for each precision. Only
// the native FP16 path requires sm_53. The fallback rounds every step to half.
void emitFloat(std::ostringstream& ptx, BenchMetric metric, bool emulated) {
  const bool half = metric == BenchMetric::Fp16;
  const bool fp64 = metric == BenchMetric::Fp64;
  const char* type = fp64 ? "f64" : half && !emulated ? "f16" : "f32";
  ptx << "  .reg ." << type << " x<4>, step<4>, scale;\n"
      << "  .reg .f32 factor, v<4>;\n"
      << "  .reg .b16 tmp;\n"
      << "  ld.param.f32 factor, [multiplier];\n"
      << "  and.b32 base, id, 3;\n";
  if (fp64) ptx << "  cvt.f64.f32 scale, factor;\n";
  else if (half && !emulated) ptx << "  cvt.rn.f16.f32 scale, factor;\n";
  else ptx << "  mov.f32 scale, factor;\n";
  for (int i = 0; i < 4; ++i) {
    ptx << "  add.u32 seed, base, " << i << ";\n"
        << "  cvt.rn." << type << ".u32 x" << i << ", seed;\n"
        << "  add.u32 seed, seed, 1;\n"
        << "  cvt.rn." << type << ".u32 step" << i << ", seed;\n";
  }
  ptx << "LOOP:\n";
  for (int i = 0; i < 4; ++i) {
    ptx << "  fma.rn." << type << " x" << i << ", x" << i << ", scale, step" << i << ";\n";
    if (emulated)
      ptx << "  cvt.rn.f16.f32 tmp, x" << i << ";\n  cvt.f32.f16 x" << i << ", tmp;\n";
  }
  ptx << "  sub.u32 n, n, 1;\n  setp.ne.u32 more, n, 0;\n  @more bra LOOP;\n";
  for (int i = 0; i < 4; ++i) {
    const char* convert = fp64 ? "cvt.rn.f32.f64" : half && !emulated ? "cvt.f32.f16" : "mov.f32";
    ptx << "  " << convert << " v" << i << ", x" << i << ";\n";
    if (fp64) {
      ptx << "  cvt.f64.f32 scale, v" << i << ";\n"
          << "  sub.rn.f64 x" << i << ", x" << i << ", scale;\n"
          << "  cvt.rn.f32.f64 v" << i << ", x" << i << ";\n";
    }
  }
  ptx << R"ptx(
  add.rn.f32 v0, v0, v1;
  add.rn.f32 v0, v0, v2;
  add.rn.f32 v0, v0, v3;
  mov.b32 result, v0;
)ptx";
}

void emitDot(std::ostringstream& ptx, BenchMetric metric, bool emulated) {
  ptx << R"ptx(
  .reg .b32 a, b, x, y;
  mul.lo.u32 a, id, 2654435761;
  xor.b32 a, a, 0x1234abcd;
  mul.lo.u32 b, id, 2246822519;
  xor.b32 b, b, 0x0f1e2d3c;
  mov.s32 result, 1;
LOOP:
)ptx";
  if (!emulated) {
    ptx << "  dp4a.s32.s32 result, a, b, result;\n";
  } else {
    // Sign-extend each packed input before multiplying and accumulating.
    const int bits = metric == BenchMetric::Int4 ? 4 : 8;
    for (int j = 0; j < 32; j += bits) {
      ptx << "  bfe.s32 x, a, " << j << ", " << bits << ";\n"
          << "  bfe.s32 y, b, " << j << ", " << bits << ";\n"
          << "  mad.lo.s32 result, x, y, result;\n";
    }
  }
  ptx << R"ptx(
  xor.b32 a, a, result;
  shl.b32 x, a, 1;
  shr.u32 y, a, 31;
  or.b32 a, x, y;
  shl.b32 x, b, 3;
  shr.u32 y, b, 29;
  or.b32 b, x, y;
  sub.u32 n, n, 1;
  setp.ne.u32 more, n, 0;
  @more bra LOOP;
)ptx";
}

constexpr char memoryPtx[] = R"ptx(
.version 6.0
.target sm_30
.address_size 64
.visible .entry compute(.param .u64 data, .param .u64 dst, .param .u32 mode, .param .u32 passes) {
  .reg .pred more, writing, reading;
  .reg .u32 i, n, op, stride, block, threads, thread, x, y, z, w, sx, sy, sz, sw;
  .reg .u64 src, outptr, offset, step;
  ld.param.u64 src, [data];
  ld.param.u64 outptr, [dst];
  ld.param.u32 op, [mode];
  ld.param.u32 n, [passes];
  mov.u32 block, %ctaid.x;
  mov.u32 threads, %ntid.x;
  mov.u32 thread, %tid.x;
  mad.lo.u32 i, block, threads, thread;
  mov.u32 stride, %nctaid.x;
  mul.lo.u32 stride, stride, threads;
  mul.wide.u32 offset, i, 16;
  mul.wide.u32 step, stride, 16;
  add.u64 src, src, offset;
  add.u64 outptr, outptr, offset;
  setp.eq.u32 writing, op, 0;
  @writing bra WRITE;
  setp.eq.u32 reading, op, 1;
  @reading bra READ;
COPY:
  ld.global.v4.u32 {x,y,z,w}, [src];
  st.global.v4.u32 [outptr], {x,y,z,w};
  add.u64 src, src, step;
  add.u64 outptr, outptr, step;
  sub.u32 n, n, 1;
  setp.ne.u32 more, n, 0;
  @more bra COPY;
  ret;
WRITE:
  mad.lo.u32 x, i, 2654435761, 1;
  mad.lo.u32 y, i, 2246822519, 3;
  mad.lo.u32 z, i, 3266489917, 5;
  mad.lo.u32 w, i, 668265263, 7;
  st.global.v4.u32 [src], {x,y,z,w};
  add.u32 i, i, stride;
  add.u64 src, src, step;
  sub.u32 n, n, 1;
  setp.ne.u32 more, n, 0;
  @more bra WRITE;
  ret;
READ:
  mov.u32 sx, 0;
  mov.u32 sy, 0;
  mov.u32 sz, 0;
  mov.u32 sw, 0;
SUM:
  ld.global.v4.u32 {x,y,z,w}, [src];
  add.u32 sx, sx, x;
  add.u32 sy, sy, y;
  add.u32 sz, sz, z;
  add.u32 sw, sw, w;
  add.u64 src, src, step;
  sub.u32 n, n, 1;
  setp.ne.u32 more, n, 0;
  @more bra SUM;
  st.global.v4.u32 [outptr], {sx,sy,sz,sw};
  ret;
}
)ptx";

std::string makePtx(BenchMetric metric, bool emulated) {
  if (vram::isMemory(metric)) return memoryPtx;
  int sm = 30;
  if (!emulated && metric == BenchMetric::Fp16) sm = 53;
  if (!emulated && metric == BenchMetric::Int8) sm = 61;
  std::ostringstream ptx;
  ptx << ".version 6.0\n.target sm_" << sm << R"ptx(
.address_size 64
.visible .entry compute(.param .u64 output, .param .u32 iterations, .param .f32 multiplier) {
  .reg .pred more;
  .reg .u32 id, block, threads, thread, n, base, seed;
  .reg .b32 result;
  .reg .u64 address, offset;
  ld.param.u64 address, [output];
  ld.param.u32 n, [iterations];
  mov.u32 block, %ctaid.x;
  mov.u32 threads, %ntid.x;
  mov.u32 thread, %tid.x;
  mad.lo.u32 id, block, threads, thread;
)ptx";
  if (bench::integer(metric)) emitDot(ptx, metric, emulated);
  else emitFloat(ptx, metric, emulated);
  ptx << R"ptx(
  mul.wide.u32 offset, id, 4;
  add.u64 address, address, offset;
  st.global.b32 [address], result;
  ret;
}
)ptx";
  return ptx.str();
}

// Only the GEMM rows need cuBLAS. Keep its lifetime longer than the
// handles and use the CUDA 11+ cublasGemmEx compute-type ABI.
struct Blas {
#if defined(AI_Z_PLATFORM_WINDOWS)
  std::unique_ptr<platform::DynamicLibrary> lib = platform::loadLibrary(
      {"cublas64_13.dll", "cublas64_12.dll", "cublas64_11.dll"});
#else
  std::unique_ptr<platform::DynamicLibrary> lib = platform::loadLibrary(
      {"libcublas.so.13", "libcublas.so.12", "libcublas.so.11"});
#endif
  int (*create)(void**){};
  int (*destroy)(void*){};
  int (*setStream)(void*, cu::CUstream){};
  int (*getVersion)(void*, int*){};
  int (*gemm)(void*, int, int, int, int, int, const void*, const void*, int, int,
              const void*, int, int, const void*, void*, int, int, int, int){};
  bool ready = lib && lib->loadSymbol("cublasCreate_v2", create) && lib->loadSymbol("cublasDestroy_v2", destroy) &&
               lib->loadSymbol("cublasSetStream_v2", setStream) && lib->loadSymbol("cublasGemmEx", gemm);
  Blas() {
    if (lib) lib->loadSymbol("cublasGetVersion_v2", getVersion);
  }
  static void check(int status) {
    if (status) throw std::runtime_error("cuBLAS error " + std::to_string(status));
  }
};

const Blas& blas() {
  static const Blas instance;
  return instance;
}

struct Run {
  const cu::Api& api;
  cu::CUcontext context{};
  cu::CUmodule module{};
  cu::CUdeviceptr output{}, scratch{};
  cu::CUstream stream{};
  cu::CUdeviceptr right{};
  void* pinned{};
  void* handle{};
  cu::CUevent start{}, stop{};

  ~Run() {
    if (handle) blas().destroy(handle);
    if (right) api.cuMemFree_v2(right);
    if (pinned) api.cuMemFreeHost(pinned);
    if (start) api.cuEventDestroy_v2(start);
    if (stop) api.cuEventDestroy_v2(stop);
    if (stream) api.cuStreamDestroy_v2(stream);
    if (scratch) api.cuMemFree_v2(scratch);
    if (output) api.cuMemFree_v2(output);
    if (module) api.cuModuleUnload(module);
    if (context) api.cuCtxDestroy_v2(context);
  }

  template <class Launch>
  bench::KernelTiming time(cu::CUdeviceptr destination, Launch launch) {
    return bench::measureKernels([&](int dispatches) {
      check(api.cuEventRecord(start, stream), "cuEventRecord");
      for (int i = 0; i < dispatches; ++i) launch();
      check(api.cuEventRecord(stop, stream), "cuEventRecord");
      check(api.cuEventSynchronize(stop), "cuEventSynchronize");
      float ms = 0;
      check(api.cuEventElapsedTime(&ms, start, stop), "cuEventElapsedTime");
      return ms * 1e-3;
    }, [&] {
      check(api.cuMemsetD32Async(destination, bench::unwritten, 1, stream), "cuMemsetD32Async");
    });
  }

  BenchResult gemm(BenchMetric metric) {
    const bench::matrix::Plan plan{metric, 0, metric == BenchMetric::GemmInt8};
    const auto& lib = blas();
    Blas::check(lib.create(&handle));
    Blas::check(lib.setStream(handle, stream));
    check(api.cuMemHostAlloc(&pinned, plan.n * plan.n * plan.bytes(), 0), "cuMemHostAlloc");
    auto upload = [&](cu::CUdeviceptr& dst, const std::vector<uint8_t>& data) {
      check(api.cuMemAlloc_v2(&dst, data.size()), "cuMemAlloc");
      std::memcpy(pinned, data.data(), data.size());
      check(api.cuMemcpyHtoDAsync_v2(dst, pinned, data.size(), stream), "cuMemcpyHtoDAsync");
      check(api.cuStreamSynchronize(stream), "cuStreamSynchronize");
    };
    upload(scratch, plan.input(true));
    upload(right, plan.input(false));
    check(api.cuMemAlloc_v2(&output, plan.n * plan.n * sizeof(uint32_t)), "cuMemAlloc");
    // INT8 uses the cuBLAS regular-layout integer tensor-core path (TN).
    constexpr int fp16 = 2, bf16 = 14, i8 = 3, fp32 = 0, i32 = 10, compute32f = 68, compute32i = 72;
    const int input = plan.integer() ? i8 : metric == BenchMetric::GemmFp16 ? fp16 : bf16;
    const auto timing = time(output, [&] {
      plan.multiply([&](const void* alpha, const void* beta) {
        Blas::check(lib.gemm(handle, plan.transposeLeft ? 1 : 0, 0, plan.n, plan.n, plan.n, alpha,
                             reinterpret_cast<void*>(scratch), input, plan.n,
                             reinterpret_cast<void*>(right), input, plan.n, beta,
                             reinterpret_cast<void*>(output), plan.integer() ? i32 : fp32, plan.n,
                             plan.integer() ? compute32i : compute32f, -1));
      });
    });
    int version{};
    const auto library = lib.getVersion && !lib.getVersion(handle, &version)
                           ? "cuBLAS " + std::to_string(version) : "cuBLAS";
    return plan.result(timing, [&](unsigned offset) {
      uint32_t bits{};
      check(api.cuMemcpyDtoH_v2(&bits, output + offset * sizeof(bits), sizeof(bits)), "cuMemcpyDtoH");
      return bits;
    }, library);
  }

  BenchResult measure(unsigned index, BenchMetric metric) {
    cu::CUdevice device{};
    check(api.cuDeviceGet(&device, static_cast<int>(index)), "cuDeviceGet");
    check(api.cuCtxCreate_v2(&context, 0, device), "cuCtxCreate");
    check(api.cuStreamCreate(&stream, cu::CU_STREAM_NON_BLOCKING), "cuStreamCreate");
    check(api.cuEventCreate(&start, cu::CU_EVENT_DEFAULT), "cuEventCreate");
    check(api.cuEventCreate(&stop, cu::CU_EVENT_DEFAULT), "cuEventCreate");

    if (bench::matrix::isGemm(metric)) return gemm(metric);
    char log[4096]{};
    auto load = [&](bool emulated) {
      const auto ptx = makePtx(metric, emulated);
      cu::CUjit_option keys[]{cu::CU_JIT_ERROR_LOG_BUFFER, cu::CU_JIT_ERROR_LOG_BUFFER_SIZE_BYTES};
      void* values[]{log, reinterpret_cast<void*>(sizeof(log))};
      return api.cuModuleLoadDataEx(&module, ptx.c_str(), 2, keys, values);
    };
    bool emulated = metric == BenchMetric::Int4;
    auto result = load(emulated);
    if (result != cu::CUDA_SUCCESS && (metric == BenchMetric::Fp16 || metric == BenchMetric::Int8)) {
      emulated = true;
      result = load(true);
    }
    if (result != cu::CUDA_SUCCESS)
      return {false, "CUDA JIT: " + cu::errToString(result) + " " + log};
    cu::CUfunction kernel{};
    check(api.cuModuleGetFunction(&kernel, module, "compute"), "cuModuleGetFunction");
    const bool memory = vram::isMemory(metric);
    vram::Plan plan(metric);
    if (memory) {
      plan = vram::allocateBuffers(metric, output, scratch, [&](auto& ptr, std::size_t bytes) {
        const auto status = api.cuMemAlloc_v2(&ptr, bytes);
        if (status == cu::CUDA_ERROR_OUT_OF_MEMORY) return false;
        check(status, "cuMemAlloc");
        return true;
      }, [&](auto ptr) { check(api.cuMemFree_v2(ptr), "cuMemFree"); });
    } else {
      check(api.cuMemAlloc_v2(&output, bench::workItems * sizeof(uint32_t)), "cuMemAlloc");
    }
    auto count = bench::iterations;
    auto factor = bench::multiplier(metric);
    void* arithmeticArgs[]{&output, &count, &factor};
    auto mode = vram::write;
    void* memoryArgs[]{&output, &scratch, &mode, &plan.passes};
    auto launch = [&] {
      check(api.cuLaunchKernel(kernel, bench::workItems / 128, 1, 1, 128, 1, 1, 0, stream,
                               memory ? memoryArgs : arithmeticArgs, nullptr), "cuLaunchKernel");
    };
    if (memory && plan.mode != vram::write) {
      launch();  // Seed the source on the same stream before warmup.
      mode = plan.mode;
    }
    if (metric == BenchMetric::Fp16) {
      count = 1;
      factor = bench::halfProbeFactor;
      launch();
      check(api.cuStreamSynchronize(stream), "cuStreamSynchronize");
      uint32_t bits{};
      check(api.cuMemcpyDtoH_v2(&bits, output, sizeof(bits)), "cuMemcpyDtoH");
      if (!bench::halfProbeVerified(bits)) return {false, "CUDA FP16 rounding verification failed"};
      count = bench::iterations;
      factor = bench::multiplier(metric);
    }
    const auto timing = time(memory && mode != vram::write ? scratch : output, launch);
    if (memory) {
      vram::Samples samples{};
      const auto buffer = mode == vram::write ? output : scratch;
      for (std::size_t i = 0; i < samples.size(); ++i) {
        check(api.cuMemcpyDtoH_v2(samples[i].data(), buffer + plan.sampleOffset(i), sizeof(samples[i])),
              "cuMemcpyDtoH");
      }
      return vram::result(plan, timing, samples);
    }
    bench::Sample sample{};
    for (std::size_t i = 0; i < sample.size(); ++i) {
      check(api.cuMemcpyDtoH_v2(&sample[i], output + bench::sampleId(i) * sizeof(sample[i]), sizeof(sample[i])),
            "cuMemcpyDtoH");
    }
    return bench::computeResult(metric, timing, sample, emulated);
  }
};

class CudaCompute final : public IBenchmark {
  unsigned index_;
  BenchMetric metric_;

public:
  CudaCompute(unsigned index, BenchMetric metric) : index_(index), metric_(metric) {}
  std::string name() const override { return std::string(bench::matrix::isGemm(metric_) ? "CUDA cuBLAS " : "CUDA ") + bench::metricName(metric_); }

  bool isAvailable() const override {
    const auto* api = cu::api(nullptr);
    int n = 0;
    if (!api || api->cuDeviceGetCount(&n) != cu::CUDA_SUCCESS || n <= 0 || index_ >= static_cast<unsigned>(n)) return false;
    return !bench::matrix::isGemm(metric_) || unavailableReason().empty();
  }

  std::string unavailableReason() const override {
    if (!bench::matrix::isGemm(metric_)) return {};
    const auto* api = cu::api(nullptr);
    cu::CUdevice dev{};
    int major = 0, minor = 0;
    // CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR/MINOR.
    if (!api || !api->cuDeviceGetAttribute || index_ == bench::noGpu ||
        api->cuDeviceGet(&dev, static_cast<int>(index_)) ||
        api->cuDeviceGetAttribute(&major, 75, dev) || api->cuDeviceGetAttribute(&minor, 76, dev))
      return "No matching CUDA GPU with known compute capability";
    const int minimum = metric_ == BenchMetric::GemmBf16 ? 80 : metric_ == BenchMetric::GemmInt8 ? 61 : 53;
    if (major * 10 + minor < minimum) return "Unsupported CUDA matrix type";
    return blas().ready ? "" : "cuBLAS 11+ unavailable";
  }

  BenchResult run() override {
    std::string err;
    const auto* api = cu::api(&err);
    if (!api) return {false, err};
    try {
      if (const auto why = unavailableReason(); !why.empty()) return {false, why};
      return Run{*api}.measure(index_, metric_);
    } catch (const std::runtime_error& error) {
      return {false, error.what()};
    }
  }
};

}  // namespace

std::unique_ptr<IBenchmark> makeGpuComputeCudaBackend(unsigned index, BenchMetric metric) {
  return std::make_unique<CudaCompute>(index, metric);
}

}  // namespace aiz

#endif  // AI_Z_ENABLE_CUDA
