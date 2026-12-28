#include <aiz/metrics/disk_bandwidth.h>

#include <aiz/platform/metrics/disk.h>

namespace aiz {

DiskBandwidthCollector::DiskBandwidthCollector(std::string devicePrefix)
    : DiskBandwidthCollector(DiskBandwidthMode::Total, std::move(devicePrefix)) {}

DiskBandwidthCollector::DiskBandwidthCollector(DiskBandwidthMode mode, std::string devicePrefix)
    : mode_(mode), devicePrefix_(std::move(devicePrefix)) {}

DiskBandwidthCollector::~DiskBandwidthCollector() = default;

BandwidthSample DiskBandwidthCollector::sampleBoth() {
  auto counters = platform::readDiskCounters(devicePrefix_);
  if (!counters) return tracker_.update({}, {});
  if (counters->devices.empty()) counters->devices.emplace("", platform::IoBytes{counters->readBytes, counters->writeBytes});
  return tracker_.update(std::move(counters->devices), devicePrefix_.empty() ? "all" : devicePrefix_);
}

std::optional<Sample> DiskBandwidthCollector::sample() {
  auto [read, write] = sampleBoth();
  if (mode_ == DiskBandwidthMode::Read) return read;
  if (mode_ == DiskBandwidthMode::Write) return write;
  if (!read || !write) return {};
  read->value += write->value;
  return read;
}

}  // namespace aiz
