#include <aiz/bench/bench.h>

#ifdef AI_Z_ENABLE_OPENCL

#include "gpu_devices.h"
#include "opencl_helpers.h"
#include "gpu_memory.h"
#include "gpu_memory_kernel.h"
#include "matmul_workload.h"

#include <CL/cl.h>
#if __has_include(<CL/cl_ext.h>)
#include <CL/cl_ext.h>
#endif

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace aiz {
namespace {
namespace vram = bench::vram;

constexpr char source[] = R"CLC(
#if defined(FP16) && !defined(EMULATE)
#pragma OPENCL EXTENSION cl_khr_fp16 : enable
typedef half4 T;
#define CONVERT convert_half4
#elif defined(FP64)
#pragma OPENCL EXTENSION cl_khr_fp64 : enable
typedef double4 T;
#define CONVERT convert_double4
#else
typedef float4 T;
#define CONVERT convert_float4
#endif

__kernel void compute(__global uint *out, uint iterations, float factor) {
  uint id = get_global_id(0);
#if defined(INT4) || defined(INT8)
#ifdef INT4
  const uint bits = 4;
#else
  const uint bits = 8;
#endif
  uint a = (id * 2654435761u) ^ 0x1234abcdu;
  uint b = (id * 2246822519u) ^ 0x0f1e2d3cu;
  int acc = 1;
  for (uint i = 0; i < iterations; ++i) {
#ifdef DOT8
    acc += dot_4x8packed_ss_int(a, b);
#else
    #pragma unroll
    for (uint j = 0; j < 32; j += bits) {
      // Move the signed lane to the top before the arithmetic right shift.
      int x = as_int(a << (32 - bits - j)) >> (32 - bits);
      int y = as_int(b << (32 - bits - j)) >> (32 - bits);
      acc += x * y;
    }
#endif
    a = rotate(a ^ as_uint(acc), 1u);
    b = rotate(b, 3u);
  }
  out[id] = as_uint(acc);
#else
  T x = CONVERT((uint4)(0, 1, 2, 3) + (id & 3u));
  T step = x + (T)1;
  T scale = CONVERT((float4)factor);
#ifdef UNROLL_FMA
#pragma unroll 16
#endif
  for (uint i = 0; i < iterations; ++i) {
    x = fma(x, scale, step);
#ifdef EMULATE
    // OpenCL 1.2 supports half storage even without half arithmetic.
    ushort tmp[4];
    vstore_half4_rte(x, 0, (__private half*)tmp);
    x = vload_half4(0, (__private half*)tmp);
#endif
  }
#ifdef FP64
  x -= convert_double4(convert_float4(x));
#endif
  float4 v = convert_float4(x);
  out[id] = as_uint(v.x + v.y + v.z + v.w);
#endif
}
)CLC";

// One workgroup reduces one output dot product, including for single-row
// decode. The host packs each weight column contiguously outside timing.
constexpr char projectionSource[] = R"cl(
__kernel void projection(__global float* activations, __global const float* weights,
                         uint depth, uint cols, uint tileCols, uint inputBase,
                         uint outputBase, uint weightBase) {
  const uint id = get_group_id(0), lane = get_local_id(0);
  const uint row = id / tileCols, col = id % tileCols;
  __local float partial[64];
  float sum = 0.0f;
  for (uint k = lane; k < depth; k += 64)
    sum = fma(activations[inputBase + row * depth + k], weights[weightBase + col * depth + k], sum);
  partial[lane] = sum;
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint step = 32; step; step /= 2) {
    if (lane < step) partial[lane] += partial[lane + step];
    barrier(CLK_LOCAL_MEM_FENCE);
  }
  if (lane == 0) activations[outputBase + row * cols + col] = partial[0];
}
)cl";

using Api = dyn::opencl::Api;

struct Resources {
  const Api& cl;
  cl_context context{};
  cl_command_queue queue{};
  cl_program program{};
  cl_kernel kernel{};
  cl_mem buffer{}, scratch{}, weights{};

  ~Resources() {
    if (weights) cl.clReleaseMemObject(weights);
    if (scratch) cl.clReleaseMemObject(scratch);
    if (buffer) cl.clReleaseMemObject(buffer);
    if (kernel) cl.clReleaseKernel(kernel);
    if (program) cl.clReleaseProgram(program);
    if (queue) cl.clReleaseCommandQueue(queue);
    if (context) cl.clReleaseContext(context);
  }
};

bench::KernelTiming measure(const Resources& res, std::size_t global, const std::size_t* local,
                          cl_mem destination, std::string& err, std::size_t offset = 0) {
  const auto& cl = res.cl;
  cl_int e{};
  return bench::measureKernels([&](int dispatches) {
    if (!err.empty()) return 0.0;
    cl_event first{}, last{};
    for (int i = 0; i < dispatches; ++i) {
      auto* event = i == 0 ? &first : i == dispatches - 1 ? &last : nullptr;
      e = cl.clEnqueueNDRangeKernel(res.queue, res.kernel, 1, nullptr, &global, local, 0, nullptr, event);
      if (e != CL_SUCCESS) break;
    }
    if (e == CL_SUCCESS) e = cl.clWaitForEvents(1, &last);
    if (e != CL_SUCCESS) err = "OpenCL kernel batch: " + bench::clErrToString(e);
    const auto seconds = e == CL_SUCCESS ? bench::eventSeconds(cl, first, last, err) : std::nullopt;
    if (first) cl.clReleaseEvent(first);
    if (last) cl.clReleaseEvent(last);
    return seconds.value_or(0);
  }, [&] {
    e = cl.clEnqueueWriteBuffer(res.queue, destination, CL_TRUE, offset, sizeof(bench::unwritten),
                                &bench::unwritten, 0, nullptr, nullptr);
    if (e != CL_SUCCESS) err = "OpenCL output reset: " + bench::clErrToString(e);
  });
}

BenchResult runProjection(Resources& res, BenchMetric metric) {
  const auto& cl = res.cl;
  bench::MatMulWorkload work(bench::matMulPlan(metric), true);
  const auto& plan = work.plan;
  const auto inputBytes = work.a.size() * sizeof(float);
  const auto outputBytes = plan.outputSize() * sizeof(float);
  std::vector<float> output(plan.outputSize());
  cl_int e{};
  // The input and every layer output occupy disjoint ranges. Keep all
  // activations on the device until the untimed verification readback.
  res.buffer = cl.clCreateBuffer(res.context, CL_MEM_READ_WRITE, inputBytes + outputBytes, nullptr, &e);
  if (!e) e = cl.clEnqueueWriteBuffer(res.queue, res.buffer, CL_TRUE, 0, inputBytes, work.a.data(), 0, nullptr, nullptr);
  if (!e) res.weights = cl.clCreateBuffer(res.context, CL_MEM_READ_ONLY, plan.deviceWeightBytes(), nullptr, &e);
  if (!e && !plan.streamed)
    e = cl.clEnqueueWriteBuffer(res.queue, res.weights, CL_TRUE, 0, plan.weightBytes(), work.b.data(), 0, nullptr, nullptr);
  if (e) return {false, "OpenCL projection buffers: " + bench::clErrToString(e)};

  const cl_uint tileCols = plan.tileCols();
  const std::size_t lanes = 64, global = plan.rows * tileCols * lanes;
  e = cl.clSetKernelArg(res.kernel, 0, sizeof(cl_mem), &res.buffer);
  if (!e) e = cl.clSetKernelArg(res.kernel, 1, sizeof(cl_mem), &res.weights);
  if (!e) e = cl.clSetKernelArg(res.kernel, 2, sizeof(cl_uint), &plan.depth);
  if (!e) e = cl.clSetKernelArg(res.kernel, 3, sizeof(cl_uint), &plan.cols);
  if (!e) e = cl.clSetKernelArg(res.kernel, 4, sizeof(tileCols), &tileCols);
  const auto setOffsets = [&](const bench::MatMulPlan::Offsets& offsets) {
    if (!e) e = cl.clSetKernelArg(res.kernel, 5, sizeof(cl_uint), &offsets.input);
    if (!e) e = cl.clSetKernelArg(res.kernel, 6, sizeof(cl_uint), &offsets.output);
    if (!e) e = cl.clSetKernelArg(res.kernel, 7, sizeof(cl_uint), &offsets.deviceWeight);
  };
  const auto verify = [&]() -> std::string {
    const auto status = cl.clEnqueueReadBuffer(res.queue, res.buffer, CL_TRUE, inputBytes, outputBytes,
                                               output.data(), 0, nullptr, nullptr);
    if (status) return "OpenCL projection readback: " + bench::clErrToString(status);
    if (!work.verified(output.data())) return "OpenCL projection verification failed";
    return {};
  };
  if (plan.steps() == 1) {
    setOffsets(plan.offsets(0));
    if (e) return {false, "OpenCL projection arguments: " + bench::clErrToString(e)};
    std::string error;
    const auto timing = measure(res, global, &lanes, res.buffer, error, inputBytes);
    if (!error.empty()) return {false, error};
    if (const auto failure = verify(); !failure.empty()) return {false, failure};
    return work.result(timing, "OpenCL workgroup reduction, device-timed batch");
  }

  // Match the timer for both sides of each comparison. The in-order queue
  // consumes each upload before the next one reuses the same weight buffer.
  std::array<double, bench::batchCount> samples{};
  for (int pass = 0; pass <= bench::batchCount; ++pass) {
    if (pass) {
      std::fill(output.begin(), output.end(), std::numeric_limits<float>::quiet_NaN());
      e = cl.clEnqueueWriteBuffer(res.queue, res.buffer, CL_TRUE, inputBytes, outputBytes,
                                  output.data(), 0, nullptr, nullptr);
      if (e) return {false, "OpenCL projection reset: " + bench::clErrToString(e)};
    }
    const auto start = std::chrono::steady_clock::now();
    for (unsigned step = 0; !e && step < plan.steps(); ++step) {
      const auto offsets = plan.offsets(step);
      setOffsets(offsets);
      if (!e && plan.streamed)
        e = cl.clEnqueueWriteBuffer(res.queue, res.weights, CL_FALSE, 0, plan.deviceWeightBytes(),
                                    work.b.data() + offsets.hostWeight, 0, nullptr, nullptr);
      if (!e) e = cl.clEnqueueNDRangeKernel(res.queue, res.kernel, 1, nullptr, &global, &lanes, 0, nullptr, nullptr);
    }
    // Drain outstanding writes even on enqueue failure before freeing work.b.
    const auto completed = cl.clFinish(res.queue);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (e || completed) return {false, "OpenCL projection pass: " + bench::clErrToString(e ? e : completed)};
    if (!pass) continue;  // Warmup.
    if (!(seconds > 0) || !std::isfinite(seconds)) return {false, "Invalid projection timing"};
    samples[pass - 1] = seconds;
    if (const auto failure = verify(); !failure.empty()) return {false, failure};
  }
  return work.result(bench::summarizeBatches(samples, 1), "OpenCL workgroup reduction, host elapsed");
}

bool hasExtension(const Api& cl, cl_device_id dev, const std::string& extension) {
  std::size_t size = 0;
  if (cl.clGetDeviceInfo(dev, CL_DEVICE_EXTENSIONS, 0, nullptr, &size) != CL_SUCCESS || size == 0) return false;
  std::string extensions(size, '\0');
  if (cl.clGetDeviceInfo(dev, CL_DEVICE_EXTENSIONS, size, extensions.data(), nullptr) != CL_SUCCESS) return false;
  extensions.back() = ' ';
  return (" " + extensions).find(" " + extension + " ") != std::string::npos;
}

bool supportsDot8(const Api& cl, cl_device_id dev) {
#if defined(CL_DEVICE_INTEGER_DOT_PRODUCT_ACCELERATION_PROPERTIES_4x8BIT_PACKED_KHR)
  cl_device_integer_dot_product_capabilities_khr capabilities = 0;
  cl_device_integer_dot_product_acceleration_properties_khr acceleration{};
  return hasExtension(cl, dev, "cl_khr_integer_dot_product") &&
         cl.clGetDeviceInfo(dev, CL_DEVICE_INTEGER_DOT_PRODUCT_CAPABILITIES_KHR, sizeof(capabilities),
                            &capabilities, nullptr) == CL_SUCCESS &&
         (capabilities & CL_DEVICE_INTEGER_DOT_PRODUCT_INPUT_4x8BIT_PACKED_KHR) &&
         cl.clGetDeviceInfo(dev, CL_DEVICE_INTEGER_DOT_PRODUCT_ACCELERATION_PROPERTIES_4x8BIT_PACKED_KHR,
                            sizeof(acceleration), &acceleration, nullptr) == CL_SUCCESS &&
         acceleration.signed_accelerated;
#else
  return false;
#endif
}

std::uint64_t bufferLimit(const Api& cl, cl_device_id dev) {
  cl_ulong bytes = 0;
  if (cl.clGetDeviceInfo(dev, CL_DEVICE_MAX_MEM_ALLOC_SIZE, sizeof(bytes), &bytes, nullptr) != CL_SUCCESS) return 0;
  return bytes;
}

class OpenClCompute final : public IBenchmark {
  unsigned int index_;
  BenchMetric metric_;

  cl_device_id device(std::string& err) const {
    const auto& devices = bench::openClDevices().handles;
    if (index_ >= devices.size()) {
      err = "No unique matching OpenCL GPU";
      return nullptr;
    }
    const auto dev = devices[index_];
    const auto& cl = *dyn::opencl::api();
    cl_bool compiler = CL_FALSE;
    if (cl.clGetDeviceInfo(dev, CL_DEVICE_COMPILER_AVAILABLE, sizeof(compiler), &compiler, nullptr) != CL_SUCCESS ||
        !compiler) {
      err = "OpenCL compiler unavailable";
      return nullptr;
    }
    if (metric_ == BenchMetric::Fp64 && !hasExtension(cl, dev, "cl_khr_fp64")) {
      err = "OpenCL device lacks FP64 support";
      return nullptr;
    }
    if (vram::isMemory(metric_) && bufferLimit(cl, dev) < vram::minimumBytes) {
      err = "OpenCL buffer limit below 128 MiB";
      return nullptr;
    }
    if (bench::describe(metric_).category == BenchCategory::Inference) {
      std::size_t maxGroup{};
      const auto plan = bench::matMulPlan(metric_);
      if (plan.streamed && !bench::openClDevices().discreteGlobalMemory(index_)) {
        err = "Weight streaming requires a GPU with separate memory";
        return nullptr;
      }
      if (bufferLimit(cl, dev) < plan.deviceWeightBytes() ||
          cl.clGetDeviceInfo(dev, CL_DEVICE_MAX_WORK_GROUP_SIZE, sizeof(maxGroup), &maxGroup, nullptr) != CL_SUCCESS ||
          maxGroup < 64) {
        err = "Projection requires " + std::to_string(plan.deviceWeightBytes() >> 20) +
              " MiB for weights and 64 work-items per group";
        return nullptr;
      }
    }
    return dev;
  }

public:
  OpenClCompute(unsigned int index, BenchMetric metric) : index_(index), metric_(metric) {}

  std::string name() const override { return std::string("OpenCL ") + bench::metricName(metric_); }

  bool isAvailable() const override {
    std::string err;
    return device(err) != nullptr;
  }

  std::string unavailableReason() const override {
    std::string err;
    device(err);
    return err;
  }

  BenchResult run() override {
    std::string err;
    cl_device_id dev = device(err);
    if (!dev) return {false, err};
    const auto& cl = *dyn::opencl::api();
    const bool halfEmu = metric_ == BenchMetric::Fp16 && !hasExtension(cl, dev, "cl_khr_fp16");
    Resources res{cl};
    cl_int e = CL_SUCCESS;
    res.context = cl.clCreateContext(nullptr, 1, &dev, nullptr, nullptr, &e);
    if (!res.context || e != CL_SUCCESS) return {false, "clCreateContext: " + bench::clErrToString(e)};
    res.queue = bench::profilingQueue(cl, res.context, dev, e);
    if (!res.queue || e != CL_SUCCESS) return {false, "clCreateCommandQueue: " + bench::clErrToString(e)};

    const bool memory = vram::isMemory(metric_);
    const bool projection = bench::describe(metric_).category == BenchCategory::Inference;
    const char* src = projection ? projectionSource : memory ? vram::kernel : source;
    res.program = cl.clCreateProgramWithSource(res.context, 1, &src, nullptr, &e);
    if (!res.program || e != CL_SUCCESS) return {false, "clCreateProgramWithSource: " + bench::clErrToString(e)};
    // Relaxed math allowed the compiler to collapse the old constant FP32 loop.
    std::string options = memory || projection ? "" : std::string("-D") + bench::metricName(metric_);
    if (halfEmu) options += " -DEMULATE";
    // Reduce loop control and register moves on Intel without changing
    // the recurrence, its iteration count or the half-rounding fallback.
    const bool unroll = !memory && !projection && !bench::integer(metric_) && !halfEmu &&
                        bench::openClDevices().identities[index_].vendor == GpuVendor::Intel;
    bool dot8 = metric_ == BenchMetric::Int8 && supportsDot8(cl, dev);
    if (dot8 || unroll) {
      const auto tuned = options + (dot8 ? " -DDOT8 -cl-std=CL3.0" : " -DUNROLL_FMA");
      e = cl.clBuildProgram(res.program, 1, &dev, tuned.c_str(), nullptr, nullptr);
    }
    if ((!dot8 && !unroll) || e != CL_SUCCESS) {
      dot8 = false;
      e = cl.clBuildProgram(res.program, 1, &dev, options.c_str(), nullptr, nullptr);
    }
    if (e != CL_SUCCESS) {
      std::size_t size = 0;
      cl.clGetProgramBuildInfo(res.program, dev, CL_PROGRAM_BUILD_LOG, 0, nullptr, &size);
      std::string log(size, '\0');
      if (size) cl.clGetProgramBuildInfo(res.program, dev, CL_PROGRAM_BUILD_LOG, size, log.data(), nullptr);
      return {false, "clBuildProgram: " + bench::clErrToString(e) + " " + log.c_str()};
    }

    res.kernel = cl.clCreateKernel(res.program, projection ? "projection" : memory ? "bandwidth" : "compute", &e);
    if (!res.kernel || e != CL_SUCCESS) return {false, "clCreateKernel: " + bench::clErrToString(e)};
    if (projection) return runProjection(res, metric_);
    const std::size_t global = bench::workItems;
    const vram::Plan plan(metric_, memory ? bufferLimit(cl, dev) : 0);
    res.buffer = cl.clCreateBuffer(res.context, memory ? CL_MEM_READ_WRITE : CL_MEM_WRITE_ONLY,
                                   memory ? plan.bytes() : global * sizeof(cl_uint), nullptr, &e);
    if (!res.buffer || e != CL_SUCCESS) return {false, "clCreateBuffer: " + bench::clErrToString(e)};
    e = cl.clSetKernelArg(res.kernel, 0, sizeof(res.buffer), &res.buffer);
    if (e != CL_SUCCESS) return {false, "clSetKernelArg: " + bench::clErrToString(e)};
    if (memory) {
      res.scratch = cl.clCreateBuffer(res.context, CL_MEM_WRITE_ONLY, plan.scratchBytes(), nullptr, &e);
      if (!res.scratch || e != CL_SUCCESS) return {false, "clCreateBuffer: " + bench::clErrToString(e)};
      e = cl.clSetKernelArg(res.kernel, 1, sizeof(res.scratch), &res.scratch);
      if (e == CL_SUCCESS) e = cl.clSetKernelArg(res.kernel, 3, sizeof(plan.passes), &plan.passes);
      if (e == CL_SUCCESS && plan.mode != vram::write) {
        e = cl.clSetKernelArg(res.kernel, 2, sizeof(vram::write), &vram::write);
        if (e == CL_SUCCESS)
          e = cl.clEnqueueNDRangeKernel(res.queue, res.kernel, 1, nullptr, &global, nullptr, 0, nullptr, nullptr);
        if (e != CL_SUCCESS) return {false, "OpenCL memory initialization: " + bench::clErrToString(e)};
      }
      if (e == CL_SUCCESS) e = cl.clSetKernelArg(res.kernel, 2, sizeof(plan.mode), &plan.mode);
    } else {
      if (metric_ == BenchMetric::Fp16) {
        const cl_uint one = 1;
        cl_uint bits{};
        e = cl.clSetKernelArg(res.kernel, 1, sizeof(one), &one);
        if (e == CL_SUCCESS)
          e = cl.clSetKernelArg(res.kernel, 2, sizeof(cl_float), &bench::halfProbeFactor);
        if (e == CL_SUCCESS)
          e = cl.clEnqueueNDRangeKernel(res.queue, res.kernel, 1, nullptr, &global, nullptr, 0, nullptr, nullptr);
        if (e == CL_SUCCESS)
          e = cl.clEnqueueReadBuffer(res.queue, res.buffer, CL_TRUE, 0, sizeof(bits), &bits, 0, nullptr, nullptr);
        if (e != CL_SUCCESS) return {false, "OpenCL FP16 probe: " + bench::clErrToString(e)};
        if (!bench::halfProbeVerified(bits)) return {false, "OpenCL FP16 rounding verification failed"};
      }
      const cl_float factor = bench::multiplier(metric_);
      e = cl.clSetKernelArg(res.kernel, 1, sizeof(cl_uint), &bench::iterations);
      if (e == CL_SUCCESS) e = cl.clSetKernelArg(res.kernel, 2, sizeof(factor), &factor);
    }
    if (e != CL_SUCCESS) return {false, "clSetKernelArg: " + bench::clErrToString(e)};

    const auto destination = memory && plan.mode != vram::write ? res.scratch : res.buffer;
    const auto timing = measure(res, global, nullptr, destination, err);
    if (!err.empty()) return {false, err};
    if (memory) {
      vram::Samples samples{};
      const auto buffer = plan.mode == vram::write ? res.buffer : res.scratch;
      for (std::size_t i = 0; i < samples.size(); ++i) {
        e = cl.clEnqueueReadBuffer(res.queue, buffer, CL_TRUE, plan.sampleOffset(i), sizeof(samples[i]),
                                   samples[i].data(), 0, nullptr, nullptr);
        if (e != CL_SUCCESS) return {false, "clEnqueueReadBuffer: " + bench::clErrToString(e)};
      }
      return vram::result(plan, timing, samples);
    }
    bench::Sample sample{};
    for (std::size_t i = 0; i < sample.size(); ++i) {
      e = cl.clEnqueueReadBuffer(res.queue, res.buffer, CL_TRUE, bench::sampleId(i) * sizeof(sample[i]),
                                 sizeof(sample[i]), &sample[i], 0, nullptr, nullptr);
      if (e != CL_SUCCESS) return {false, "clEnqueueReadBuffer: " + bench::clErrToString(e)};
    }
    return bench::computeResult(metric_, timing, sample, halfEmu || (bench::integer(metric_) && !dot8));
  }
};

}  // namespace

std::unique_ptr<IBenchmark> makeGpuComputeOpenclBackend(unsigned int index, BenchMetric metric) {
  return std::make_unique<OpenClCompute>(index, metric);
}

}  // namespace aiz

#endif  // AI_Z_ENABLE_OPENCL
