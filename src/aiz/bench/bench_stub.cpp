#include "gpu_benchmarks.h"
#include "gpu_compute.h"

#include <chrono>
#include <memory>
#include <sstream>
#include <string>

namespace aiz {

#ifdef AI_Z_ENABLE_CUDA
std::unique_ptr<IBenchmark> makePcieBandwidthBenchmarkCuda();
std::unique_ptr<IBenchmark> makePcieBandwidthRxBenchmarkCuda(unsigned int gpuIndex);
std::unique_ptr<IBenchmark> makePcieBandwidthTxBenchmarkCuda(unsigned int gpuIndex);

std::unique_ptr<IBenchmark> makeGpuPcieBandwidthBenchmarkCuda(unsigned int gpuIndex);

std::unique_ptr<IBenchmark> makeGpuComputeCudaBackend(unsigned int gpuIndex, BenchMetric metric);
#endif

#ifdef AI_Z_ENABLE_OPENCL
std::unique_ptr<IBenchmark> makeGpuPcieBandwidthBenchmarkOpenclBackend(unsigned int gpuIndex, BenchMetric metric);
std::unique_ptr<IBenchmark> makeGpuComputeOpenclBackend(unsigned int gpuIndex, BenchMetric metric);
#endif

#ifdef AI_Z_ENABLE_VULKAN
std::unique_ptr<IBenchmark> makeGpuPcieBandwidthBenchmarkVulkanBackend(unsigned int gpuIndex);
std::unique_ptr<IBenchmark> makeGpuComputeVulkanBackend(unsigned int gpuIndex, BenchMetric metric);
#endif

namespace {

class FlopsStub final : public IBenchmark {
public:
  explicit FlopsStub(std::string label) : label_(std::move(label)) {}

  std::string name() const override { return label_; }
  bool isAvailable() const override { return true; }
  BenchResult run() override {
    // Minimal CPU FLOPS-ish loop.
    constexpr std::size_t iters = 200'000'000;
    volatile float x = 1.0f;
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < iters; ++i) {
      x = x * 1.0000001f + 0.0000001f;
    }
    const auto end = std::chrono::steady_clock::now();
    const double sec = std::chrono::duration_cast<std::chrono::duration<double>>(end - start).count();
    const double ops = static_cast<double>(iters) * 2.0;  // mul+add
    const double gflops = (ops / sec) / 1e9;
    {
      std::ostringstream oss;
      oss.setf(std::ios::fixed);
      oss.precision(2);
      oss << gflops;
      return BenchResult{true, oss.str() + " GFLOPS"};
    }
  }

private:
  std::string label_;
};

class FlopsFp16Stub final : public IBenchmark {
public:
  std::string name() const override { return "FLOPS FP16"; }
  bool isAvailable() const override {
#if defined(__FLT16_MANT_DIG__)
    return true;
#else
    return false;
#endif
  }
  BenchResult run() override {
#if !defined(__FLT16_MANT_DIG__)
    return BenchResult{false, "FP16 not supported by this compiler/target."};
#else
    // The runtime multiplier keeps both operations in the timed loop.
    // Starting at 1, x = -x + 3 alternates exactly between 2 and 1.
    constexpr std::size_t iters = 200'000'001;
    volatile _Float16 multiplier = -1;
#if defined(__AVX512FP16__) || defined(__ARM_FEATURE_FP16_SCALAR_ARITHMETIC) || defined(__riscv_zfh)
    const _Float16 a = multiplier, b = 3;
    constexpr bool promoted = false;
#else
    const float a = multiplier, b = 3;
    constexpr bool promoted = true;
#endif
    volatile _Float16 x = 1;
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < iters; ++i) {
      x = static_cast<_Float16>(x * a + b);
    }
    const auto end = std::chrono::steady_clock::now();
    const double sec = std::chrono::duration_cast<std::chrono::duration<double>>(end - start).count();
    if (x != 2 || !(sec > 0)) return {false, "Scalar FP16 verification or timing failed"};
    const double ops = static_cast<double>(iters) * 2.0;
    const double gflops = (ops / sec) / 1e9;
    std::ostringstream oss;
    oss.setf(std::ios::fixed);
    oss.precision(2);
    const std::string workload = promoted ? "scalar FP16, FP32 arithmetic" : "scalar FP16 arithmetic";
    oss << gflops << " GFLOPS (" << workload << ")";
    return {true, oss.str(), gflops, std::nullopt, promoted, workload};
#endif
  }
};

class UnavailableStub final : public IBenchmark {
public:
  UnavailableStub(std::string name, std::string why)
      : name_(std::move(name)), why_(std::move(why)) {}
  std::string name() const override { return name_; }
  bool isAvailable() const override { return false; }
  std::string unavailableReason() const override { return why_; }
  BenchResult run() override { return BenchResult{false, why_}; }

private:
  std::string name_;
  std::string why_;
};

}  // namespace

// Simple factory helpers for UI.
std::unique_ptr<IBenchmark> makePcieBandwidthBenchmark() {
#ifdef AI_Z_ENABLE_CUDA
  return makePcieBandwidthBenchmarkCuda();
#else
  return std::make_unique<UnavailableStub>("Host transfer",
      "The legacy PCIe test requires CUDA. Use the per-device benchmarks for ROCm.");
#endif
}

std::unique_ptr<IBenchmark> makeFlopsBenchmark() {
  // Backwards-compatible legacy entry.
  return std::make_unique<FlopsStub>("Floating point per second");
}

std::unique_ptr<IBenchmark> makeTorchMatmulBenchmark() {
  return std::make_unique<UnavailableStub>("Matrix multiplication (PyTorch C++ API)",
                                          "LibTorch MatMul is not implemented.");
}

// Keep the public factories. A provider name alone cannot guarantee an
// NPU session or prevent a fallback to the CPU.
std::unique_ptr<IBenchmark> makeIntelNpuMatMulBenchmark() {
  return std::make_unique<UnavailableStub>("Intel NPU FP32 MatMul", "Intel NPU execution is not implemented.");
}

std::unique_ptr<IBenchmark> makeAmdNpuMatMulBenchmark() {
  return std::make_unique<UnavailableStub>("AMD NPU FP32 MatMul", "AMD NPU execution is not implemented.");
}

std::unique_ptr<IBenchmark> makeGpuPcieRxBenchmark(unsigned int gpuIndex) {
#ifdef AI_Z_ENABLE_CUDA
  return makePcieBandwidthRxBenchmarkCuda(gpuIndex);
#else
  (void)gpuIndex;
  return std::make_unique<UnavailableStub>("Host to GPU", "Not built with a PCIe transfer backend. Reconfigure with -DAI_Z_ENABLE_CUDA=ON.");
#endif
}

std::unique_ptr<IBenchmark> makeGpuPcieTxBenchmark(unsigned int gpuIndex) {
#ifdef AI_Z_ENABLE_CUDA
  return makePcieBandwidthTxBenchmarkCuda(gpuIndex);
#else
  (void)gpuIndex;
  return std::make_unique<UnavailableStub>("GPU to host", "Not built with a PCIe transfer backend. Reconfigure with -DAI_Z_ENABLE_CUDA=ON.");
#endif
}

std::unique_ptr<IBenchmark> makeGpuCudaPcieBandwidthBenchmark(unsigned int gpuIndex) {
#ifdef AI_Z_ENABLE_CUDA
  return makeGpuPcieBandwidthBenchmarkCuda(gpuIndex);
#else
  (void)gpuIndex;
  return std::make_unique<UnavailableStub>("CUDA host transfer", "Not built with CUDA backend. Reconfigure with -DAI_Z_ENABLE_CUDA=ON.");
#endif
}

std::unique_ptr<IBenchmark> makeGpuVulkanPcieBandwidthBenchmark(unsigned int gpuIndex) {
#ifdef AI_Z_ENABLE_VULKAN
  return makeGpuPcieBandwidthBenchmarkVulkanBackend(gpuIndex);
#else
  (void)gpuIndex;
  return std::make_unique<UnavailableStub>(
      "Vulkan host transfer",
      "Not built with Vulkan backend. Reconfigure with -DAI_Z_ENABLE_VULKAN=ON (and install Vulkan headers/loader dev packages, e.g. libvulkan-dev)." );
#endif
}

std::unique_ptr<IBenchmark> makeGpuOpenclPcieBandwidthBenchmark(unsigned int gpuIndex) {
  return bench::openClTransfer(gpuIndex, BenchMetric::Pcie);
}

std::unique_ptr<IBenchmark> bench::openClTransfer(unsigned int gpuIndex, BenchMetric metric) {
#ifdef AI_Z_ENABLE_OPENCL
  return makeGpuPcieBandwidthBenchmarkOpenclBackend(gpuIndex, metric);
#else
  (void)gpuIndex;
  return std::make_unique<UnavailableStub>(
      metric == BenchMetric::Pcie ? "OpenCL host transfer" : std::string("OpenCL host transfer ") + metricName(metric),
      "Not built with OpenCL backend. Reconfigure with -DAI_Z_ENABLE_OPENCL=ON (and install OpenCL headers/ICD loader dev packages, e.g. ocl-icd-opencl-dev)." );
#endif
}

std::unique_ptr<IBenchmark> makeCudaCompute(unsigned int gpuIndex, BenchMetric metric) {
#ifdef AI_Z_ENABLE_CUDA
  return makeGpuComputeCudaBackend(gpuIndex, metric);
#else
  (void)gpuIndex;
  return std::make_unique<UnavailableStub>(std::string("CUDA ") + bench::metricName(metric), "Not built with CUDA backend.");
#endif
}

std::unique_ptr<IBenchmark> makeGpuFp16Benchmark(unsigned int gpuIndex) {
  return makeCudaCompute(gpuIndex, BenchMetric::Fp16);
}

std::unique_ptr<IBenchmark> makeGpuFp32Benchmark(unsigned int gpuIndex) {
  return makeCudaCompute(gpuIndex, BenchMetric::Fp32);
}

std::unique_ptr<IBenchmark> makeVulkanCompute(unsigned int gpuIndex, BenchMetric metric) {
#ifdef AI_Z_ENABLE_VULKAN
  return makeGpuComputeVulkanBackend(gpuIndex, metric);
#else
  (void)gpuIndex;
  return std::make_unique<UnavailableStub>(std::string("Vulkan ") + bench::metricName(metric), "Not built with Vulkan backend.");
#endif
}

std::unique_ptr<IBenchmark> makeGpuFp32BenchmarkVulkan(unsigned int gpuIndex) {
  return makeVulkanCompute(gpuIndex, BenchMetric::Fp32);
}

std::unique_ptr<IBenchmark> makeOpenClCompute(unsigned int gpuIndex, BenchMetric metric) {
#ifdef AI_Z_ENABLE_OPENCL
  return makeGpuComputeOpenclBackend(gpuIndex, metric);
#else
  (void)gpuIndex;
  return std::make_unique<UnavailableStub>(std::string("OpenCL ") + bench::metricName(metric), "Not built with OpenCL backend.");
#endif
}

std::unique_ptr<IBenchmark> makeGpuFp32BenchmarkOpencl(unsigned int gpuIndex) {
  return makeOpenClCompute(gpuIndex, BenchMetric::Fp32);
}

std::unique_ptr<IBenchmark> makeGpuFp64Benchmark(unsigned int gpuIndex) {
  return makeCudaCompute(gpuIndex, BenchMetric::Fp64);
}

std::unique_ptr<IBenchmark> makeGpuInt4Benchmark(unsigned int gpuIndex) {
  return makeCudaCompute(gpuIndex, BenchMetric::Int4);
}

std::unique_ptr<IBenchmark> makeGpuInt8Benchmark(unsigned int gpuIndex) {
  return makeCudaCompute(gpuIndex, BenchMetric::Int8);
}

std::unique_ptr<IBenchmark> makeCpuFp16FlopsBenchmark() { return std::make_unique<FlopsFp16Stub>(); }
std::unique_ptr<IBenchmark> makeCpuFp32FlopsBenchmark() { return std::make_unique<FlopsStub>("FLOPS FP32"); }

}  // namespace aiz
