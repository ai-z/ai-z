#pragma once

#include <aiz/bench/bench.h>

namespace aiz::bench {

enum class Rate { Bytes, FloatingPoint, Integer };
enum class Transfer { None, Read, Write, Copy, Bidirectional };

struct Metric {
  const char* name;
  Rate rate;
  Transfer transfer = Transfer::None;

  constexpr bool memory() const { return rate == Rate::Bytes; }
  constexpr bool bidirectional() const { return transfer == Transfer::Bidirectional; }
  constexpr const char* unit() const {
    return memory() ? "GB/s" : rate == Rate::Integer ? "GOPS" : "GFLOPS";
  }
};

constexpr Metric describe(BenchMetric metric) {
  switch (metric) {
    case BenchMetric::Pcie: return {"PCIe bandwidth", Rate::Bytes, Transfer::Bidirectional};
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
  }
  return {"unknown", Rate::FloatingPoint};
}

constexpr bool integer(BenchMetric metric) { return describe(metric).rate == Rate::Integer; }
constexpr const char* metricName(BenchMetric metric) { return describe(metric).name; }

}  // namespace aiz::bench
