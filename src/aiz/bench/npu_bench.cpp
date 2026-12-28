#include <aiz/bench/factory.h>
#include <aiz/metrics/npu_info.h>

#include <sstream>

namespace aiz {
namespace {

class NpuInfoBenchmark final : public IBenchmark {
public:
  std::string name() const override { return "NPU Detection"; }

  bool isAvailable() const override { return true; }

  BenchResult run() override {
    auto npuResult = probeNpuDevices();

    if (npuResult.status == NpuStatus::NoDevice) {
      return BenchResult{true, "No NPU detected"};
    }

    if (npuResult.status == NpuStatus::NoDriver) {
      return BenchResult{true, "NPU hardware found, driver not loaded"};
    }

    if (npuResult.devices.empty()) {
      return BenchResult{true, "NPU status: " + npuStatusToString(npuResult.status)};
    }

    std::ostringstream oss;
    oss << npuResult.devices.size() << " NPU(s): ";
    for (size_t i = 0; i < npuResult.devices.size(); ++i) {
      if (i > 0) oss << ", ";
      oss << npuResult.devices[i].name;
      if (npuResult.devices[i].peakTops) {
        oss << " (" << static_cast<int>(*npuResult.devices[i].peakTops) << " TOPS)";
      }
    }

    return BenchResult{true, oss.str()};
  }
};

}  // namespace

std::unique_ptr<IBenchmark> makeNpuInfoBenchmark() {
  return std::make_unique<NpuInfoBenchmark>();
}

}  // namespace aiz
