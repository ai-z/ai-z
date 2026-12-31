#include <aiz/bench/bench.h>
#include "transfer_check.h"

#ifdef AI_Z_ENABLE_CUDA

#include <aiz/dyn/cuda.h>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

namespace aiz {
namespace {

static BenchResult failCuda(const std::string& where, ::aiz::dyn::cuda::CUresult r) {
  return BenchResult{false, where + ": " + ::aiz::dyn::cuda::errToString(r)};
}

static std::optional<double> measureMemcpyGBps(const ::aiz::dyn::cuda::Api* cu,
                                              ::aiz::dyn::cuda::CUstream stream,
                                              ::aiz::dyn::cuda::CUdeviceptr dev,
                                              void* host,
                                              std::size_t bytes,
                                              bool h2d,
                                              int iters,
                                              int warmupIters,
                                              std::string& err) {
  const auto copyBatch = [&](int count) {
    for (int i = 0; i < count; ++i) {
      const auto status = h2d ? cu->cuMemcpyHtoDAsync_v2(dev, host, bytes, stream)
                              : cu->cuMemcpyDtoHAsync_v2(host, dev, bytes, stream);
      if (status != dyn::cuda::CUDA_SUCCESS) {
        err = "CUDA transfer: " + dyn::cuda::errToString(status);
        (void)cu->cuStreamSynchronize(stream);
        return false;
      }
    }
    const auto status = cu->cuStreamSynchronize(stream);
    if (status != dyn::cuda::CUDA_SUCCESS) err = "cuStreamSynchronize: " + dyn::cuda::errToString(status);
    return status == dyn::cuda::CUDA_SUCCESS;
  };
  if (!copyBatch(warmupIters)) return std::nullopt;
  if (h2d) bench::prepareTransfer(host, bytes);
  else std::memset(host, 0, bytes);

  const auto start = std::chrono::steady_clock::now();
  if (!copyBatch(iters)) return std::nullopt;
  const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  if (sec <= 0.0 || !std::isfinite(sec)) {
    err = "timing failed";
    return std::nullopt;
  }

  const double totalBytes = static_cast<double>(bytes) * static_cast<double>(iters);
  const double gbps = (totalBytes / sec) / 1e9;
  return gbps;
}

class CudaPcieBandwidthPerGpu final : public IBenchmark {
public:
  enum class Direction { Both, Rx, Tx };
  explicit CudaPcieBandwidthPerGpu(unsigned int gpuIndex, Direction direction = Direction::Both)
      : gpuIndex_(gpuIndex), direction_(direction) {}

  std::string name() const override {
    if (direction_ == Direction::Rx) return "Host to GPU";
    if (direction_ == Direction::Tx) return "GPU to host";
    return "CUDA host transfer";
  }

  bool isAvailable() const override { return unavailableReason().empty(); }

  std::string unavailableReason() const override {
    std::string err;
    const auto* cu = dyn::cuda::api(&err);
    if (!cu) return err;
    int count{};
    dyn::cuda::CUdevice device{};
    if (cu->cuDeviceGetCount(&count) || count <= 0 || gpuIndex_ >= static_cast<unsigned>(count) ||
        cu->cuDeviceGet(&device, static_cast<int>(gpuIndex_))) return "No matching CUDA GPU";
    int integrated{};
    if (!cu->cuDeviceGetAttribute || cu->cuDeviceGetAttribute(&integrated, dyn::cuda::CU_DEVICE_ATTRIBUTE_INTEGRATED, device))
      return "Cannot determine CUDA memory type";
    return integrated ? "Integrated GPU shares host memory" : "";
  }

  BenchResult run() override {
    if (const auto reason = unavailableReason(); !reason.empty()) return {false, reason};
    std::string err;
    const auto* cu = dyn::cuda::api(&err);
    constexpr std::size_t bytes = 256ull * 1024ull * 1024ull;
    constexpr int warmupIters = 2;
    constexpr int iters = 10;

    ::aiz::dyn::cuda::CUdevice dev = 0;
    auto r = cu->cuDeviceGet(&dev, static_cast<int>(gpuIndex_));
    if (r != ::aiz::dyn::cuda::CUDA_SUCCESS) return failCuda("cuDeviceGet", r);

    ::aiz::dyn::cuda::CUcontext ctx{};
    r = cu->cuCtxCreate_v2(&ctx, 0, dev);
    if (r != ::aiz::dyn::cuda::CUDA_SUCCESS) return failCuda("cuCtxCreate_v2", r);

    void* host = nullptr;
    r = cu->cuMemHostAlloc(&host, bytes, ::aiz::dyn::cuda::CU_MEMHOSTALLOC_PORTABLE);
    if (r != ::aiz::dyn::cuda::CUDA_SUCCESS) {
      (void)cu->cuCtxDestroy_v2(ctx);
      return failCuda("cuMemHostAlloc", r);
    }

    ::aiz::dyn::cuda::CUdeviceptr devmem{};
    r = cu->cuMemAlloc_v2(&devmem, bytes);
    if (r != ::aiz::dyn::cuda::CUDA_SUCCESS) {
      (void)cu->cuMemFreeHost(host);
      (void)cu->cuCtxDestroy_v2(ctx);
      return failCuda("cuMemAlloc_v2", r);
    }

    ::aiz::dyn::cuda::CUstream stream{};
    r = cu->cuStreamCreate(&stream, ::aiz::dyn::cuda::CU_STREAM_NON_BLOCKING);
    if (r != ::aiz::dyn::cuda::CUDA_SUCCESS) {
      (void)cu->cuMemFree_v2(devmem);
      (void)cu->cuMemFreeHost(host);
      (void)cu->cuCtxDestroy_v2(ctx);
      return failCuda("cuStreamCreate", r);
    }

    // One-direction calls still need an untimed seed or readback.
    const auto transfer = [&](bool upload, bool timed) -> std::optional<double> {
      std::memset(host, 0, bytes);
      if (timed) return measureMemcpyGBps(cu, stream, devmem, host, bytes, upload, iters, warmupIters, err);
      if (upload) bench::prepareTransfer(host, bytes);
      auto status = upload ? cu->cuMemcpyHtoDAsync_v2(devmem, host, bytes, stream)
                           : cu->cuMemcpyDtoHAsync_v2(host, devmem, bytes, stream);
      if (status == dyn::cuda::CUDA_SUCCESS) status = cu->cuStreamSynchronize(stream);
      if (status == dyn::cuda::CUDA_SUCCESS) return 0.0;
      err = dyn::cuda::errToString(status);
      return std::nullopt;
    };
    const auto rx = transfer(true, direction_ != Direction::Tx);
    if (!rx) {
      (void)cu->cuStreamDestroy_v2(stream);
      (void)cu->cuMemFree_v2(devmem);
      (void)cu->cuMemFreeHost(host);
      (void)cu->cuCtxDestroy_v2(ctx);
      return BenchResult{false, "RX failed: " + err};
    }

    err.clear();
    const auto tx = transfer(false, direction_ != Direction::Rx);
    if (!tx) {
      (void)cu->cuStreamDestroy_v2(stream);
      (void)cu->cuMemFree_v2(devmem);
      (void)cu->cuMemFreeHost(host);
      (void)cu->cuCtxDestroy_v2(ctx);
      return BenchResult{false, "TX failed: " + err};
    }

    const bool verified = bench::verifyTransfer(host, bytes);
    (void)cu->cuStreamDestroy_v2(stream);
    (void)cu->cuMemFree_v2(devmem);
    (void)cu->cuMemFreeHost(host);
    (void)cu->cuCtxDestroy_v2(ctx);

    if (!verified) return {false, "CUDA transfer verification failed"};
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(2);
    const auto workload = bench::transferWorkload(bytes, iters, "pinned");
    if (direction_ != Direction::Both) {
      const double rate = direction_ == Direction::Rx ? *rx : *tx;
      out << rate << " GB/s (" << workload << ")";
      return {true, out.str(), rate, std::nullopt, false, workload};
    }
    out << "RX: " << *rx << " GB/s, TX: " << *tx << " GB/s (" << workload << ")";
    return BenchResult{true, out.str(), *rx, *tx, false, workload};
  }

private:
  unsigned int gpuIndex_ = 0;
  Direction direction_;
};

}  // namespace

std::unique_ptr<IBenchmark> makeGpuPcieBandwidthBenchmarkCuda(unsigned int gpuIndex) {
  return std::make_unique<CudaPcieBandwidthPerGpu>(gpuIndex);
}

std::unique_ptr<IBenchmark> makePcieBandwidthRxBenchmarkCuda(unsigned int gpuIndex) {
  return std::make_unique<CudaPcieBandwidthPerGpu>(gpuIndex, CudaPcieBandwidthPerGpu::Direction::Rx);
}

std::unique_ptr<IBenchmark> makePcieBandwidthTxBenchmarkCuda(unsigned int gpuIndex) {
  return std::make_unique<CudaPcieBandwidthPerGpu>(gpuIndex, CudaPcieBandwidthPerGpu::Direction::Tx);
}

}  // namespace aiz

#endif  // AI_Z_ENABLE_CUDA
