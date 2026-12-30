#include <aiz/bench/factory.h>

#ifdef AI_Z_ENABLE_CUDA

#include <aiz/dyn/cuda.h>

#include <iomanip>
#include <memory>
#include <sstream>
#include <string>

namespace aiz {

namespace {

static BenchResult failCuda(const std::string& where, ::aiz::dyn::cuda::CUresult r) {
  return BenchResult{false, where + ": " + ::aiz::dyn::cuda::errToString(r)};
}

class PcieBandwidthCuda final : public IBenchmark {
public:
  std::string name() const override { return "Host transfer (CUDA)"; }

  bool isAvailable() const override {
    std::string err;
    const auto* cu = ::aiz::dyn::cuda::api(&err);
    if (!cu) return false;
    int n = 0;
    if (cu->cuDeviceGetCount(&n) != dyn::cuda::CUDA_SUCCESS) return false;
    for (int i = 0; i < n; ++i)
      if (makeGpuCudaPcieBandwidthBenchmark(i)->isAvailable()) return true;
    return false;
  }

  BenchResult run() override {
    std::string err;
    const auto* cu = ::aiz::dyn::cuda::api(&err);
    if (!cu) return BenchResult{false, err};

    int deviceCount = 0;
    auto r = cu->cuDeviceGetCount(&deviceCount);
    if (r != ::aiz::dyn::cuda::CUDA_SUCCESS) return failCuda("cuDeviceGetCount", r);
    if (deviceCount <= 0) return BenchResult{false, "No CUDA devices found."};

    std::ostringstream out;
    out << std::fixed << std::setprecision(2);
    bool measured = false;

    for (int device = 0; device < deviceCount; ++device) {
      ::aiz::dyn::cuda::CUdevice dev = 0;
      r = cu->cuDeviceGet(&dev, device);
      if (r != ::aiz::dyn::cuda::CUDA_SUCCESS) return failCuda("cuDeviceGet", r);
      char name[128]{};
      (void)cu->cuDeviceGetName(name, static_cast<int>(sizeof(name)), dev);

      // Share the verified copy implementation. The CUDA context must
      // already exist before allocating pinned memory for each GPU.
      auto test = makeGpuCudaPcieBandwidthBenchmark(device);
      if (!test->isAvailable()) continue;
      const auto result = test->run();
      if (!result.ok || !result.rate || !result.txGBps)
        return {false, "GPU" + std::to_string(device) + ": " + result.summary};
      if (measured) out << "\n";
      measured = true;
      out << "GPU" << device << ": " << name << "\n"
          << "RX: " << *result.rate << " GB/s\n"
          << "TX: " << *result.txGBps << " GB/s";
    }
    return measured ? BenchResult{true, out.str()} : BenchResult{false, "No discrete CUDA device available"};
  }
};

}  // namespace

std::unique_ptr<IBenchmark> makePcieBandwidthBenchmarkCuda() { return std::make_unique<PcieBandwidthCuda>(); }

}  // namespace aiz

#endif  // AI_Z_ENABLE_CUDA
