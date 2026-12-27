#pragma once

#include <aiz/bench/bench.h>

namespace aiz::bench {

inline bool integer(BenchMetric metric) {
  return metric == BenchMetric::Int4 || metric == BenchMetric::Int8;
}

inline const char* metricName(BenchMetric metric) {
  switch (metric) {
    case BenchMetric::Pcie: return "PCIe bandwidth";
    case BenchMetric::Memory: return "Memory copy";
    case BenchMetric::MatMul: return "FP32 MatMul";
    case BenchMetric::VramRead: return "VRAM Read";
    case BenchMetric::VramWrite: return "VRAM Write";
    case BenchMetric::VramCopy: return "VRAM Copy";
    case BenchMetric::Fp16: return "FP16";
    case BenchMetric::Fp32: return "FP32";
    case BenchMetric::Fp64: return "FP64";
    case BenchMetric::Int8: return "INT8";
    case BenchMetric::Int4: return "INT4";
    case BenchMetric::GemmFp16: return "FP16 GEMM";
    case BenchMetric::GemmBf16: return "BF16 GEMM";
    case BenchMetric::GemmInt8: return "INT8 GEMM";
    default: return "unknown";
  }
}

}  // namespace aiz::bench
