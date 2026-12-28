#pragma once

#include <aiz/metrics/bandwidth.h>

#include <optional>
#include <string>

namespace aiz {

enum class NetworkBandwidthMode {
  Rx,
  Tx,
};

class NetworkBandwidthCollector final : public ICollector {
public:
  explicit NetworkBandwidthCollector(NetworkBandwidthMode mode, std::string ifacePrefix = "");
  ~NetworkBandwidthCollector() override;

  std::string name() const override { return "Network bandwidth"; }
  std::optional<Sample> sample() override;
  BandwidthSample sampleBoth();

private:
  NetworkBandwidthMode mode_;
  std::string ifacePrefix_;

  detail::BandwidthTracker tracker_;
};

}  // namespace aiz
