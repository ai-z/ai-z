#pragma once

#include "dashboard_sampling.h"

#include <algorithm>
#include <random>

namespace aiz {

struct DemoPoll {
  HostPoll host;
  ncurses::GpuPoll gpu;
  InferenceTelemetry server;
};

class DemoSampler {
public:
  static constexpr unsigned gpuCount = 4;
  DemoPoll sample(const ProcessRequest& request);

private:
  class RandomWalk {
  public:
    RandomWalk(double minV, double maxV, double stepStd)
        : minV_(minV), maxV_(maxV), step_(0.0, stepStd) {
      std::random_device rd;
      rng_.seed(rd());
      std::uniform_real_distribution<double> init(minV_, maxV_);
      value_ = init(rng_);
    }

    double next() {
      value_ = std::clamp(value_ + step_(rng_), minV_, maxV_);
      return value_;
    }

  private:
    double minV_;
    double maxV_;
    std::mt19937 rng_;
    std::normal_distribution<double> step_;
    double value_ = 0.0;
  };

  std::uint64_t uiTick = 0;
  RandomWalk dbgCpu{0.0, 100.0, 10.0};
  RandomWalk dbgCpuMax{0.0, 100.0, 12.0};
  RandomWalk dbgGpu{0.0, 100.0, 12.0};
  RandomWalk dbgDiskR{0.0, 3000.0, 250.0};
  RandomWalk dbgDiskW{0.0, 3000.0, 250.0};
  RandomWalk dbgNetRx{0.0, 5000.0, 350.0};
  RandomWalk dbgNetTx{0.0, 5000.0, 350.0};
  RandomWalk dbgPcieRx{0.0, 32000.0, 2500.0};
  RandomWalk dbgPcieTx{0.0, 32000.0, 2500.0};
  RandomWalk dbgRamPct{0.0, 100.0, 6.0};
  RandomWalk dbgVramPct{0.0, 100.0, 8.0};
  RandomWalk dbgGpuW{5.0, 350.0, 20.0};
  RandomWalk dbgGpuTemp{25.0, 92.0, 6.0};
};

}  // namespace aiz
