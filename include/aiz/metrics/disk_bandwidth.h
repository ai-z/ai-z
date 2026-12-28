#pragma once

#include <aiz/metrics/bandwidth.h>

#include <optional>
#include <string>

namespace aiz {

enum class DiskBandwidthMode {
  Total,
  Read,
  Write,
};

class DiskBandwidthCollector final : public ICollector {
public:
  explicit DiskBandwidthCollector(std::string devicePrefix = "");
  DiskBandwidthCollector(DiskBandwidthMode mode, std::string devicePrefix = "");

  ~DiskBandwidthCollector() override;

  std::string name() const override { return "Disk bandwidth"; }
  std::optional<Sample> sample() override;
  BandwidthSample sampleBoth();

private:
  DiskBandwidthMode mode_ = DiskBandwidthMode::Total;
  std::string devicePrefix_;
  detail::BandwidthTracker tracker_;
};

}  // namespace aiz
