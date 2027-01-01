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
  const char* shortName = nullptr;

  constexpr bool memory() const { return rate == Rate::Bytes; }
  constexpr bool bidirectional() const { return transfer == Transfer::Bidirectional; }
  constexpr const char* unit() const {
    return memory() ? "GB/s" : rate == Rate::Integer ? "GOPS" : "GFLOPS";
  }
};

constexpr Metric inferenceMetric(const char* name, const char* shortName, Rate rate = Rate::FloatingPoint) {
  return {name, rate, Transfer::None, BenchCategory::Inference, 0, shortName};
}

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
    case BenchMetric::DecodeProjection: return inferenceMetric("Decode (1 row)", "Decode 1");
    case BenchMetric::PrefillProjection: return inferenceMetric("Prefill (128 rows)", "Pre 128");
    case BenchMetric::LargeDecode: return inferenceMetric("Decode 100% kept", "Dec 100%");
    case BenchMetric::Decode75: return inferenceMetric("Decode 75% kept", "Dec 75%");
    case BenchMetric::Decode50: return inferenceMetric("Decode 50% kept", "Dec 50%");
    case BenchMetric::Decode25: return inferenceMetric("Decode 25% kept", "Dec 25%");
    case BenchMetric::StreamedDecode: return inferenceMetric("Decode 0% kept", "Dec 0%");
    case BenchMetric::OverlapDecode: return inferenceMetric("Decode overlap", "Dec dbl");
    case BenchMetric::LargePrefill: return inferenceMetric("Prefill 100% kept", "Pre 100%");
    case BenchMetric::Prefill75: return inferenceMetric("Prefill 75% kept", "Pre 75%");
    case BenchMetric::Prefill50: return inferenceMetric("Prefill 50% kept", "Pre 50%");
    case BenchMetric::Prefill25: return inferenceMetric("Prefill 25% kept", "Pre 25%");
    case BenchMetric::StreamedPrefill: return inferenceMetric("Prefill 0% kept", "Pre 0%");
    case BenchMetric::OverlapPrefill: return inferenceMetric("Prefill overlap", "Pre dbl");
    case BenchMetric::Fp16Prefill: return inferenceMetric("FP16 prefill 100%", "F16 100%");
    case BenchMetric::StreamedFp16Prefill: return inferenceMetric("FP16 prefill 0%", "F16 0%");
    case BenchMetric::OverlapFp16Prefill: return inferenceMetric("FP16 prefill dbl", "F16 dbl");
    case BenchMetric::ResidentLayers: return inferenceMetric("3 layers resident", "3 local");
    case BenchMetric::StreamedLayers: return inferenceMetric("3 layers streamed", "3 strm");
    case BenchMetric::CpuOneLayer: return inferenceMetric("1 CPU + 2 GPU", "1C + 2G");
    case BenchMetric::CpuTwoLayers: return inferenceMetric("2 CPU + 1 GPU", "2C + 1G");
    case BenchMetric::GemvInt4: return inferenceMetric("INT4 GEMV", "Q4 GEMV");
    case BenchMetric::GemvInt8: return inferenceMetric("INT8 GEMV", "Q8 GEMV");
    case BenchMetric::Attention4K: return inferenceMetric("KV attention 4K", "KV 4K", Rate::Bytes);
    case BenchMetric::Attention16K: return inferenceMetric("KV attention 16K", "KV 16K", Rate::Bytes);
    case BenchMetric::Attention32K: return inferenceMetric("KV attention 32K", "KV 32K", Rate::Bytes);
    case BenchMetric::Attention128K: return inferenceMetric("KV attention 128K", "KV 128K", Rate::Bytes);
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
