#pragma once

namespace aiz::bench::llm {

// This source is compiled by HIPRTC, OpenCL C or the offline Level Zero
// generator. Each workgroup contains 128 threads. Half loads convert to FP32.
inline constexpr char kernels[] = R"GPU(
#ifdef __OPENCL_C_VERSION__
#define ENTRY __kernel
#define FN static inline
#define GLOBAL __global
#define SHARED __local
#define LOCAL_PTR __local
#define TID ((unsigned)get_local_id(0))
#define BID ((unsigned)get_group_id(0))
#define SYNC() barrier(CLK_LOCAL_MEM_FENCE)
#define FP16(p,i) vload_half((i), (GLOBAL const half*)(p))
#define FLOAT_BITS(x) as_float(x)
#else
#define ENTRY extern "C" __global__
#define FN __device__ __forceinline__
#define GLOBAL
#define SHARED __shared__
#define LOCAL_PTR
#define TID threadIdx.x
#define BID blockIdx.x
#define SYNC() __syncthreads()
#define FP16(p,i) ((float)(((const _Float16*)(p))[i]))
#define FLOAT_BITS(x) __uint_as_float(x)
#define exp expf
#define fma fmaf
#define fmax fmaxf
#define sqrt sqrtf
#endif
typedef unsigned char byte_t;
typedef unsigned short u16;

FN float reduce128(float v, LOCAL_PTR float* s, unsigned maximum) {
  SYNC();
  s[TID] = v;
  SYNC();
  for (unsigned stride = 64; stride; stride /= 2) {
    if (TID < stride) s[TID] = maximum ? fmax(s[TID], s[TID + stride]) : s[TID] + s[TID + stride];
    SYNC();
  }
  return s[0];
}

// GGML Q8_0 stores 32 signed bytes after one binary16 scale. Q4_K packs
// scales and minima into 12 bytes, followed by four pairs of 32 nibbles.
FN float weight(GLOBAL const byte_t* b, unsigned i, unsigned format) {
  if (format == 0) return FP16(b, i);
  if (format == 1) return FLOAT_BITS(((unsigned)((GLOBAL const u16*)b)[i]) << 16);
  if (format == 2) {
    b += (i / 32) * 34;
    return FP16(b, 0) * (float)((GLOBAL const signed char*)b)[2 + i % 32];
  }
  if (format == 3) {
    b += (i / 256) * 144;
    const unsigned g = (i / 32) % 8;
    GLOBAL const byte_t* s = b + 4;
    unsigned sc = g < 4 ? (s[g] & 63) : (s[g+4] & 15) | ((s[g-4] >> 6) << 4);
    unsigned mn = g < 4 ? (s[g+4] & 63) : (s[g+4] >> 4) | ((s[g] >> 6) << 4);
    unsigned q = (b[16 + g / 2 * 32 + i % 32] >> (4 * (g & 1))) & 15;
    return FP16(b, 0) * (float)(sc * q) - FP16(b, 1) * (float)mn;
  }
  return ((GLOBAL const float*)b)[i];
}

// Decode reduces one column per group. For prefill each group reuses
// weights across eight token rows, accumulating one dot per row per lane.
ENTRY void linear(GLOBAL const float* a, GLOBAL const byte_t* b, GLOBAL float* out,
                  unsigned k, unsigned n, unsigned rows, unsigned format, unsigned base, unsigned ldc) {
  SHARED float tmp[128];
  SHARED float partial[8][128];
  unsigned col = BID % n, row = BID / n * 8;
  if (rows == 1) {
    float sum = 0;
    for (unsigned i = TID; i < k; i += 128)
      sum = fma(a[i], weight(b, col * k + i, format), sum);
    float result = reduce128(sum, tmp, 0);
    if (!TID) out[base + col] = result;
  } else {
    float sum[8] = {0};
    for (unsigned i = TID; i < k; i += 128) {
      float w = weight(b, col * k + i, format);
      #pragma unroll
      for (unsigned r = 0; r < 8; ++r) sum[r] = fma(a[(row + r) * k + i], w, sum[r]);
    }
    // Transpose the partial sums so each row uses 16 lanes to reduce
    // its 128 contributions before the final tree reduction.
    for (unsigned r = 0; r < 8; ++r) partial[r][TID] = sum[r];
    SYNC();
    unsigned r = TID / 16, lane = TID % 16;
    float v = 0;
    for (unsigned i = lane; i < 128; i += 16) v += partial[r][i];
    tmp[TID] = v;
    SYNC();
    for (unsigned d = 8; d; d /= 2) {
      if (lane < d) tmp[TID] += tmp[TID + d];
      SYNC();
    }
    if (!lane) out[base + (row + r) * ldc + col] = tmp[TID];
  }
}

// One workgroup per (batch, query, head, logical page). All scores stay
// in shared memory. Pages are feature-major with 128 adjacent FP16 tokens.
ENTRY void page_attention(GLOBAL const float* q, GLOBAL const u16* kv, GLOBAL const unsigned* mapping,
                          GLOBAL float* parts, unsigned heads, unsigned kvheads, unsigned rows,
                          unsigned pages, unsigned first, unsigned count, unsigned paged) {
  unsigned v = BID / count, page = BID % count, logical = first + page;
  unsigned row = v / heads % rows, batch = v / (heads * rows);
  if (rows > 1 && logical * 128 > row) return;
  unsigned physical = paged ? mapping[logical] : page;
  unsigned h = (v % heads) / (heads / kvheads);
  unsigned base = ((batch * count + physical) * kvheads + h) * 32768;
  SHARED float scratch[128];
  float score = 0;
  #pragma unroll 4
  for (unsigned d = 0; d < 128; ++d) score = fma(q[v * 128 + d], FP16(kv, base + 128 * d + TID), score);
  score *= 0.08838834764831845f;
  if (rows > 1 && logical * 128 + TID > row) score = -3.4e38f;
  float peak = reduce128(score, scratch, 1);
  float p = exp(score - peak);
  float total = reduce128(p, scratch, 0);
  unsigned dst = (v * pages + logical) * 130;
  if (!TID) {
    parts[dst + 128] = peak;
    parts[dst + 129] = total;
  }
  // Cooperatively read V in strips, avoiding strided per-lane loads.
  SHARED float strip[8][128];
  float result = 0;
  for (unsigned d = 0; d < 128; d += 8) {
    for (unsigned r = 0; r < 8; ++r)
      strip[r][TID] = FP16(kv, base + 16384 + (d + r) * 128 + TID) * p;
    SYNC();
    unsigned r = TID / 16, lane = TID % 16;
    float val = 0;
    for (unsigned i = lane; i < 128; i += 16) val += strip[r][i];
    SYNC();
    strip[r][lane] = val;
    SYNC();
    if (TID >= d && TID < d + 8)
      for (unsigned i = 0; i < 16; ++i) result += strip[TID - d][i];
    SYNC();
  }
  parts[dst + TID] = result;
}

// Decoder blocks include the newly projected key and value in addition to
// the historical cache. Standalone attention uses only the supplied cache.
ENTRY void finish_attention(GLOBAL const float* parts, GLOBAL float* out, GLOBAL const float* qkv,
                            unsigned heads, unsigned kvheads, unsigned pages, unsigned rows, unsigned append) {
  SHARED float scratch[128];
  unsigned n = rows == 1 ? pages : BID / heads % rows / 128 + 1;
  unsigned start = BID * pages * 130;
  float peak = -3.4e38f;
  float score = 0;
  unsigned key = (heads + BID / (heads / kvheads)) * 128;
  if (append) {
    score = reduce128(qkv[BID * 128 + TID] * qkv[key + TID], scratch, 0) * 0.08838834764831845f;
    peak = score;
  }
  for (unsigned i = 0; i < n; ++i) peak = fmax(peak, parts[start + i * 130 + 128]);
  float v = 0, sum = 0;
  for (unsigned i = 0; i < n; ++i) {
    unsigned j = start + i * 130;
    float s = exp(parts[j + 128] - peak);
    v = fma(s, parts[j + TID], v);
    sum = fma(s, parts[j + 129], sum);
  }
  if (append) {
    float p = exp(score - peak);
    sum += p;
    v += p * qkv[key + kvheads * 128 + TID];
  }
  out[BID * 128 + TID] = v / sum;
}

ENTRY void rms(GLOBAL const float* x, GLOBAL float* out, unsigned n) {
  SHARED float scratch[128];
  float norm = 0;
  for (unsigned i = TID; i < n; i += 128) norm = fma(x[i], x[i], norm);
  norm = 1.0f / sqrt(reduce128(norm, scratch, 0) / n + 1e-5f);
  for (unsigned i = TID; i < n; i += 128) out[i] = x[i] * norm;
}

ENTRY void residual(GLOBAL const float* x, GLOBAL float* y) {
  unsigned i = BID * 128 + TID;
  y[i] += x[i];
}

ENTRY void swiglu(GLOBAL float* gate, unsigned n) {
  unsigned i = BID * 128 + TID;
  gate[i] = (gate[i] / (1.0f + exp(-gate[i]))) * gate[i + n];
}

ENTRY void copy_words(GLOBAL const unsigned* a, GLOBAL unsigned* b) {
  unsigned i = BID * 128 + TID;
  b[i] = a[i];
}

ENTRY void arithmetic(GLOBAL float* out, unsigned iterations) {
  unsigned i = BID * 128 + TID;
  float x = (float)(i % 7), y = x + 1, z = x + 2, w = x + 3;
  for (unsigned j = 0; j < iterations; ++j) {
    x = fma(x, 0.9990234375f, 1.0f);
    y = fma(y, 0.9990234375f, 2.0f);
    z = fma(z, 0.9990234375f, 3.0f);
    w = fma(w, 0.9990234375f, 4.0f);
  }
  out[i] = x + y + z + w;
}
)GPU";

}  // namespace aiz::bench::llm
