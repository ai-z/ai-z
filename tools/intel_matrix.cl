// Packed, row-major 32 x (2 * SG) output tiles. A is packed by 8 rows,
// B by 32-bit words down K. Each lane produces eight rows per instruction.
// The host supplies 16 FP16/BF16 or 32 signed byte pairs per K step.
#if SG == 8
typedef int8 Left;
#else
typedef short8 Left;
#endif
#if defined(INT8)
typedef int8 Output;
#define MAD intel_sub_group_i8_i8_matrix_mad_k32
#elif defined(BF16)
typedef float8 Output;
#define MAD intel_sub_group_bf16_bf16_matrix_mad_k16
#else
typedef float8 Output;
#define MAD intel_sub_group_f16_f16_matrix_mad_k16
#endif

__attribute__((intel_reqd_sub_group_size(SG)))
__kernel void gemm(__global const Left *a, __global const int8 *b,
                   __global Output *c, uint n, uint steps) {
  const uint id = get_global_id(0);
  const uint col = (id / SG % (n / (2 * SG))) * (2 * SG) + id % SG;
  const uint row = (id / SG / (n / (2 * SG))) * 4;
  Output accum[4][2] = {0};
  // Each subgroup consumes four 8-row tiles from A and two SG-wide tiles from B.
  for (uint k = 0; k < steps; ++k) {
    int8 b0 = b[k * n + col];
    int8 b1 = b[k * n + col + SG];
    #pragma unroll
    for (uint r = 0; r < 4; ++r) {
      Left x = a[((row + r) * steps + k) * SG + id % SG];
      accum[r][0] = MAD(x, b0, accum[r][0]);
      accum[r][1] = MAD(x, b1, accum[r][1]);
    }
  }
  #pragma unroll
  for (uint r = 0; r < 4; ++r) {
    c[(row + r) * n + col] = accum[r][0];
    c[(row + r) * n + col + SG] = accum[r][1];
  }
}
