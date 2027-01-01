#pragma once

#include "gpu_matrix.h"

#include <stdexcept>

namespace aiz::bench {

// Row-major A[M,K] times B[K,N]. On the GPU each layer is divided into
// equal column tiles. Only the weight placement changes between paired runs.
struct MatMulPlan {
  unsigned rows, depth, cols;
  unsigned layers = 1, tiles = 1;
  bool streamed = false;

  constexpr unsigned steps() const { return layers * tiles; }
  constexpr unsigned tileCols() const { return cols / tiles; }
  constexpr std::size_t weightBytes() const { return sizeof(float) * depth * cols * layers; }
  constexpr std::size_t deviceWeightBytes() const { return streamed ? weightBytes() / steps() : weightBytes(); }
  constexpr unsigned outputSize() const { return rows * cols * layers; }

  // Offsets in floats. The activation buffer holds the input followed by
  // each layer's result. The transposed weights are contiguous per tile.
  struct Offsets { unsigned input, output, hostWeight, deviceWeight; };
  constexpr Offsets offsets(unsigned step) const {
    const auto layer = step / tiles;
    const auto col = step % tiles * tileCols();
    const auto base = rows * depth + layer * rows * cols;
    const auto weight = step * tileCols() * depth;
    return {layer ? base - rows * cols : 0, base + col, weight, streamed ? 0 : weight};
  }

  int weight(unsigned layer, unsigned k, unsigned col) const {
    const int value = matrix::element(k + 7, layer * cols + col + 13);
    // Center the chained weights on zero so even the third layer's
    // partial sums remain exactly representable FP32 integers.
    return layers > 1 && value == -2 ? 0 : value;
  }
};

constexpr MatMulPlan matMulPlan(BenchMetric metric) {
  switch (metric) {
    case BenchMetric::MatMul: return {512, 512, 512};
    case BenchMetric::DecodeProjection: return {1, 1024, 2048};
    case BenchMetric::PrefillProjection: return {128, 1024, 2048};
    case BenchMetric::LargeDecode:
    case BenchMetric::StreamedDecode: return {1, 4096, 4096, 1, 8, metric == BenchMetric::StreamedDecode};
    case BenchMetric::LargePrefill:
    case BenchMetric::StreamedPrefill: return {128, 4096, 4096, 1, 8, metric == BenchMetric::StreamedPrefill};
    case BenchMetric::ResidentLayers:
    case BenchMetric::StreamedLayers: return {1, 4096, 4096, 3, 1, metric == BenchMetric::StreamedLayers};
    default: throw std::invalid_argument("Unknown matrix workload");
  }
}

struct MatMulWorkload {
  MatMulPlan plan;
  std::vector<float> a, b;
  std::vector<float> layerReference;

  explicit MatMulWorkload(MatMulPlan shape, bool transposeWeights = false)
      : plan(shape), a(plan.rows * plan.depth), b(plan.weightBytes() / sizeof(float)) {
    const auto rows = plan.rows, depth = plan.depth, cols = plan.cols, layers = plan.layers;
    if (!rows || !depth || !cols || !layers || !plan.tiles || cols % plan.tiles)
      throw std::invalid_argument("Expected nonempty matrices and equal column tiles");
    if (layers > 1 && (rows != 1 || depth != cols)) throw std::invalid_argument("Expected square decode layers");
    for (unsigned row = 0; row < rows; ++row)
      for (unsigned k = 0; k < depth; ++k) a[row * depth + k] = static_cast<float>(matrix::element(row, k));

    // OpenCL reads each column contiguously. Pack outside timing, in
    // physical order so large weights don't require strided host writes.
    for (unsigned layer = 0; layer < layers; ++layer) {
      auto* weights = b.data() + layer * depth * cols;
      if (transposeWeights) {
        for (unsigned col = 0; col < cols; ++col)
          for (unsigned k = 0; k < depth; ++k)
            weights[col * depth + k] = static_cast<float>(plan.weight(layer, k, col));
      } else {
        for (unsigned k = 0; k < depth; ++k)
          for (unsigned col = 0; col < cols; ++col)
            weights[k * cols + col] = static_cast<float>(plan.weight(layer, k, col));
      }
    }
    if (layers > 1) {
      // Check every intermediate vector as well as the final one. Derive
      // the reference independently of the packed weights and GPU offsets.
      layerReference.resize(plan.outputSize());
      const float* input = a.data();
      for (unsigned layer = 0; layer < layers; ++layer) {
        auto* output = layerReference.data() + layer * cols;
        for (unsigned col = 0; col < cols; ++col) {
          int sum = 0;
          for (unsigned k = 0; k < depth; ++k) sum += static_cast<int>(input[k]) * plan.weight(layer, k, col);
          output[col] = static_cast<float>(sum);
        }
        input = output;
      }
    }
  }

  bool verified(const float* output) const {
    if (!layerReference.empty()) return std::equal(layerReference.begin(), layerReference.end(), output);
    const auto rows = plan.rows, depth = plan.depth, cols = plan.cols;
    for (unsigned row : {0u, std::min(1u, rows - 1), std::min(31u, rows - 1), rows / 2, rows - 1}) {
      const auto matches = [&](unsigned col) {
        float expected = 0;
        for (unsigned k = 0; k < depth; ++k) expected += a[row * depth + k] * plan.weight(0, k, col);
        return output[row * cols + col] == expected;
      };
      for (unsigned col : {0u, std::min(1u, cols - 1), std::min(31u, cols - 1), cols / 2, cols - 1})
        if (!matches(col)) return false;
      for (unsigned col = plan.tileCols(); col < cols; col += plan.tileCols())
        if (!matches(col - 1) || !matches(col)) return false;
      if (rows == 1) break;
    }
    return true;
  }

  BenchResult result(const KernelTiming& timing, const char* implementation) const {
    if (!timing.valid()) return {false, "Invalid matrix multiplication timing"};
    const auto rows = plan.rows, depth = plan.depth, cols = plan.cols, layers = plan.layers;
    const double rate = 2.0 * rows * depth * cols * layers * timing.dispatches / timing.seconds / 1e9;
    if (!std::isfinite(rate) || rate <= 0) return {false, "Invalid matrix multiplication rate"};
    std::ostringstream workload;
    if (layers > 1) workload << layers << " layers of ";
    workload << rows << " x " << depth << " x " << cols << ", FP32, ";
    if (plan.streamed)
      workload << plan.steps() << " x " << (plan.deviceWeightBytes() >> 20) << " MiB uploads, pageable, ";
    else if (plan.steps() > 1)
      workload << (plan.weightBytes() >> 20) << " MiB resident, ";
    workload << implementation;
    std::ostringstream summary;
    summary << std::fixed << std::setprecision(2) << rate << " GFLOPS";
    if (rows != depth || depth != cols) {
      const double seconds = timing.seconds / timing.dispatches;
      summary << " (" << seconds * 1e6 << (layers > 1 ? " us/chain" : " us/projection");
      if (plan.steps() > 1) summary << ", " << plan.weightBytes() / seconds / 1e9 << " GB/s weights";
      summary << ")";
    }
    summary << " (" << workload.str() << ")";
    timing.describe(summary);
    return {true, summary.str(), rate, std::nullopt, false, workload.str()};
  }
};
}  // namespace aiz::bench
