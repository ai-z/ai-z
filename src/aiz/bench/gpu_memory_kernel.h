#pragma once

namespace aiz::bench::vram {

// HIPRTC and OpenCL C share the streaming loop. The read checksum makes all
// four words of every load observable while keeping stores to one per lane.
inline constexpr char kernel[] = R"GPU(
#ifdef __OPENCL_C_VERSION__
__kernel void bandwidth(__global uint4* data, __global uint4* dst, uint mode, uint passes) {
  const uint id = get_global_id(0);
  const uint stride = get_global_size(0);
#else
extern "C" __global__ void bandwidth(uint4* data, uint4* dst, unsigned mode, unsigned passes) {
  const unsigned id = blockIdx.x * blockDim.x + threadIdx.x;
  const unsigned stride = gridDim.x * blockDim.x;
#endif
  if (mode == 0) {
    for (unsigned p = 0, i = id; p < passes; ++p, i += stride) {
      uint4 value;
      value.x = i * 2654435761u + 1u;
      value.y = i * 2246822519u + 3u;
      value.z = i * 3266489917u + 5u;
      value.w = i * 668265263u + 7u;
      data[i] = value;
    }
  } else if (mode == 1) {
    uint4 sum = {0, 0, 0, 0};
    for (unsigned p = 0, i = id; p < passes; ++p, i += stride) {
      uint4 v = data[i];
      sum.x += v.x;
      sum.y += v.y;
      sum.z += v.z;
      sum.w += v.w;
    }
    dst[id] = sum;
  } else {
    for (unsigned p = 0, i = id; p < passes; ++p, i += stride) dst[i] = data[i];
  }
}
)GPU";

}  // namespace aiz::bench::vram
