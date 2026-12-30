#include <aiz/bench/bench.h>
#include "transfer_check.h"
#include "benchmark_metric.h"

#ifdef AI_Z_ENABLE_OPENCL

#include "gpu_devices.h"
#include "opencl_helpers.h"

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

class OpenClPcieBandwidth final : public IBenchmark {
public:
  OpenClPcieBandwidth(unsigned int gpuIndex, BenchMetric metric) : gpuIndex_(gpuIndex), metric_(metric) {}

  std::string name() const override {
    return metric_ == BenchMetric::Pcie ? "OpenCL host transfer" : std::string("OpenCL host transfer ") + bench::metricName(metric_);
  }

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

    const std::size_t bytes = metric_ == BenchMetric::Pcie ? 256u << 20 : bench::describe(metric_).bytes;
    constexpr int warmup = 2;
    const int iters = std::clamp(static_cast<int>((64u << 20) / bytes), 10, 256);

    // Host pinned memory isn't guaranteed in OpenCL across ICDs; use ordinary host memory.
    std::vector<std::uint8_t> host(bytes);

    cl_int e = CL_SUCCESS;
    cl_context ctx = cl->clCreateContext(nullptr, 1, &dev, nullptr, nullptr, &e);
    if (!ctx || e != CL_SUCCESS) return BenchResult{false, "clCreateContext failed: " + bench::clErrToString(e)};

    cl_command_queue q = bench::profilingQueue(*cl, ctx, dev, e);
    if (!q || e != CL_SUCCESS) {
      cl->clReleaseContext(ctx);
      return BenchResult{false, "clCreateCommandQueue failed: " + bench::clErrToString(e)};
    }

    cl_mem buf = cl->clCreateBuffer(ctx, CL_MEM_READ_WRITE, bytes, nullptr, &e);
    if (!buf || e != CL_SUCCESS) {
      cl->clReleaseCommandQueue(q);
      cl->clReleaseContext(ctx);
      return BenchResult{false, "clCreateBuffer failed: " + bench::clErrToString(e)};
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
          err = std::string("enqueue warmup failed: ") + bench::clErrToString(e);
          return false;
        }
      }

      if (h2d) bench::prepareTransfer(host.data(), bytes);
      else std::memset(host.data(), 0, bytes);

      const auto start = std::chrono::steady_clock::now();
      for (int i = 0; i < iters; ++i) {
        e = h2d ? cl->clEnqueueWriteBuffer(q, buf, CL_FALSE, 0, bytes, host.data(), 0, nullptr, nullptr)
                : cl->clEnqueueReadBuffer(q, buf, CL_FALSE, 0, bytes, host.data(), 0, nullptr, nullptr);
        if (e != CL_SUCCESS) break;
      }
      // Drain prior copies even after an enqueue failure: they borrow host.data().
      const auto completed = cl->clFinish(q);
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      if (e != CL_SUCCESS || completed != CL_SUCCESS) {
        err = "OpenCL transfer: " + bench::clErrToString(e != CL_SUCCESS ? e : completed);
        return false;
      }
      if (!(seconds > 0)) {
        err = "Invalid transfer timing";
        return false;
      }
      gbpsOut = static_cast<double>(bytes) * iters / seconds / 1e9;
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
    const auto workload = bench::transferWorkload(bytes, iters, "pageable");
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(2);
    out << "RX: " << rx << " GB/s, TX: " << tx << " GB/s (" << workload << ")";
    return BenchResult{true, out.str(), rx, tx, false, workload};
  }

private:
  unsigned int gpuIndex_ = 0;
  BenchMetric metric_;
};

}  // namespace

std::unique_ptr<IBenchmark> makeGpuPcieBandwidthBenchmarkOpenclBackend(unsigned int gpuIndex, BenchMetric metric) {
  return std::make_unique<OpenClPcieBandwidth>(gpuIndex, metric);
}

}  // namespace aiz

#endif  // AI_Z_ENABLE_OPENCL
