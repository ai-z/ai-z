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
  std::string workload{};  // Conditions that must match for a device comparison.
};

class IBenchmark {
public:
  virtual ~IBenchmark() = default;
  virtual std::string name() const = 0;
  virtual bool isAvailable() const = 0;
  virtual BenchResult run() = 0;
  virtual std::string unavailableReason() const { return {}; }
};

enum class BenchCategory { Basic, Inference, Memory };
enum class BenchMetric {
  Pcie, VramRead, VramWrite, VramCopy, Fp16, Fp32, Fp64, Int8, Int4, MatMul, Memory,
  GemmFp16, GemmBf16, GemmInt8, DecodeProjection, PrefillProjection,
  Transfer4KiB, Transfer1MiB, Transfer64MiB, Copy32KiB, Copy1MiB, Copy32MiB,
  LargeDecode, StreamedDecode, LargePrefill, StreamedPrefill, ResidentLayers, StreamedLayers
};

struct BenchSpec {
  BenchMetric metric;
  std::string backend;  // Stable key for navigation and backend selection.
  std::unique_ptr<IBenchmark> benchmark;
  std::string version{};

  std::string title() const {
    auto name = benchmark ? benchmark->name() : "(null)";
    if (!version.empty() && name.starts_with(backend + " ")) name.insert(backend.size(), " " + version);
    return name;
  }
};

}  // namespace aiz
