#pragma once

#include <aiz/metrics/collectors.h>
#include <aiz/platform/metrics/cpu.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace aiz {

class CpuUsageCollector final : public ICollector {
public:
  std::string name() const override { return "CPU usage"; }
  std::optional<Sample> sample() override;

private:
  std::optional<platform::CpuTimes> previous_;
};

struct CpuCoreUsage {
  unsigned int group = 0;
  unsigned int index = 0;
  // 0..100; empty until the CPU has a valid interval.
  std::optional<double> busyPct;
};

class CpuCoreUsageCollector {
public:
  CpuCoreUsageCollector();
  ~CpuCoreUsageCollector();

  std::vector<CpuCoreUsage> sample();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

std::optional<Sample> maxCpuCoreUsage(std::span<const CpuCoreUsage> cores);

class CpuMaxCoreUsageCollector final : public ICollector {
public:
  std::string name() const override { return "CPU max-core usage"; }
  std::optional<Sample> sample() override;

private:
  CpuCoreUsageCollector cores_;
};

}  // namespace aiz
