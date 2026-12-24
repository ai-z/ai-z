#include <aiz/bench/bench.h>
#include "transfer_check.h"

#ifdef AI_Z_ENABLE_OPENCL

#include "gpu_devices.h"

#include <CL/cl.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace aiz {
namespace {

static std::string clErrToString(cl_int e) {
  switch (e) {
    case CL_SUCCESS: return "CL_SUCCESS";
    case CL_DEVICE_NOT_FOUND: return "CL_DEVICE_NOT_FOUND";
    case CL_DEVICE_NOT_AVAILABLE: return "CL_DEVICE_NOT_AVAILABLE";
    case CL_COMPILER_NOT_AVAILABLE: return "CL_COMPILER_NOT_AVAILABLE";
    case CL_MEM_OBJECT_ALLOCATION_FAILURE: return "CL_MEM_OBJECT_ALLOCATION_FAILURE";
    case CL_OUT_OF_RESOURCES: return "CL_OUT_OF_RESOURCES";
    case CL_OUT_OF_HOST_MEMORY: return "CL_OUT_OF_HOST_MEMORY";
    case CL_PROFILING_INFO_NOT_AVAILABLE: return "CL_PROFILING_INFO_NOT_AVAILABLE";
    case CL_MEM_COPY_OVERLAP: return "CL_MEM_COPY_OVERLAP";
    case CL_IMAGE_FORMAT_MISMATCH: return "CL_IMAGE_FORMAT_MISMATCH";
    case CL_IMAGE_FORMAT_NOT_SUPPORTED: return "CL_IMAGE_FORMAT_NOT_SUPPORTED";
    case CL_BUILD_PROGRAM_FAILURE: return "CL_BUILD_PROGRAM_FAILURE";
    case CL_INVALID_VALUE: return "CL_INVALID_VALUE";
    case CL_INVALID_DEVICE: return "CL_INVALID_DEVICE";
    case CL_INVALID_CONTEXT: return "CL_INVALID_CONTEXT";
    case CL_INVALID_MEM_OBJECT: return "CL_INVALID_MEM_OBJECT";
    case CL_INVALID_COMMAND_QUEUE: return "CL_INVALID_COMMAND_QUEUE";
    case CL_INVALID_EVENT: return "CL_INVALID_EVENT";
    case CL_INVALID_OPERATION: return "CL_INVALID_OPERATION";
    default: break;
  }
  return "CL_ERROR(" + std::to_string(static_cast<int>(e)) + ")";
}

static std::optional<double> eventSeconds(cl_event ev, std::string& err) {
  const auto* cl = ::aiz::dyn::opencl::api(&err);
  if (!cl) return std::nullopt;

  cl_ulong start = 0;
  cl_ulong end = 0;
  cl_int e = cl->clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_START, sizeof(start), &start, nullptr);
  if (e != CL_SUCCESS) {
    err = "clGetEventProfilingInfo(START) failed: " + clErrToString(e);
    return std::nullopt;
  }
  e = cl->clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_END, sizeof(end), &end, nullptr);
  if (e != CL_SUCCESS) {
    err = "clGetEventProfilingInfo(END) failed: " + clErrToString(e);
    return std::nullopt;
  }
  if (end <= start) {
    err = "profiling timestamps invalid";
    return std::nullopt;
  }
  const double ns = static_cast<double>(end - start);
  return ns * 1e-9;
}

class OpenClPcieBandwidth final : public IBenchmark {
public:
  explicit OpenClPcieBandwidth(unsigned int gpuIndex) : gpuIndex_(gpuIndex) {}

  std::string name() const override { return "OpenCL PCIe bandwidth"; }

  bool isAvailable() const override { return unavailableReason().empty(); }

  std::string unavailableReason() const override {
    const auto& devs = bench::openClDevices().handles;
    if (gpuIndex_ >= devs.size()) return "No unique matching OpenCL GPU";
#ifdef CL_DEVICE_HOST_UNIFIED_MEMORY
    cl_bool unified = CL_FALSE;
    const auto* cl = dyn::opencl::api();
    const auto status = cl->clGetDeviceInfo(devs[gpuIndex_], CL_DEVICE_HOST_UNIFIED_MEMORY, sizeof(unified),
                                             &unified, nullptr);
    if (status != CL_SUCCESS && bench::openClDevices().identities[gpuIndex_].vendor == GpuVendor::Intel)
      return "Cannot determine whether the Intel GPU shares host memory";
    if (status == CL_SUCCESS && unified) return "GPU shares host memory";
#endif
    return {};
  }

  BenchResult run() override {
    std::string err;
    const auto* cl = ::aiz::dyn::opencl::api(&err);
    if (!cl) return BenchResult{false, err};

    const auto& devs = bench::openClDevices().handles;
    if (const auto reason = unavailableReason(); !reason.empty()) return {false, reason};

    cl_device_id dev = devs[gpuIndex_];

    constexpr std::size_t bytes = 256ull * 1024ull * 1024ull;
    constexpr int warmup = 2;
    constexpr int iters = 10;

    // Host pinned memory isn't guaranteed in OpenCL across ICDs; use ordinary host memory.
    std::vector<std::uint8_t> host(bytes);

    cl_int e = CL_SUCCESS;
    cl_context ctx = cl->clCreateContext(nullptr, 1, &dev, nullptr, nullptr, &e);
    if (!ctx || e != CL_SUCCESS) return BenchResult{false, "clCreateContext failed: " + clErrToString(e)};

#if defined(CL_VERSION_2_0)
    cl_command_queue q{};
    if (cl->clCreateCommandQueueWithProperties) {
      const cl_queue_properties props[] = {CL_QUEUE_PROPERTIES, CL_QUEUE_PROFILING_ENABLE, 0};
      q = cl->clCreateCommandQueueWithProperties(ctx, dev, props, &e);
    }
    if (!q) q = cl->clCreateCommandQueue(ctx, dev, CL_QUEUE_PROFILING_ENABLE, &e);
#else
    cl_command_queue q = cl->clCreateCommandQueue(ctx, dev, CL_QUEUE_PROFILING_ENABLE, &e);
#endif
    if (!q || e != CL_SUCCESS) {
      cl->clReleaseContext(ctx);
      return BenchResult{false, "clCreateCommandQueue failed: " + clErrToString(e)};
    }

    cl_mem buf = cl->clCreateBuffer(ctx, CL_MEM_READ_WRITE, bytes, nullptr, &e);
    if (!buf || e != CL_SUCCESS) {
      cl->clReleaseCommandQueue(q);
      cl->clReleaseContext(ctx);
      return BenchResult{false, "clCreateBuffer failed: " + clErrToString(e)};
    }

    auto measure = [&](bool h2d, double& gbpsOut) -> bool {
      // Warmup.
      for (int i = 0; i < warmup; ++i) {
        if (h2d) {
          e = cl->clEnqueueWriteBuffer(q, buf, CL_TRUE, 0, bytes, host.data(), 0, nullptr, nullptr);
        } else {
          e = cl->clEnqueueReadBuffer(q, buf, CL_TRUE, 0, bytes, host.data(), 0, nullptr, nullptr);
        }
        if (e != CL_SUCCESS) {
          err = std::string("enqueue warmup failed: ") + clErrToString(e);
          return false;
        }
      }

      if (h2d) bench::prepareTransfer(host.data(), bytes);
      else std::memset(host.data(), 0, bytes);

      // Timed: average over iters.
      double totalSec = 0.0;
      for (int i = 0; i < iters; ++i) {
        cl_event ev{};
        if (h2d) {
          e = cl->clEnqueueWriteBuffer(q, buf, CL_FALSE, 0, bytes, host.data(), 0, nullptr, &ev);
        } else {
          e = cl->clEnqueueReadBuffer(q, buf, CL_FALSE, 0, bytes, host.data(), 0, nullptr, &ev);
        }
        if (e != CL_SUCCESS || !ev) {
          err = std::string("enqueue timed failed: ") + clErrToString(e);
          return false;
        }
        e = cl->clWaitForEvents(1, &ev);
        if (e != CL_SUCCESS) {
          cl->clReleaseEvent(ev);
          err = std::string("clWaitForEvents failed: ") + clErrToString(e);
          return false;
        }
        auto sec = eventSeconds(ev, err);
        cl->clReleaseEvent(ev);
        if (!sec) return false;
        totalSec += *sec;
      }

      const double avgSec = totalSec / static_cast<double>(iters);
      if (avgSec <= 0.0) {
        err = "timing failed";
        return false;
      }
      const double gbps = (static_cast<double>(bytes) / avgSec) / 1e9;
      gbpsOut = gbps;
      return true;
    };

    double rx = 0.0;
    double tx = 0.0;
    const bool okRx = measure(true, rx);   // host->device
    const bool okTx = okRx ? measure(false, tx) : false;  // device->host

    cl->clReleaseMemObject(buf);
    cl->clReleaseCommandQueue(q);
    cl->clReleaseContext(ctx);

    if (!okRx || !okTx) return BenchResult{false, err.empty() ? std::string("transfer failed") : err};

    if (!bench::verifyTransfer(host.data(), bytes)) return {false, "OpenCL transfer verification failed"};
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(2);
    out << "RX: " << rx << " GB/s, TX: " << tx << " GB/s";
    return BenchResult{true, out.str(), rx, tx};
  }

private:
  unsigned int gpuIndex_ = 0;
};

}  // namespace

std::unique_ptr<IBenchmark> makeGpuPcieBandwidthBenchmarkOpenclBackend(unsigned int gpuIndex) {
  return std::make_unique<OpenClPcieBandwidth>(gpuIndex);
}

}  // namespace aiz

#endif  // AI_Z_ENABLE_OPENCL
