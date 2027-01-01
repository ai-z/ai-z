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

enum class BenchCategory { Basic, Inference, Memory, Projections, Streaming, Attention, Blocks };
enum class BenchMetric {
  Pcie, VramRead, VramWrite, VramCopy, Fp16, Fp32, Fp64, Int8, Int4, MatMul, Memory,
  GemmFp16, GemmBf16, GemmInt8, DecodeProjection, PrefillProjection,
  Transfer4KiB, Transfer1MiB, Transfer64MiB, Copy32KiB, Copy1MiB, Copy32MiB,
  LargeDecode, Decode75, Decode50, Decode25, StreamedDecode, OverlapDecode,
  LargePrefill, Prefill75, Prefill50, Prefill25, StreamedPrefill, OverlapPrefill,
  ResidentLayers, StreamedLayers, CpuOneLayer, CpuTwoLayers, GemvInt4, GemvInt8,
  Attention4K, Attention16K, Attention32K, Attention128K,
  Fp16Prefill, StreamedFp16Prefill, OverlapFp16Prefill,
  FfnUpHalf, FfnUpBfloat, FfnUpQ8, FfnUpQ4,
  FfnDownHalf, FfnDownBfloat, FfnDownQ8, FfnDownQ4,
  QueryHalf, QueryBfloat, QueryQ8, QueryQ4,
  KeyValueHalf, KeyValueBfloat, KeyValueQ8, KeyValueQ4,
  TuneDecode, TuneDecodePinned, TunePrefill, TunePrefillPinned,
  Split1, Split2, Split4, Split8,
  Mha, Mqa, Gqa, Gqa16,
  Gqa32, Gqa128, GqaBatch, GqaPaged,
  GqaOffload, GqaCausal, GqaCausal512,
  SmallLocal, SmallFfn, SmallStream, MediumLocal,
  MediumFfn, MediumStream,
  Count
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
