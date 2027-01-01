#pragma once

#include "gpu_matrix.h"

#include <stdexcept>

namespace aiz::bench {

// Row-major A[M,K] times B[K,N]. On the GPU each layer is divided into
// equal column tiles. Only the weight placement changes between paired runs.
struct MatMulPlan {
  unsigned rows, depth, cols;
  unsigned layers = 1, tiles = 1;
  unsigned uploads = 0;  // Trailing steps uploaded on every pass.
  bool overlap = false;
  unsigned cpuLayers = 0;
  bool fp16 = false;

  constexpr unsigned elementBytes() const { return fp16 ? 2 : 4; }
  constexpr unsigned steps() const { return layers * tiles; }
  constexpr unsigned tileCols() const { return cols / tiles; }
  constexpr std::size_t weightBytes() const { return std::size_t(elementBytes()) * depth * cols * layers; }
  constexpr std::size_t stepBytes() const { return weightBytes() / steps(); }
  constexpr unsigned firstGpuStep() const { return cpuLayers * tiles; }
  constexpr bool upload(unsigned step) const { return step >= steps() - uploads; }
  constexpr std::size_t residentBytes() const { return (steps() - firstGpuStep() - uploads) * stepBytes(); }
  constexpr std::size_t deviceWeightBytes() const {
    return residentBytes() + (overlap ? 2 : uploads ? 1 : 0) * stepBytes();
  }
  constexpr unsigned outputSize() const { return rows * cols * layers; }

  // Offsets in elements. The activation buffer holds the input followed by
  // each layer's result. The transposed weights are contiguous per tile.
  struct Offsets { unsigned input, output, hostWeight, deviceWeight; };
  constexpr Offsets offsets(unsigned step) const {
    const auto layer = step / tiles;
    const auto col = step % tiles * tileCols();
    const auto base = rows * depth + layer * rows * cols;
    const auto weight = step * tileCols() * depth;
    // Stream into a staging slot after the persistent GPU prefix. The
    // split workload stores only the suffix after the CPU layers.
    const unsigned slot = upload(step) ? steps() - uploads + (overlap ? step % 2 : 0) : step;
    return {layer ? base - rows * cols : 0, base + col, weight, (slot - firstGpuStep()) * tileCols() * depth};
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
    case BenchMetric::LargeDecode: return {1, 4096, 4096, 1, 8};
    case BenchMetric::Decode75: return {1, 4096, 4096, 1, 8, 2};
    case BenchMetric::Decode50: return {1, 4096, 4096, 1, 8, 4};
    case BenchMetric::Decode25: return {1, 4096, 4096, 1, 8, 6};
    case BenchMetric::StreamedDecode: return {1, 4096, 4096, 1, 8, 8};
    case BenchMetric::OverlapDecode: return {1, 4096, 4096, 1, 8, 8, true};
    case BenchMetric::LargePrefill: return {128, 4096, 4096, 1, 8};
    case BenchMetric::Prefill75: return {128, 4096, 4096, 1, 8, 2};
    case BenchMetric::Prefill50: return {128, 4096, 4096, 1, 8, 4};
    case BenchMetric::Prefill25: return {128, 4096, 4096, 1, 8, 6};
    case BenchMetric::StreamedPrefill: return {128, 4096, 4096, 1, 8, 8};
    case BenchMetric::OverlapPrefill: return {128, 4096, 4096, 1, 8, 8, true};
    case BenchMetric::Fp16Prefill: return {128, 4096, 4096, 1, 8, 0, false, 0, true};
    case BenchMetric::StreamedFp16Prefill: return {128, 4096, 4096, 1, 8, 8, false, 0, true};
    case BenchMetric::OverlapFp16Prefill: return {128, 4096, 4096, 1, 8, 8, true, 0, true};
    case BenchMetric::ResidentLayers: return {1, 4096, 4096, 3};
    case BenchMetric::StreamedLayers: return {1, 4096, 4096, 3, 1, 3};
    case BenchMetric::CpuOneLayer: return {1, 4096, 4096, 3, 1, 0, false, 1};
    case BenchMetric::CpuTwoLayers: return {1, 4096, 4096, 3, 1, 0, false, 2};
    default: throw std::invalid_argument("Unknown matrix workload");
  }
}

struct MatMulWorkload {
  MatMulPlan plan;
  std::vector<float> a, b;
  std::vector<float> layerReference;

  explicit MatMulWorkload(MatMulPlan shape, bool transposeWeights = false)
      : plan(shape), a(plan.rows * plan.depth), b(plan.weightBytes() / plan.elementBytes()) {
    const auto rows = plan.rows, depth = plan.depth, cols = plan.cols, layers = plan.layers;
    if (!rows || !depth || !cols || !layers || !plan.tiles || cols % plan.tiles)
      throw std::invalid_argument("Expected nonempty matrices and equal column tiles");
    if (plan.cpuLayers >= layers || plan.uploads > plan.steps() - plan.firstGpuStep() ||
        (plan.overlap && plan.uploads != plan.steps()))
      throw std::invalid_argument("Invalid layer or tile placement");
    if (layers > 1 && (rows != 1 || depth != cols)) throw std::invalid_argument("Expected square decode layers");
    for (unsigned row = 0; row < rows; ++row)
      for (unsigned k = 0; k < depth; ++k) a[row * depth + k] = static_cast<float>(matrix::element(row, k));

    // Decode reads each column contiguously. Pack outside timing, in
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

  // Single-threaded CPU prefix in the same column-contiguous layout as OpenCL.
  // The last vector crosses to the GPU once, inside each timed pass.
  void runCpuLayers(float* output) const {
    const float* input = a.data();
    for (unsigned layer = 0; layer < plan.cpuLayers; ++layer) {
      for (unsigned col = 0; col < plan.cols; ++col) {
        const auto* weights = b.data() + (layer * plan.cols + col) * plan.depth;
        float sum = 0;
        for (unsigned k = 0; k < plan.depth; ++k) sum += input[k] * weights[k];
        output[col] = sum;
      }
      input = output;
      output += plan.cols;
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

  BenchResult result(const KernelTiming& timing, const std::string& implementation, bool pinned = false) const {
    if (!timing.valid()) return {false, "Invalid matrix multiplication timing"};
    const auto rows = plan.rows, depth = plan.depth, cols = plan.cols, layers = plan.layers;
    const double rate = 2.0 * rows * depth * cols * layers * timing.dispatches / timing.seconds / 1e9;
    if (!std::isfinite(rate) || rate <= 0) return {false, "Invalid matrix multiplication rate"};
    std::ostringstream workload;
    if (layers > 1) workload << layers << " layers of ";
    workload << rows << " x " << depth << " x " << cols
             << (plan.fp16 ? ", FP16 inputs, FP32 accumulation, " : ", FP32, ");
    if (plan.cpuLayers)
      workload << plan.cpuLayers << " CPU layer(s), single thread, one activation upload, ";
    if (plan.steps() > 1) workload << (plan.residentBytes() >> 20) << " MiB resident, ";
    if (plan.uploads)
      workload << plan.uploads << " x " << (plan.stepBytes() >> 20) << " MiB uploads, "
               << (pinned ? "pinned, " : "pageable, ")
               << (plan.overlap ? "double-buffered, " : "serial, ");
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
