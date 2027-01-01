#pragma once

#include "matmul_workload.h"

#include <stdexcept>
#include <vector>

namespace aiz::bench {

inline BenchResult primitiveResult(const KernelTiming& timing, double work, const char* unit,
                                   const std::string& workload) {
  if (!timing.valid()) return {false, "Invalid inference timing"};
  const auto rate = work / timing.seconds / 1e9;
  if (!std::isfinite(rate) || rate <= 0) return {false, "Invalid inference rate"};
  std::ostringstream out;
  out << std::fixed << std::setprecision(2) << rate << " " << unit << " ("
      << timing.seconds * 1e6 << " us/query) (" << workload << ")";
  timing.describe(out);
  return {true, out.str(), rate, std::nullopt, false, workload};
}

constexpr unsigned gemvBits(BenchMetric metric) {
  return metric == BenchMetric::GemvInt4 ? 4 : metric == BenchMetric::GemvInt8 ? 8 : 0;
}

constexpr unsigned attentionTokens(BenchMetric metric) {
  switch (metric) {
    case BenchMetric::Attention4K: return 4096;
    case BenchMetric::Attention16K: return 16384;
    case BenchMetric::Attention32K: return 32768;
    case BenchMetric::Attention128K: return 131072;
    default: return 0;
  }
}

// Repeatable, nonuniform synthetic inputs. Use the upper bits for short fields.
inline unsigned inferenceSample(unsigned index) {
  unsigned x = index * 2654435761u + 2246822519u;
  x = (x ^ (x >> 16)) * 3266489917u;
  return x ^ (x >> 13);
}

struct QuantizedGemv {
  static constexpr unsigned width = 4096, group = 32;
  static constexpr std::size_t weightBytes(unsigned bits) { return width * width * bits / 8; }

  unsigned bits;
  std::vector<std::uint16_t> activations;
  std::vector<std::uint8_t> packed;
  std::vector<float> scales, expected;

  explicit QuantizedGemv(unsigned precision)
      : bits(precision), activations(width), packed(weightBytes(bits)), scales(width * width / group), expected(width) {
    if (bits != 4 && bits != 8) throw std::invalid_argument("Expected 4-bit or 8-bit weights");
    // Exact binary16 values. The CPU reference uses the corresponding
    // numbers directly, independently of half conversion and bit unpacking.
    constexpr std::uint16_t half[]{0xbe00, 0xb800, 0x3a00, 0x3d00};
    constexpr float values[]{-1.5f, -0.5f, 0.75f, 1.25f};
    std::array<float, width> input{};
    for (unsigned k = 0; k < width; ++k) {
      const unsigned seed = inferenceSample(k) >> 30;
      activations[k] = half[seed];
      input[k] = values[seed];
    }
    const unsigned limit = 1u << (bits - 1);
    for (unsigned g = 0; g < scales.size(); ++g)
      scales[g] = (inferenceSample(g + 97) & 1 ? 1.0f : 0.5f) / limit;
    for (unsigned col = 0; col < width; ++col) {
      for (unsigned k = 0; k < width; ++k) {
        const unsigned i = col * width + k;
        const int q = static_cast<int>(inferenceSample(i + 31) >> (32 - bits)) - static_cast<int>(limit);
        const auto code = static_cast<unsigned>(q) & (2 * limit - 1);
        packed[i * bits / 8] |= static_cast<std::uint8_t>(code << (i * bits % 8));
        expected[col] += input[k] * q * scales[i / group];
      }
    }
  }

  BenchResult result(const KernelTiming& timing) const {
    return primitiveResult(timing, 2.0 * width * width, "GFLOPS",
        "4096 x 4096 resident INT" + std::to_string(bits) +
        ", FP32 scale per 32, FP16 input, FP32 accumulation, host elapsed");
  }
};

// One decode query against a full FP32 key/value cache for one head.
// Both K and V are stored feature-major so adjacent lanes read adjacent tokens.
struct Attention {
  static constexpr unsigned width = 64;
  static constexpr std::size_t cacheBytes(unsigned tokens) { return 2 * sizeof(float) * tokens * width; }

  unsigned tokens;
  std::array<float, width> query{};
  std::vector<float> cache;
  std::array<double, width> expected{};

  explicit Attention(unsigned length) : tokens(length), cache(cacheBytes(tokens) / sizeof(float)) {
    if (!tokens) throw std::invalid_argument("Empty KV cache");
    for (unsigned d = 0; d < width; ++d) query[d] = inferenceSample(d + 13) & 1 ? 1.0f : -1.0f;
    for (unsigned i = 0; i < cache.size(); ++i)
      cache[i] = (static_cast<int>(inferenceSample(i) >> 24) - 128) / 64.0f;

    // Stable scaled dot-product attention. Use double for the entire CPU
    // reduction, independent of the workgroup reduction order.
    std::vector<double> scores(tokens);
    for (unsigned d = 0; d < width; ++d)
      for (unsigned t = 0; t < tokens; ++t) scores[t] += query[d] * cache[d * tokens + t] / 8.0;
    const auto peak = *std::max_element(scores.begin(), scores.end());
    double sum = 0;
    for (auto& x : scores) {
      x = std::exp(x - peak);
      sum += x;
    }
    for (unsigned d = 0; d < width; ++d) {
      for (unsigned t = 0; t < tokens; ++t) expected[d] += scores[t] * cache[(width + d) * tokens + t];
      expected[d] /= sum;
    }
  }

  bool verified(const float* out) const {
    for (unsigned d = 0; d < width; ++d)
      if (!std::isfinite(out[d]) || std::abs(out[d] - expected[d]) > 5e-5) return false;
    return true;
  }

  BenchResult result(const KernelTiming& timing, const std::string& method) const {
    return primitiveResult(timing, cacheBytes(tokens), "GB/s",
        std::to_string(tokens) + " tokens, 1 head x 64, resident FP32 K + V, " + method + ", host elapsed");
  }
};

constexpr bool inference(BenchMetric metric) {
  return describe(metric).category == BenchCategory::Inference;
}

constexpr bool prefill(BenchMetric metric) {
  return inference(metric) && !attentionTokens(metric) && !gemvBits(metric) && matMulPlan(metric).rows > 1;
}

inline std::string inferenceMemoryUnavailable(BenchMetric metric, bool integrated, std::size_t limit) {
  std::size_t bytes;
  if (auto tokens = attentionTokens(metric)) bytes = Attention::cacheBytes(tokens);
  else if (auto bits = gemvBits(metric)) bytes = QuantizedGemv::weightBytes(bits);
  else {
    const auto plan = matMulPlan(metric);
    if (plan.uploads && integrated) return "Weight streaming requires separate GPU memory";
    bytes = plan.deviceWeightBytes();
  }
  if (limit < bytes) return "Inference requires a buffer of " + std::to_string(bytes >> 20) + " MiB";
  return {};
}

}  // namespace aiz::bench
