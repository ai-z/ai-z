#pragma once

namespace aiz::bench {

// HIPRTC compiles the AMD path for the selected GPU. generate_level_zero.py
// builds the Intel path as SPIR-V. Each group has 128 threads on both paths.
inline constexpr char nativeInferenceKernel[] = R"GPU(
#ifdef __OPENCL_C_VERSION__
#define KERNEL __attribute__((intel_reqd_sub_group_size(16))) __kernel
#define GLOBAL __global
#define LOCAL __local
#define LANE get_local_id(0)
#define GROUP get_group_id(0)
#define WIDTH 16
#define SYNC() barrier(CLK_LOCAL_MEM_FENCE)
#define HALF(i, p) vload_half(i, p)
#define WAVE_SUM(x) sub_group_reduce_add(x)
#define SUM(x) work_group_reduce_add(x)
#define MAXIMUM(x) work_group_reduce_max(x)

// Packed by 8 rows on the left and by output tile on the right. Neighboring
// lanes read consecutive weights and reuse the same activation vector.
KERNEL void prefill(GLOBAL const float8 *a, GLOBAL const float *b, GLOBAL float *out,
                    unsigned depth, unsigned cols, unsigned tile) {
  unsigned id = get_global_id(0), col = id % tile, row = id / tile;
  float8 acc = 0;
  #pragma unroll 4
  for (unsigned k = 0; k < depth; ++k)
    acc = fma(a[row * depth + k], (float8)b[k * tile + col], acc);
  #pragma unroll
  for (unsigned r = 0; r < 8; ++r) out[(row * 8 + r) * cols + col] = acc[r];
}
#else
#define KERNEL extern "C" __global__
#define GLOBAL
#define LOCAL __shared__
#define LANE threadIdx.x
#define GROUP blockIdx.x
#define WIDTH 32
#define SYNC() __syncthreads()
#define HALF(i, p) ((float)(p)[i])
#define half _Float16
#define fma __builtin_fmaf
#define exp __expf
#define WAVE_SUM(x) wave<false>(x)
#define SUM(x) reduce<false>(x)
#define MAXIMUM(x) reduce<true>(x)

// Logical wave32 groups also work on wave64 devices.
template<bool Max>
__device__ float wave(float x) {
  #pragma unroll
  for (unsigned d = 16; d; d >>= 1) {
    float y = __shfl_down(x, d, 32);
    x = Max ? fmaxf(x, y) : x + y;
  }
  return x;
}

template<bool Max>
__device__ float reduce(float x) {
  LOCAL float partial[4];
  x = wave<Max>(x);
  if (LANE % WIDTH == 0) partial[LANE / WIDTH] = x;
  SYNC();
  float a = partial[0], b = partial[1], c = partial[2], d = partial[3];
  SYNC();
  return Max ? fmaxf(fmaxf(a, b), fmaxf(c, d)) : (a + b) + (c + d);
}
#endif

// Read four adjacent values per lane, with independent accumulators to
// keep multiple memory requests in flight for each output column.
KERNEL void decode(GLOBAL const float4 *a, GLOBAL const float4 *b, GLOBAL float *out, unsigned depth) {
  float sx = 0, sy = 0, sz = 0, sw = 0;
  #pragma unroll 4
  for (unsigned k = LANE; k < depth / 4; k += 128) {
    float4 x = a[k], y = b[GROUP * (depth / 4) + k];
    sx = fma(x.x, y.x, sx);
    sy = fma(x.y, y.y, sy);
    sz = fma(x.z, y.z, sz);
    sw = fma(x.w, y.w, sw);
  }
  float sum = SUM((sx + sy) + (sz + sw));
  if (!LANE) out[GROUP] = sum;
}

// Each 32-bit word shares one scale. Specialize the unpack loop for the two
// formats so the compiler can use constant shifts and vectorize the inputs.
#ifdef __OPENCL_C_VERSION__
#define INLINE static inline
#else
#define INLINE __device__ __forceinline__
#endif
INLINE float unpack(GLOBAL const half *a, GLOBAL const unsigned *b,
                    GLOBAL const float *scale, unsigned bits) {
  float sum = 0;
  const unsigned n = 32 / bits;
  #pragma unroll 4
  for (unsigned k = LANE * n; k < 4096; k += 128 * n) {
    const unsigned i = GROUP * 4096 + k, word = b[i / n];
    float dot = 0;
    #pragma unroll
    for (unsigned j = 0; j < n; ++j) {
      int q = (int)(word << (32 - bits * (j + 1))) >> (32 - bits);
      dot = fma(HALF(k + j, a), (float)q, dot);
    }
    sum = fma(dot, scale[i / 32], sum);
  }
  return sum;
}

KERNEL void quantized(GLOBAL const half *a, GLOBAL const unsigned *b, GLOBAL float *out,
                      GLOBAL const float *scale, unsigned bits) {
  float sum = bits == 4 ? unpack(a, b, scale, 4) : unpack(a, b, scale, 8);
  sum = SUM(sum);
  if (!LANE) out[GROUP] = sum;
}

// Compute softmax statistics and 64 weighted sums per 128-token chunk.
// Keep scores local. Each subgroup reads adjacent values from the KV cache.
KERNEL void attention(GLOBAL const float *query, GLOBAL const float *cache,
                      GLOBAL float *parts, unsigned tokens) {
  LOCAL float scores[128];
  unsigned t = GROUP * 128 + LANE, chunks = tokens / 128;
  float x = 0;
  #pragma unroll 8
  for (unsigned d = 0; d < 64; ++d) x = fma(query[d], cache[d * tokens + t], x);
  x *= 0.125f;
  float peak = MAXIMUM(x);
  float p = exp(x - peak);
  float total = SUM(p);
  scores[LANE] = p;
  SYNC();
  if (!LANE) {
    parts[64 * chunks + GROUP] = peak;
    parts[65 * chunks + GROUP] = total;
  }
  for (unsigned d = LANE / WIDTH; d < 64; d += 128 / WIDTH) {
    float sum = 0;
    #pragma unroll
    for (unsigned i = LANE % WIDTH; i < 128; i += WIDTH)
      sum = fma(scores[i], cache[(64 + d) * tokens + GROUP * 128 + i], sum);
    sum = WAVE_SUM(sum);
    if (LANE % WIDTH == 0) parts[d * chunks + GROUP] = sum;
  }
}

// Rescale each partial sum to the global maximum before normalization.
KERNEL void combine(GLOBAL const float *parts, GLOBAL float *out, unsigned chunks) {
  float peak = -3.4e38f;
  for (unsigned i = LANE; i < chunks; i += 128) peak = fmax(peak, parts[64 * chunks + i]);
  peak = MAXIMUM(peak);
  float total = 0, value = 0;
  for (unsigned i = LANE; i < chunks; i += 128) {
    float scale = exp(parts[64 * chunks + i] - peak);
    total = fma(scale, parts[65 * chunks + i], total);
    value = fma(scale, parts[GROUP * chunks + i], value);
  }
  total = SUM(total);
  value = SUM(value);
  if (!LANE) out[GROUP] = value / total;
}
)GPU";

}  // namespace aiz::bench
