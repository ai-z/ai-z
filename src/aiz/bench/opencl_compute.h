#pragma once

#include "gpu_compute.h"
#include "opencl_helpers.h"

namespace aiz::bench {

struct OpenClResources {
  explicit OpenClResources(const dyn::opencl::Api& api) : cl(api) {}
  OpenClResources(const OpenClResources&) = delete;
  OpenClResources& operator=(const OpenClResources&) = delete;

  const dyn::opencl::Api& cl;
  cl_context context{};
  cl_command_queue queue{}, transfer{};
  cl_program program{};
  cl_kernel kernel{}, normalize{}, values{};
  cl_mem buffer{}, scratch{}, weights{}, extra{};

  ~OpenClResources() {
    if (extra) cl.clReleaseMemObject(extra);
    if (weights) cl.clReleaseMemObject(weights);
    if (scratch) cl.clReleaseMemObject(scratch);
    if (buffer) cl.clReleaseMemObject(buffer);
    if (normalize) cl.clReleaseKernel(normalize);
    if (values) cl.clReleaseKernel(values);
    if (kernel) cl.clReleaseKernel(kernel);
    if (program) cl.clReleaseProgram(program);
    if (transfer) cl.clReleaseCommandQueue(transfer);
    if (queue) cl.clReleaseCommandQueue(queue);
    if (context) cl.clReleaseContext(context);
  }
};

inline KernelTiming measureOpenCl(const OpenClResources& res, std::size_t global, const std::size_t* local,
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

std::string inferenceUnavailable(const dyn::opencl::Api& cl, unsigned index, std::uint64_t limit, BenchMetric metric);
const char* inferenceSource(BenchMetric metric);
BenchResult runOpenClInference(OpenClResources& res, cl_device_id device, BenchMetric metric);

}  // namespace aiz::bench
