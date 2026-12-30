#pragma once

#include "gpu_matrix.h"

namespace aiz::bench {

// Row-major A[M,K] times B[K,N]. The OpenCL reduction reads each weight
// column contiguously, so only its physical B buffer is transposed.
struct MatMulWorkload {
  unsigned rows, depth, cols;
  std::vector<float> a, b;

  explicit MatMulWorkload(BenchMetric metric, bool transposeWeights = false)
      : rows(metric == BenchMetric::MatMul ? 512 : metric == BenchMetric::DecodeProjection ? 1 : 128),
        depth(metric == BenchMetric::MatMul ? 512 : 1024), cols(metric == BenchMetric::MatMul ? 512 : 2048),
        a(rows * depth), b(depth * cols) {
    for (unsigned row = 0; row < rows; ++row)
      for (unsigned k = 0; k < depth; ++k) a[row * depth + k] = static_cast<float>(matrix::element(row, k));
    for (unsigned k = 0; k < depth; ++k)
      for (unsigned col = 0; col < cols; ++col)
        b[transposeWeights ? col * depth + k : k * cols + col] = static_cast<float>(matrix::element(k + 7, col + 13));
  }

  bool verified(const float* output) const {
    for (unsigned row : {0u, std::min(1u, rows - 1), std::min(31u, rows - 1), rows / 2, rows - 1}) {
      for (unsigned col : {0u, 1u, 31u, cols / 2, cols - 1}) {
        float expected = 0;
        for (unsigned k = 0; k < depth; ++k) expected += a[row * depth + k] * matrix::element(k + 7, col + 13);
        if (output[row * cols + col] != expected) return false;
      }
    }
    return true;
  }

  BenchResult result(const KernelTiming& timing, const char* implementation) const {
    if (!timing.valid()) return {false, "Invalid matrix multiplication timing"};
    const double rate = 2.0 * rows * depth * cols * timing.dispatches / timing.seconds / 1e9;
    const auto workload = std::to_string(rows) + " x " + std::to_string(depth) + " x " +
                          std::to_string(cols) + ", FP32, " + implementation;
    std::ostringstream summary;
    summary << std::fixed << std::setprecision(2) << rate << " GFLOPS (" << workload << ")";
    if (rows != depth || depth != cols) summary << " (" << timing.seconds * 1e6 / timing.dispatches << " us/projection)";
    timing.describe(summary);
    return {true, summary.str(), rate, std::nullopt, false, workload};
  }
};
}  // namespace aiz::bench
