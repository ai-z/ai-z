#pragma once

#include <aiz/bench/bench.h>
#include <array>
#include <string_view>

namespace aiz::bench {

inline constexpr std::array categories{BenchCategory::Basic, BenchCategory::Inference, BenchCategory::Memory,
    BenchCategory::Projections, BenchCategory::Streaming, BenchCategory::Attention, BenchCategory::Blocks};

constexpr std::string_view categoryKey(BenchCategory category) {
  switch (category) {
    case BenchCategory::Basic: return "basic";
    case BenchCategory::Inference: return "inference";
    case BenchCategory::Memory: return "memory";
    case BenchCategory::Projections: return "projections";
    case BenchCategory::Streaming: return "streaming";
    case BenchCategory::Attention: return "attention";
    case BenchCategory::Blocks: return "blocks";
  }
  return {};
}

constexpr std::optional<BenchCategory> parseCategory(std::string_view key) {
  for (auto category : categories) if (categoryKey(category) == key) return category;
  return {};
}

constexpr bool advanced(BenchCategory category) {
  return category == BenchCategory::Projections || category == BenchCategory::Streaming ||
         category == BenchCategory::Attention || category == BenchCategory::Blocks;
}

enum class Rate { Bytes, FloatingPoint, Integer };
enum class Transfer { None, Read, Write, Copy, Bidirectional };

struct Metric {
  const char* key;  // Stable SDK identifier, independent of the display label.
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

constexpr Metric suiteMetric(BenchCategory category, const char* key, const char* name, const char* shortName,
                             Rate rate = Rate::FloatingPoint) {
  return {key, name, rate, Transfer::None, category, 0, shortName};
}

constexpr Metric describe(BenchMetric metric) {
  using C = BenchCategory;
  switch (metric) {
    case BenchMetric::Pcie: return {"pcie", "Host transfer", Rate::Bytes, Transfer::Bidirectional};
    case BenchMetric::Memory: return {"memory", "Memory copy", Rate::Bytes, Transfer::Copy};
    case BenchMetric::MatMul: return {"matmul", "FP32 MatMul", Rate::FloatingPoint};
    case BenchMetric::VramRead: return {"vram_read", "VRAM Read", Rate::Bytes, Transfer::Read};
    case BenchMetric::VramWrite: return {"vram_write", "VRAM Write", Rate::Bytes, Transfer::Write};
    case BenchMetric::VramCopy: return {"vram_copy", "VRAM Copy", Rate::Bytes, Transfer::Copy};
    case BenchMetric::Fp16: return {"fp16", "FP16", Rate::FloatingPoint};
    case BenchMetric::Fp32: return {"fp32", "FP32", Rate::FloatingPoint};
    case BenchMetric::Fp64: return {"fp64", "FP64", Rate::FloatingPoint};
    case BenchMetric::Int8: return {"int8", "INT8", Rate::Integer};
    case BenchMetric::Int4: return {"int4", "INT4", Rate::Integer};
    case BenchMetric::GemmFp16: return {"gemm_fp16", "FP16 GEMM", Rate::FloatingPoint};
    case BenchMetric::GemmBf16: return {"gemm_bf16", "BF16 GEMM", Rate::FloatingPoint};
    case BenchMetric::GemmInt8: return {"gemm_int8", "INT8 GEMM", Rate::Integer};
    case BenchMetric::DecodeProjection: return suiteMetric(C::Inference, "decode_projection", "Decode (1 row)", "Decode 1");
    case BenchMetric::PrefillProjection: return suiteMetric(C::Inference, "prefill_projection", "Prefill (128 rows)", "Pre 128");
    case BenchMetric::LargeDecode: return suiteMetric(C::Inference, "decode_100", "Decode 100% kept", "Dec 100%");
    case BenchMetric::Decode75: return suiteMetric(C::Inference, "decode_75", "Decode 75% kept", "Dec 75%");
    case BenchMetric::Decode50: return suiteMetric(C::Inference, "decode_50", "Decode 50% kept", "Dec 50%");
    case BenchMetric::Decode25: return suiteMetric(C::Inference, "decode_25", "Decode 25% kept", "Dec 25%");
    case BenchMetric::StreamedDecode: return suiteMetric(C::Inference, "streamed_decode", "Decode 0% kept", "Dec 0%");
    case BenchMetric::OverlapDecode: return suiteMetric(C::Inference, "overlap_decode", "Decode overlap", "Dec dbl");
    case BenchMetric::LargePrefill: return suiteMetric(C::Inference, "prefill_100", "Prefill 100% kept", "Pre 100%");
    case BenchMetric::Prefill75: return suiteMetric(C::Inference, "prefill_75", "Prefill 75% kept", "Pre 75%");
    case BenchMetric::Prefill50: return suiteMetric(C::Inference, "prefill_50", "Prefill 50% kept", "Pre 50%");
    case BenchMetric::Prefill25: return suiteMetric(C::Inference, "prefill_25", "Prefill 25% kept", "Pre 25%");
    case BenchMetric::StreamedPrefill: return suiteMetric(C::Inference, "streamed_prefill", "Prefill 0% kept", "Pre 0%");
    case BenchMetric::OverlapPrefill: return suiteMetric(C::Inference, "overlap_prefill", "Prefill overlap", "Pre dbl");
    case BenchMetric::Fp16Prefill: return suiteMetric(C::Inference, "fp16_prefill", "FP16 prefill 100%", "F16 100%");
    case BenchMetric::StreamedFp16Prefill: return suiteMetric(C::Inference, "streamed_fp16_prefill", "FP16 prefill 0%", "F16 0%");
    case BenchMetric::OverlapFp16Prefill: return suiteMetric(C::Inference, "overlap_fp16_prefill", "FP16 prefill dbl", "F16 dbl");
    case BenchMetric::ResidentLayers: return suiteMetric(C::Inference, "resident_layers", "3 layers resident", "3 local");
    case BenchMetric::StreamedLayers: return suiteMetric(C::Inference, "streamed_layers", "3 layers streamed", "3 strm");
    case BenchMetric::CpuOneLayer: return suiteMetric(C::Inference, "cpu_one_layer", "1 CPU + 2 GPU", "1C + 2G");
    case BenchMetric::CpuTwoLayers: return suiteMetric(C::Inference, "cpu_two_layers", "2 CPU + 1 GPU", "2C + 1G");
    case BenchMetric::GemvInt4: return suiteMetric(C::Inference, "gemv_int4", "INT4 GEMV", "Q4 GEMV");
    case BenchMetric::GemvInt8: return suiteMetric(C::Inference, "gemv_int8", "INT8 GEMV", "Q8 GEMV");
    case BenchMetric::Attention4K: return suiteMetric(C::Inference, "attention_4k", "KV attention 4K", "KV 4K", Rate::Bytes);
    case BenchMetric::Attention16K: return suiteMetric(C::Inference, "attention_16k", "KV attention 16K", "KV 16K", Rate::Bytes);
    case BenchMetric::Attention32K: return suiteMetric(C::Inference, "attention_32k", "KV attention 32K", "KV 32K", Rate::Bytes);
    case BenchMetric::Attention128K: return suiteMetric(C::Inference, "attention_128k", "KV attention 128K", "KV 128K", Rate::Bytes);
    case BenchMetric::FfnUpHalf: return suiteMetric(C::Projections, "ffn_up_fp16", "FFN up FP16", "FFN up F16");
    case BenchMetric::FfnUpBfloat: return suiteMetric(C::Projections, "ffn_up_bf16", "FFN up BF16", "FFN up BF");
    case BenchMetric::FfnUpQ8: return suiteMetric(C::Projections, "ffn_up_q8_0", "FFN up Q8_0", "FFN up Q8");
    case BenchMetric::FfnUpQ4: return suiteMetric(C::Projections, "ffn_up_q4_k", "FFN up Q4_K", "FFN up Q4");
    case BenchMetric::FfnDownHalf: return suiteMetric(C::Projections, "ffn_down_fp16", "FFN down FP16", "FFN down F16");
    case BenchMetric::FfnDownBfloat: return suiteMetric(C::Projections, "ffn_down_bf16", "FFN down BF16", "FFN down BF");
    case BenchMetric::FfnDownQ8: return suiteMetric(C::Projections, "ffn_down_q8_0", "FFN down Q8_0", "FFN down Q8");
    case BenchMetric::FfnDownQ4: return suiteMetric(C::Projections, "ffn_down_q4_k", "FFN down Q4_K", "FFN down Q4");
    case BenchMetric::QueryHalf: return suiteMetric(C::Projections, "query_fp16", "Query FP16", "Query F16");
    case BenchMetric::QueryBfloat: return suiteMetric(C::Projections, "query_bf16", "Query BF16", "Query BF");
    case BenchMetric::QueryQ8: return suiteMetric(C::Projections, "query_q8_0", "Query Q8_0", "Query Q8");
    case BenchMetric::QueryQ4: return suiteMetric(C::Projections, "query_q4_k", "Query Q4_K", "Query Q4");
    case BenchMetric::KeyValueHalf: return suiteMetric(C::Projections, "kv_fp16", "KV FP16", "KV F16");
    case BenchMetric::KeyValueBfloat: return suiteMetric(C::Projections, "kv_bf16", "KV BF16", "KV BF");
    case BenchMetric::KeyValueQ8: return suiteMetric(C::Projections, "kv_q8_0", "KV Q8_0", "KV Q8");
    case BenchMetric::KeyValueQ4: return suiteMetric(C::Projections, "kv_q4_k", "KV Q4_K", "KV Q4");
    case BenchMetric::TuneDecode: return suiteMetric(C::Streaming, "decode_pageable", "Decode pageable", "Dec page");
    case BenchMetric::TuneDecodePinned: return suiteMetric(C::Streaming, "decode_pinned", "Decode pinned", "Dec pin");
    case BenchMetric::TunePrefill: return suiteMetric(C::Streaming, "prefill_pageable", "Prefill pageable", "Pre page");
    case BenchMetric::TunePrefillPinned: return suiteMetric(C::Streaming, "prefill_pinned", "Prefill pinned", "Pre pin");
    case BenchMetric::Split1: return suiteMetric(C::Streaming, "split_1", "Split 1 thread", "Split 1");
    case BenchMetric::Split2: return suiteMetric(C::Streaming, "split_2", "Split 2 threads", "Split 2");
    case BenchMetric::Split4: return suiteMetric(C::Streaming, "split_4", "Split 4 threads", "Split 4");
    case BenchMetric::Split8: return suiteMetric(C::Streaming, "split_8", "Split 8 threads", "Split 8");
    case BenchMetric::Mha: return suiteMetric(C::Attention, "mha_4k", "MHA 4K", "MHA 4K", Rate::Bytes);
    case BenchMetric::Mqa: return suiteMetric(C::Attention, "mqa_4k", "MQA 4K", "MQA 4K", Rate::Bytes);
    case BenchMetric::Gqa: return suiteMetric(C::Attention, "gqa_4k", "GQA 4K", "GQA 4K", Rate::Bytes);
    case BenchMetric::Gqa16: return suiteMetric(C::Attention, "gqa_16k", "GQA 16K", "GQA 16K", Rate::Bytes);
    case BenchMetric::Gqa32: return suiteMetric(C::Attention, "gqa_32k", "GQA 32K", "GQA 32K", Rate::Bytes);
    case BenchMetric::Gqa128: return suiteMetric(C::Attention, "gqa_128k", "GQA 128K", "GQA 128K", Rate::Bytes);
    case BenchMetric::GqaBatch: return suiteMetric(C::Attention, "gqa_4k_batch4", "GQA 4K batch 4", "GQA B4", Rate::Bytes);
    case BenchMetric::GqaPaged: return suiteMetric(C::Attention, "gqa_4k_paged", "GQA 4K paged", "GQA page", Rate::Bytes);
    case BenchMetric::GqaOffload: return suiteMetric(C::Attention, "gqa_4k_host", "GQA 4K host KV", "GQA host", Rate::Bytes);
    case BenchMetric::GqaCausal: return suiteMetric(C::Attention, "gqa_prefill_128", "GQA prefill 128", "Causal128", Rate::Bytes);
    case BenchMetric::GqaCausal512: return suiteMetric(C::Attention, "gqa_prefill_512", "GQA prefill 512", "Causal512", Rate::Bytes);
    case BenchMetric::SmallLocal: return suiteMetric(C::Blocks, "block_1k_resident", "1K resident", "1K local");
    case BenchMetric::SmallFfn: return suiteMetric(C::Blocks, "block_1k_stream_ffn", "1K stream FFN", "1K FFN");
    case BenchMetric::SmallStream: return suiteMetric(C::Blocks, "block_1k_stream_all", "1K stream all", "1K all");
    case BenchMetric::MediumLocal: return suiteMetric(C::Blocks, "block_2k_resident", "2K resident", "2K local");
    case BenchMetric::MediumFfn: return suiteMetric(C::Blocks, "block_2k_stream_ffn", "2K stream FFN", "2K FFN");
    case BenchMetric::MediumStream: return suiteMetric(C::Blocks, "block_2k_stream_all", "2K stream all", "2K all");
    case BenchMetric::Transfer4KiB: return {"transfer_4kib", "4 KiB", Rate::Bytes, Transfer::Bidirectional, BenchCategory::Memory, 4u << 10};
    case BenchMetric::Transfer1MiB: return {"transfer_1mib", "1 MiB", Rate::Bytes, Transfer::Bidirectional, BenchCategory::Memory, 1u << 20};
    case BenchMetric::Transfer64MiB: return {"transfer_64mib", "64 MiB", Rate::Bytes, Transfer::Bidirectional, BenchCategory::Memory, 64u << 20};
    case BenchMetric::Copy32KiB: return {"copy_32kib", "Copy 32 KiB", Rate::Bytes, Transfer::Copy, BenchCategory::Memory, 32u << 10};
    case BenchMetric::Copy1MiB: return {"copy_1mib", "Copy 1 MiB", Rate::Bytes, Transfer::Copy, BenchCategory::Memory, 1u << 20};
    case BenchMetric::Copy32MiB: return {"copy_32mib", "Copy 32 MiB", Rate::Bytes, Transfer::Copy, BenchCategory::Memory, 32u << 20};
    case BenchMetric::Count: break;
  }
  return {"", "unknown", Rate::FloatingPoint};
}

constexpr bool integer(BenchMetric metric) { return describe(metric).rate == Rate::Integer; }
constexpr const char* metricName(BenchMetric metric) { return describe(metric).name; }

}  // namespace aiz::bench
