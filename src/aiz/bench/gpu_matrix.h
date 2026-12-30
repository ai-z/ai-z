#pragma once

#include "gpu_compute.h"

#include <vector>

namespace aiz::bench::matrix {

inline bool isGemm(BenchMetric m) {
  return m == BenchMetric::GemmFp16 || m == BenchMetric::GemmBf16 || m == BenchMetric::GemmInt8;
}

// A and B use small, signed, exactly representable values. Keep the CPU
// reference in ordinary row/column coordinates independent of GPU packing.
inline int element(unsigned row, unsigned col) {
  const auto bits = (row * 2654435761u + col * 2246822519u) ^ (row * col * 3266489917u);
  return static_cast<int>(bits >> 30) - 2;
}

struct Plan {
  static constexpr unsigned n = 2048;
  static constexpr unsigned items = n * n / (32 * 2);
  BenchMetric metric;
  unsigned subgroup = 0;  // Zero selects standard column-major BLAS layout.
  bool transposeLeft = false;  // Store A transposed for a BLAS transA call.
  bool integer() const { return bench::integer(metric); }
  unsigned depth() const { return integer() ? 32 : 16; }
  unsigned steps() const { return n / depth(); }
  unsigned bytes() const { return integer() ? 1 : 2; }

  // Layout matches tools/intel_matrix.cl. A distributes K across lanes
  // and B packs one column of a K step into eight consecutive words.
  unsigned left(unsigned row, unsigned k) const {
    if (!subgroup) return transposeLeft ? row * n + k : k * n + row;
    const unsigned pack = depth() / subgroup;
    return ((row / 8 * (n / pack) + k / pack) * 8 + row % 8) * pack + k % pack;
  }
  unsigned right(unsigned k, unsigned col) const {
    if (!subgroup) return col * n + k;
    return (k / depth() * n + col) * depth() + k % depth();
  }
  unsigned output(unsigned row, unsigned col) const {
    if (!subgroup) return col * n + row;
    return (row / 8 * n + col) * 8 + row % 8;
  }

  int operand(bool a, unsigned row, unsigned col) const {
    // C[0,0] = 64*64 + 1*1. A binary16 accumulator cannot retain 4097.
    if (!integer() && (a ? row : col) == 0) {
      const auto k = a ? col : row;
      return k == 0 ? 64 : k == 1 ? 1 : 0;
    }
    return a ? element(row, col) : element(row + 7, col + 13);
  }

  std::vector<std::uint8_t> input(bool a) const {
    std::vector<std::uint8_t> data(n * n * bytes());
    constexpr std::uint16_t half[]{0xc000, 0xbc00, 0, 0x3c00};
    constexpr std::uint16_t bfloat[]{0xc000, 0xbf80, 0, 0x3f80};
    for (unsigned i = 0; i < n; ++i) {
      for (unsigned j = 0; j < n; ++j) {
        const unsigned offset = (a ? left(i, j) : right(i, j)) * bytes();
        const int value = operand(a, i, j);
        if (integer()) data[offset] = static_cast<std::uint8_t>(value);
        else {
          const bool fp16 = metric == BenchMetric::GemmFp16;
          const std::uint16_t bits = value == 64 ? (fp16 ? 0x5400 : 0x4280)
                                                 : (fp16 ? half : bfloat)[value + 2];
          std::memcpy(data.data() + offset, &bits, sizeof(bits));
        }
      }
    }
    return data;
  }

  int expected(unsigned row, unsigned col) const {
    int sum = 0;
    for (unsigned k = 0; k < n; ++k) sum += operand(true, row, k) * operand(false, k, col);
    return sum;
  }

  template <class Multiply>
  void multiply(Multiply gemm) const {
    if (integer()) {
      const std::int32_t alpha = 1, beta = 0;
      gemm(&alpha, &beta);
    } else {
      const float alpha = 1, beta = 0;
      gemm(&alpha, &beta);
    }
  }

  template <class Read>
  BenchResult result(KernelTiming timing, Read read, const std::string& library = {}) const {
    if (!timing.valid()) return {false, "Invalid matrix timing"};
    // Exercise tile boundaries, all eight output lanes and distant groups.
    constexpr unsigned indices[]{0, 1, 7, 8, 15, 16, 31, 32, 341, 1026, 1772, 2047};
    for (auto i : indices) {
      for (auto j : indices) {
        auto bits = read(output(i, j));
        const auto expectedValue = expected(i, j);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        if (integer() ? bits != static_cast<std::uint32_t>(expectedValue) : value != expectedValue)
          return {false, "Matrix verification failed at (" + std::to_string(i) + ", " + std::to_string(j) + ")"};
      }
    }
    const double rate = 2.0 * n * n * n * timing.dispatches / timing.seconds / 1e9;
    if (!std::isfinite(rate) || rate <= 0) return {false, "Invalid matrix throughput"};
    std::ostringstream conditions;
    conditions << n << " x " << n << " x " << n << ", " << (integer() ? "INT32" : "FP32") << " accumulation";
    if (subgroup) conditions << ", DPAS SIMD" << subgroup;
    if (transposeLeft) conditions << ", TN layout";
    if (!library.empty()) conditions << ", " << library;
    conditions << ", device-timed batch";
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << rate << (integer() ? " GOPS" : " GFLOPS")
        << " (" << conditions.str() << ")";
    timing.describe(out);
    return {true, out.str(), rate, std::nullopt, false, conditions.str()};
  }
};

}  // namespace aiz::bench::matrix
