#pragma once

#include <aiz/bench/factory.h>
#include "../metrics/gpu_inventory.h"

#include <array>
#include <span>
#include <vector>

namespace aiz {

// Shared catalog for the TUI and report. Runtime ordinals belong to
// individual backends and may differ from the displayed GPU number.
using GpuBenchmarks = std::vector<BenchSpec>;
GpuBenchmarks makeGpuBenchmarks(unsigned index, const GpuInventory& inventory, BenchCategory category = BenchCategory::Basic);

namespace bench {

inline constexpr std::array inferenceMetrics{
    BenchMetric::DecodeProjection, BenchMetric::PrefillProjection,
    BenchMetric::LargeDecode, BenchMetric::Decode75, BenchMetric::Decode50,
    BenchMetric::Decode25, BenchMetric::StreamedDecode, BenchMetric::OverlapDecode,
    BenchMetric::LargePrefill, BenchMetric::Prefill75, BenchMetric::Prefill50,
    BenchMetric::Prefill25, BenchMetric::StreamedPrefill, BenchMetric::OverlapPrefill,
    BenchMetric::Fp16Prefill, BenchMetric::StreamedFp16Prefill, BenchMetric::OverlapFp16Prefill,
    BenchMetric::ResidentLayers, BenchMetric::StreamedLayers, BenchMetric::CpuOneLayer,
    BenchMetric::CpuTwoLayers, BenchMetric::GemvInt4, BenchMetric::GemvInt8,
    BenchMetric::Attention4K, BenchMetric::Attention16K, BenchMetric::Attention32K,
    BenchMetric::Attention128K};

constexpr bool fp16Prefill(BenchMetric metric) {
  return metric == BenchMetric::Fp16Prefill || metric == BenchMetric::StreamedFp16Prefill ||
         metric == BenchMetric::OverlapFp16Prefill;
}

inline std::span<const BenchMetric> nativeMetrics(BenchCategory category) {
  static constexpr std::array basic{
    BenchMetric::Pcie, BenchMetric::VramRead, BenchMetric::VramWrite, BenchMetric::VramCopy,
    BenchMetric::Fp16, BenchMetric::Fp32, BenchMetric::Fp64, BenchMetric::Int8, BenchMetric::Int4,
    BenchMetric::GemmFp16, BenchMetric::GemmBf16, BenchMetric::GemmInt8};
  if (category == BenchCategory::Inference) return inferenceMetrics;
  static constexpr std::array projections{
    BenchMetric::FfnUpHalf, BenchMetric::FfnUpBfloat, BenchMetric::FfnUpQ8, BenchMetric::FfnUpQ4,
    BenchMetric::FfnDownHalf, BenchMetric::FfnDownBfloat, BenchMetric::FfnDownQ8, BenchMetric::FfnDownQ4,
    BenchMetric::QueryHalf, BenchMetric::QueryBfloat, BenchMetric::QueryQ8, BenchMetric::QueryQ4,
    BenchMetric::KeyValueHalf, BenchMetric::KeyValueBfloat, BenchMetric::KeyValueQ8, BenchMetric::KeyValueQ4};
  if (category == BenchCategory::Projections) return projections;
  static constexpr std::array streaming{
    BenchMetric::TuneDecode, BenchMetric::TuneDecodePinned, BenchMetric::TunePrefill, BenchMetric::TunePrefillPinned,
    BenchMetric::Split1, BenchMetric::Split2, BenchMetric::Split4, BenchMetric::Split8};
  if (category == BenchCategory::Streaming) return streaming;
  static constexpr std::array attention{
    BenchMetric::Mha, BenchMetric::Mqa, BenchMetric::Gqa, BenchMetric::Gqa16,
    BenchMetric::Gqa32, BenchMetric::Gqa128, BenchMetric::GqaBatch, BenchMetric::GqaPaged,
    BenchMetric::GqaOffload, BenchMetric::GqaCausal, BenchMetric::GqaCausal512};
  if (category == BenchCategory::Attention) return attention;
  static constexpr std::array blocks{
    BenchMetric::SmallLocal, BenchMetric::SmallFfn, BenchMetric::SmallStream, BenchMetric::MediumLocal,
    BenchMetric::MediumFfn, BenchMetric::MediumStream};
  if (category == BenchCategory::Blocks) return blocks;
  return basic;
}

struct DevicePlan {
  enum class Kind { Cpu, Gpu } kind;
  unsigned index;
  std::string name;
  std::vector<BenchSpec> tests;
};

std::vector<DevicePlan> catalog(const GpuInventory& inventory, std::string cpuName, BenchCategory category = BenchCategory::Basic);

std::unique_ptr<IBenchmark> cpuMatMul(BenchMetric metric);
std::unique_ptr<IBenchmark> cpuMemoryCopy(BenchMetric metric);
std::unique_ptr<IBenchmark> openClTransfer(unsigned index, BenchMetric metric);

}  // namespace bench

std::unique_ptr<IBenchmark> makeCudaCompute(unsigned int index, BenchMetric metric);
std::unique_ptr<IBenchmark> makeVulkanCompute(unsigned int index, BenchMetric metric);
std::unique_ptr<IBenchmark> makeOpenClCompute(unsigned int index, BenchMetric metric);

}  // namespace aiz
