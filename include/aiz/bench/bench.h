#pragma once

#include <memory>
#include <optional>
#include <string>

namespace aiz {

struct BenchResult {
  bool ok = false;
  std::string summary;
  // Keep the full report text alongside numbers for comparisons. Rates use
  // GB/s, GFLOPS or GOPS. One PCIe run measures both directions.
  std::optional<double> rate = std::nullopt;
  std::optional<double> txGBps = std::nullopt;
  bool emulated = false;
};

class IBenchmark {
public:
  virtual ~IBenchmark() = default;
  virtual std::string name() const = 0;
  virtual bool isAvailable() const = 0;
  virtual BenchResult run() = 0;
};

enum class BenchMetric { Pcie, VramRead, VramWrite, VramCopy, Fp16, Fp32, Fp64, Int8, Int4, MatMul, Memory };

struct BenchSpec {
  BenchMetric metric;
  std::string backend;
  std::unique_ptr<IBenchmark> benchmark;
};

}  // namespace aiz
