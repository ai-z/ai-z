#pragma once

#include <aiz/bench/bench.h>
#include <array>
#include <string_view>

namespace aiz::bench {

inline constexpr std::array categories{BenchCategory::Basic, BenchCategory::Inference, BenchCategory::Memory};

constexpr std::string_view categoryKey(BenchCategory category) {
  switch (category) {
    case BenchCategory::Basic: return "basic";
    case BenchCategory::Inference: return "inference";
    case BenchCategory::Memory: return "memory";
  }
  return {};
}

constexpr std::optional<BenchCategory> parseCategory(std::string_view key) {
  for (auto category : categories) if (categoryKey(category) == key) return category;
  return {};
}

enum class Rate { Bytes, FloatingPoint, Integer };
enum class Transfer { None, Read, Write, Copy, Bidirectional };

struct Metric {
  const char* name;
  Rate rate;
  Transfer transfer = Transfer::None;
  BenchCategory category = BenchCategory::Basic;
  std::size_t bytes = 0;  // Bytes per buffer for fixed-size copy tests.

  constexpr bool memory() const { return rate == Rate::Bytes; }
  constexpr bool bidirectional() const { return transfer == Transfer::Bidirectional; }
  constexpr const char* unit() const {
    return memory() ? "GB/s" : rate == Rate::Integer ? "GOPS" : "GFLOPS";
  }
};

constexpr Metric describe(BenchMetric metric) {
  switch (metric) {
    case BenchMetric::Pcie: return {"Host transfer", Rate::Bytes, Transfer::Bidirectional};
    case BenchMetric::Memory: return {"Memory copy", Rate::Bytes, Transfer::Copy};
    case BenchMetric::MatMul: return {"FP32 MatMul", Rate::FloatingPoint};
    case BenchMetric::VramRead: return {"VRAM Read", Rate::Bytes, Transfer::Read};
    case BenchMetric::VramWrite: return {"VRAM Write", Rate::Bytes, Transfer::Write};
    case BenchMetric::VramCopy: return {"VRAM Copy", Rate::Bytes, Transfer::Copy};
    case BenchMetric::Fp16: return {"FP16", Rate::FloatingPoint};
    case BenchMetric::Fp32: return {"FP32", Rate::FloatingPoint};
    case BenchMetric::Fp64: return {"FP64", Rate::FloatingPoint};
    case BenchMetric::Int8: return {"INT8", Rate::Integer};
    case BenchMetric::Int4: return {"INT4", Rate::Integer};
    case BenchMetric::GemmFp16: return {"FP16 GEMM", Rate::FloatingPoint};
    case BenchMetric::GemmBf16: return {"BF16 GEMM", Rate::FloatingPoint};
    case BenchMetric::GemmInt8: return {"INT8 GEMM", Rate::Integer};
    case BenchMetric::DecodeProjection: return {"Decode (1 row)", Rate::FloatingPoint, Transfer::None, BenchCategory::Inference};
    case BenchMetric::PrefillProjection: return {"Prefill (128 rows)", Rate::FloatingPoint, Transfer::None, BenchCategory::Inference};
    case BenchMetric::LargeDecode: return {"Decode 64 MiB", Rate::FloatingPoint, Transfer::None, BenchCategory::Inference};
    case BenchMetric::LargePrefill: return {"Prefill 64 MiB", Rate::FloatingPoint, Transfer::None, BenchCategory::Inference};
    case BenchMetric::StreamedDecode: return {"Decode streamed", Rate::FloatingPoint, Transfer::None, BenchCategory::Inference};
    case BenchMetric::StreamedPrefill: return {"Prefill streamed", Rate::FloatingPoint, Transfer::None, BenchCategory::Inference};
    case BenchMetric::ResidentLayers: return {"3 layers resident", Rate::FloatingPoint, Transfer::None, BenchCategory::Inference};
    case BenchMetric::StreamedLayers: return {"3 layers streamed", Rate::FloatingPoint, Transfer::None, BenchCategory::Inference};
    case BenchMetric::Transfer4KiB: return {"4 KiB", Rate::Bytes, Transfer::Bidirectional, BenchCategory::Memory, 4u << 10};
    case BenchMetric::Transfer1MiB: return {"1 MiB", Rate::Bytes, Transfer::Bidirectional, BenchCategory::Memory, 1u << 20};
    case BenchMetric::Transfer64MiB: return {"64 MiB", Rate::Bytes, Transfer::Bidirectional, BenchCategory::Memory, 64u << 20};
    case BenchMetric::Copy32KiB: return {"Copy 32 KiB", Rate::Bytes, Transfer::Copy, BenchCategory::Memory, 32u << 10};
    case BenchMetric::Copy1MiB: return {"Copy 1 MiB", Rate::Bytes, Transfer::Copy, BenchCategory::Memory, 1u << 20};
    case BenchMetric::Copy32MiB: return {"Copy 32 MiB", Rate::Bytes, Transfer::Copy, BenchCategory::Memory, 32u << 20};
  }
  return {"unknown", Rate::FloatingPoint};
}

constexpr bool integer(BenchMetric metric) { return describe(metric).rate == Rate::Integer; }
constexpr const char* metricName(BenchMetric metric) { return describe(metric).name; }

}  // namespace aiz::bench
