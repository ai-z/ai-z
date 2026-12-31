#pragma once

#include <aiz/dyn/opencl.h>
#include <optional>
#include <string>

namespace aiz::bench {

inline std::string clErrToString(cl_int e) {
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

inline cl_command_queue profilingQueue(const dyn::opencl::Api& cl, cl_context context, cl_device_id device,
                                       cl_int& error) {
#if defined(CL_VERSION_2_0)
  if (cl.clCreateCommandQueueWithProperties) {
    const cl_queue_properties props[]{CL_QUEUE_PROPERTIES, CL_QUEUE_PROFILING_ENABLE, 0};
    if (auto queue = cl.clCreateCommandQueueWithProperties(context, device, props, &error)) return queue;
  }
#endif
  return cl.clCreateCommandQueue(context, device, CL_QUEUE_PROFILING_ENABLE, &error);
}

inline std::optional<double> eventSeconds(const dyn::opencl::Api& cl, cl_event first, cl_event last, std::string& err) {
  cl_ulong start = 0;
  cl_ulong end = 0;
  cl_int e = cl.clGetEventProfilingInfo(first, CL_PROFILING_COMMAND_START, sizeof(start), &start, nullptr);
  if (e != CL_SUCCESS) {
    err = "clGetEventProfilingInfo(START) failed: " + clErrToString(e);
    return std::nullopt;
  }
  e = cl.clGetEventProfilingInfo(last, CL_PROFILING_COMMAND_END, sizeof(end), &end, nullptr);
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

}  // namespace aiz::bench
