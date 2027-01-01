#include "opencl_compute.h"

#include "gpu_devices.h"
#include "inference_workloads.h"
#include "matmul_workload.h"

#include <chrono>
#include <limits>

namespace aiz::bench {
namespace {

constexpr std::size_t lanes = 64;

// One workgroup reduces one output dot product, including for single-row
// decode. The host packs each weight column contiguously outside timing.
constexpr char projectionSource[] = R"cl(
__kernel void infer(__global float* activations, __global const float* weights,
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

// OpenCL 1.2 vload_half reads binary16 storage even without native FP16
// arithmetic. Scale signed codes in groups of 32 and accumulate in FP32.
constexpr char gemvSource[] = R"cl(
__kernel void infer(__global float* out, __global const half* a, __global const uchar* packed,
                    __global const float* scales, uint bits) {
  const uint col = get_group_id(0), lane = get_local_id(0);
  __local float partial[64];
  float sum = 0;
  for (uint k = lane; k < 4096; k += 64) {
    const uint i = col * 4096 + k;
    const uint code = packed[i * bits / 8] >> (i * bits % 8);
    const int q = as_int(code << (32 - bits)) >> (32 - bits);
    sum = fma(vload_half(k, a), (float)q * scales[i / 32], sum);
  }
  partial[lane] = sum;
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint step = 32; step; step /= 2) {
    if (lane < step) partial[lane] += partial[lane + step];
    barrier(CLK_LOCAL_MEM_FENCE);
  }
  if (lane == 0) out[col] = partial[0];
}
)cl";

constexpr char attentionSource[] = R"cl(
__kernel void infer(__global float* scores, __global const float* query,
                    __global const float* cache, uint tokens) {
  const uint t = get_global_id(0);
  float sum = 0;
  for (uint d = 0; d < 64; ++d) sum = fma(query[d], cache[d * tokens + t], sum);
  scores[t] = sum * 0.125f;
}

float reduce_sum(float x, __local float* scratch) {
  const uint lane = get_local_id(0);
  scratch[lane] = x;
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint step = 32; step; step /= 2) {
    if (lane < step) scratch[lane] += scratch[lane + step];
    barrier(CLK_LOCAL_MEM_FENCE);
  }
  return scratch[0];
}

__kernel void softmax(__global float* scores, uint tokens) {
  const uint lane = get_local_id(0);
  __local float scratch[64];
  float peak = -INFINITY;
  for (uint t = lane; t < tokens; t += 64) peak = fmax(peak, scores[t]);
  scratch[lane] = peak;
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint step = 32; step; step /= 2) {
    if (lane < step) scratch[lane] = fmax(scratch[lane], scratch[lane + step]);
    barrier(CLK_LOCAL_MEM_FENCE);
  }
  peak = scratch[0];
  barrier(CLK_LOCAL_MEM_FENCE);
  float sum = 0;
  for (uint t = lane; t < tokens; t += 64) {
    scores[t] = exp(scores[t] - peak);
    sum += scores[t];
  }
  const float total = reduce_sum(sum, scratch);
  for (uint t = lane; t < tokens; t += 64) scores[t] /= total;
}

__kernel void weighted_values(__global float* out, __global const float* scores,
                              __global const float* cache, uint tokens) {
  const uint d = get_group_id(0), lane = get_local_id(0);
  __local float scratch[64];
  float sum = 0;
  for (uint t = lane; t < tokens; t += 64)
    sum = fma(scores[t], cache[(64 + d) * tokens + t], sum);
  const float result = reduce_sum(sum, scratch);
  if (lane == 0) out[d] = result;
}
)cl";

// All multi-step comparisons use the same wall clock. Flush and drain
// both queues on error too, before releasing any borrowed host memory.
template<class Launch, class Verify, class Result>
BenchResult measurePasses(OpenClResources& res, unsigned count, std::size_t offset, unsigned cpuCount,
                          Launch launch, Verify verify, Result result) {
  const auto& cl = res.cl;
  std::vector<float> output(count);
  const auto gpuOffset = offset + cpuCount * sizeof(float);
  const auto gpuBytes = (count - cpuCount) * sizeof(float);
  std::array<double, batchCount> samples{};
  for (int pass = 0; pass <= batchCount; ++pass) {
    std::fill(output.begin(), output.end(), std::numeric_limits<float>::quiet_NaN());
    auto e = cl.clEnqueueWriteBuffer(res.queue, res.buffer, CL_TRUE, offset, count * sizeof(float),
                                     output.data(), 0, nullptr, nullptr);
    if (e) return {false, "OpenCL inference reset: " + clErrToString(e)};
    const auto start = std::chrono::steady_clock::now();
    e = launch(output.data());
    const auto uploaded = res.transfer ? cl.clFinish(res.transfer) : CL_SUCCESS;
    const auto completed = cl.clFinish(res.queue);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (!e) e = uploaded ? uploaded : completed;
    if (e) return {false, "OpenCL inference pass: " + clErrToString(e)};
    if (!pass) continue;  // Warmup.
    if (!(seconds > 0) || !std::isfinite(seconds)) return {false, "Invalid inference timing"};
    samples[pass - 1] = seconds;
    e = cl.clEnqueueReadBuffer(res.queue, res.buffer, CL_TRUE, gpuOffset, gpuBytes,
                               output.data() + cpuCount, 0, nullptr, nullptr);
    if (e) return {false, "OpenCL inference readback: " + clErrToString(e)};
    if (!verify(output.data())) return {false, "OpenCL inference verification failed"};
  }
  return result(summarizeBatches(samples, 1));
}

BenchResult primitiveResult(const KernelTiming& timing, double work, const char* unit,
                            const std::string& workload) {
  if (!timing.valid()) return {false, "Invalid inference timing"};
  const auto rate = work / timing.seconds / 1e9;
  if (!std::isfinite(rate) || rate <= 0) return {false, "Invalid inference rate"};
  std::ostringstream out;
  out << std::fixed << std::setprecision(2) << rate << " " << unit << " ("
      << timing.seconds * 1e6 << " us/query) (" << workload << ")";
  timing.describe(out);
  return {true, out.str(), rate, std::nullopt, false, workload};
}

template<class... Args>
cl_int setArgs(const OpenClResources& res, cl_kernel kernel, unsigned index, const Args&... args) {
  cl_int e = CL_SUCCESS;
  auto set = [&](const auto& value) {
    if (!e) e = res.cl.clSetKernelArg(kernel, index++, sizeof(value), &value);
  };
  (set(args), ...);
  return e;
}

template<class Array>
cl_mem readOnly(const OpenClResources& res, Array& data, cl_int& e) {
  if (e) return nullptr;
  return res.cl.clCreateBuffer(res.context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
                               data.size() * sizeof(data[0]), data.data(), &e);
}

BenchResult runGemv(OpenClResources& res, unsigned bits) {
  QuantizedGemv work(bits);
  constexpr auto width = QuantizedGemv::width;
  cl_int e{};
  res.buffer = res.cl.clCreateBuffer(res.context, CL_MEM_WRITE_ONLY, width * sizeof(float), nullptr, &e);
  res.scratch = readOnly(res, work.activations, e);
  res.weights = readOnly(res, work.packed, e);
  res.extra = readOnly(res, work.scales, e);
  if (!e) e = setArgs(res, res.kernel, 0, res.buffer, res.scratch, res.weights, res.extra, bits);
  if (e) return {false, "OpenCL GEMV setup: " + clErrToString(e)};
  return measurePasses(res, width, 0, 0, [&](float*) {
    constexpr std::size_t global = width * lanes;
    return res.cl.clEnqueueNDRangeKernel(res.queue, res.kernel, 1, nullptr, &global, &lanes, 0, nullptr, nullptr);
  }, [&](const float* out) {
    return std::equal(work.expected.begin(), work.expected.end(), out);
  }, [&](KernelTiming timing) {
    return primitiveResult(timing, 2.0 * width * width, "GFLOPS",
        "4096 x 4096 resident INT" + std::to_string(bits) +
        ", FP32 scale per 32, FP16 input, FP32 accumulation, host elapsed");
  });
}

BenchResult runAttention(OpenClResources& res, unsigned tokens) {
  Attention work(tokens);
  const auto& cl = res.cl;
  cl_int e{};
  res.buffer = cl.clCreateBuffer(res.context, CL_MEM_WRITE_ONLY, Attention::width * sizeof(float), nullptr, &e);
  res.weights = readOnly(res, work.cache, e);
  res.extra = readOnly(res, work.query, e);
  if (!e) res.scratch = cl.clCreateBuffer(res.context, CL_MEM_READ_WRITE, tokens * sizeof(float), nullptr, &e);
  if (!e) res.normalize = cl.clCreateKernel(res.program, "softmax", &e);
  if (!e) res.values = cl.clCreateKernel(res.program, "weighted_values", &e);
  if (!e) e = setArgs(res, res.kernel, 0, res.scratch, res.extra, res.weights, tokens);
  if (!e) e = setArgs(res, res.normalize, 0, res.scratch, tokens);
  if (!e) e = setArgs(res, res.values, 0, res.buffer, res.scratch, res.weights, tokens);
  if (e) return {false, "OpenCL attention setup: " + clErrToString(e)};
  return measurePasses(res, Attention::width, 0, 0, [&](float*) {
    const auto dispatch = [&](cl_kernel kernel, std::size_t global) {
      return cl.clEnqueueNDRangeKernel(res.queue, kernel, 1, nullptr, &global, &lanes, 0, nullptr, nullptr);
    };
    auto status = dispatch(res.kernel, tokens);
    if (!status) status = dispatch(res.normalize, lanes);
    if (!status) status = dispatch(res.values, Attention::width * lanes);
    return status;
  }, [&](const float* out) { return work.verified(out); }, [&](KernelTiming timing) {
    return primitiveResult(timing, Attention::cacheBytes(tokens), "GB/s",
        std::to_string(tokens) + " tokens, 1 head x 64, resident FP32 K + V, scaled attention, host elapsed");
  });
}

// Two in-order queues. The copy queue waits for the previous consumer
// of a slot, while the compute queue waits for the new contents. Adjacent
// tiles use opposite slots and can overlap if the driver supports it.
cl_int enqueueTiles(const OpenClResources& res, const MatMulWorkload& work, std::size_t global) {
  const auto& cl = res.cl;
  const auto& plan = work.plan;
  cl_event consumed[2]{};
  cl_int e{};
  for (unsigned step = plan.firstGpuStep(); !e && step < plan.steps(); ++step) {
    const auto offsets = plan.offsets(step);
    e = setArgs(res, res.kernel, 5, offsets.input, offsets.output, offsets.deviceWeight);
    auto& previous = consumed[step % 2];
    cl_event ready{};
    if (!e && plan.upload(step)) {
      const auto queue = plan.overlap ? res.transfer : res.queue;
      e = cl.clEnqueueWriteBuffer(queue, res.weights, CL_FALSE, offsets.deviceWeight * sizeof(float),
                                  plan.stepBytes(), work.b.data() + offsets.hostWeight,
                                  previous ? 1 : 0, previous ? &previous : nullptr, plan.overlap ? &ready : nullptr);
      if (!e && plan.overlap) e = cl.clFlush(queue);
    }
    if (previous) cl.clReleaseEvent(previous);
    previous = nullptr;
    if (!e) e = cl.clEnqueueNDRangeKernel(res.queue, res.kernel, 1, nullptr, &global, &lanes,
                                          ready ? 1 : 0, ready ? &ready : nullptr, plan.overlap ? &previous : nullptr);
    if (ready) cl.clReleaseEvent(ready);
    if (!e && plan.overlap) e = cl.clFlush(res.queue);
  }
  for (const auto event : consumed) if (event) cl.clReleaseEvent(event);
  return e;
}

BenchResult runProjection(OpenClResources& res, cl_device_id device, BenchMetric metric) {
  const auto& cl = res.cl;
  MatMulWorkload work(matMulPlan(metric), true);
  const auto& plan = work.plan;
  const auto inputBytes = work.a.size() * sizeof(float);
  const auto outputBytes = plan.outputSize() * sizeof(float);
  cl_int e{};
  if (plan.overlap) {
    res.transfer = profilingQueue(cl, res.context, device, e);
    if (!res.transfer || e) return {false, "OpenCL transfer queue: " + clErrToString(e)};
  }
  res.buffer = cl.clCreateBuffer(res.context, CL_MEM_READ_WRITE, inputBytes + outputBytes, nullptr, &e);
  if (!e && !plan.cpuLayers)
    e = cl.clEnqueueWriteBuffer(res.queue, res.buffer, CL_TRUE, 0, inputBytes, work.a.data(), 0, nullptr, nullptr);
  if (!e) res.weights = cl.clCreateBuffer(res.context, CL_MEM_READ_ONLY, plan.deviceWeightBytes(), nullptr, &e);
  if (!e && plan.residentBytes()) {
    const auto* first = work.b.data() + plan.offsets(plan.firstGpuStep()).hostWeight;
    e = cl.clEnqueueWriteBuffer(res.queue, res.weights, CL_TRUE, 0, plan.residentBytes(), first, 0, nullptr, nullptr);
  }
  if (!e) e = setArgs(res, res.kernel, 0, res.buffer, res.weights, plan.depth, plan.cols, plan.tileCols());
  if (e) return {false, "OpenCL projection setup: " + clErrToString(e)};
  const std::size_t global = plan.rows * plan.tileCols() * lanes;
  if (plan.steps() == 1) {
    // Preserve the original small projections' device-timed batches.
    const auto offsets = plan.offsets(0);
    e = setArgs(res, res.kernel, 5, offsets.input, offsets.output, offsets.deviceWeight);
    if (e) return {false, "OpenCL projection arguments: " + clErrToString(e)};
    std::string error;
    const auto timing = measureOpenCl(res, global, &lanes, res.buffer, error, inputBytes);
    if (!error.empty()) return {false, error};
    std::vector<float> output(plan.outputSize());
    e = cl.clEnqueueReadBuffer(res.queue, res.buffer, CL_TRUE, inputBytes, outputBytes, output.data(), 0, nullptr, nullptr);
    if (e) return {false, "OpenCL projection readback: " + clErrToString(e)};
    if (!work.verified(output.data())) return {false, "OpenCL projection verification failed"};
    return work.result(timing, "OpenCL workgroup reduction, device-timed batch");
  }

  const unsigned cpuCount = plan.cpuLayers * plan.cols;
  return measurePasses(res, plan.outputSize(), inputBytes, cpuCount, [&](float* output) {
    if (plan.cpuLayers) {
      work.runCpuLayers(output);
      const auto* boundary = output + cpuCount - plan.cols;
      const auto offset = plan.offsets(plan.firstGpuStep()).input * sizeof(float);
      const auto status = cl.clEnqueueWriteBuffer(res.queue, res.buffer, CL_FALSE, offset,
                                                  plan.cols * sizeof(float), boundary, 0, nullptr, nullptr);
      if (status) return status;
    }
    return enqueueTiles(res, work, global);
  }, [&](const float* out) { return work.verified(out); }, [&](KernelTiming timing) {
    return work.result(timing, "OpenCL workgroup reduction, host elapsed");
  });
}

}  // namespace

std::string inferenceUnavailable(const dyn::opencl::Api& cl, unsigned index, std::uint64_t limit, BenchMetric metric) {
  const auto& devices = openClDevices();
  std::size_t maxGroup{};
  if (cl.clGetDeviceInfo(devices.handles[index], CL_DEVICE_MAX_WORK_GROUP_SIZE, sizeof(maxGroup), &maxGroup, nullptr)
      || maxGroup < lanes) return "Inference requires 64 work-items per group";
  std::size_t bytes;
  if (const auto tokens = attentionTokens(metric)) bytes = Attention::cacheBytes(tokens);
  else if (const auto bits = gemvBits(metric)) bytes = QuantizedGemv::weightBytes(bits);
  else {
    const auto plan = matMulPlan(metric);
    if (plan.uploads && !devices.discreteGlobalMemory(index)) return "Weight streaming requires separate GPU memory";
    if (plan.overlap && !cl.clFlush) return "Double buffering requires clFlush";
    bytes = plan.deviceWeightBytes();
  }
  if (limit < bytes) return "Inference requires a buffer of " + std::to_string(bytes >> 20) + " MiB";
  return {};
}

const char* inferenceSource(BenchMetric metric) {
  return attentionTokens(metric) ? attentionSource : gemvBits(metric) ? gemvSource : projectionSource;
}

BenchResult runOpenClInference(OpenClResources& res, cl_device_id device, BenchMetric metric) {
  if (const auto tokens = attentionTokens(metric)) return runAttention(res, tokens);
  if (const auto bits = gemvBits(metric)) return runGemv(res, bits);
  return runProjection(res, device, metric);
}

}  // namespace aiz::bench
