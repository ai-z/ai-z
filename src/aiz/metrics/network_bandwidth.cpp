#include <aiz/metrics/network_bandwidth.h>

#include <aiz/platform/metrics/network.h>

namespace aiz {

NetworkBandwidthCollector::NetworkBandwidthCollector(NetworkBandwidthMode mode, std::string ifacePrefix)
    : mode_(mode), ifacePrefix_(std::move(ifacePrefix)) {}

NetworkBandwidthCollector::~NetworkBandwidthCollector() = default;

BandwidthSample NetworkBandwidthCollector::sampleBoth() {
  auto counters = platform::readNetworkCounters(ifacePrefix_);
  if (!counters) return tracker_.update({}, {});
  if (counters->devices.empty()) counters->devices.emplace("", platform::IoBytes{counters->rxBytes, counters->txBytes});
  return tracker_.update(std::move(counters->devices), ifacePrefix_);
}

std::optional<Sample> NetworkBandwidthCollector::sample() {
  auto [rx, tx] = sampleBoth();
  return mode_ == NetworkBandwidthMode::Rx ? rx : tx;
}

}  // namespace aiz
