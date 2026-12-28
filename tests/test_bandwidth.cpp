#include "test_framework.h"

#include <aiz/metrics/bandwidth.h>
#include <aiz/platform/metrics/cpu.h>

#if defined(AI_Z_PLATFORM_LINUX)
#include "../src/aiz/platform/linux/metrics/io_linux.h"
#include "test_directory.h"
#include <sstream>
#endif

TEST_CASE("CPU deltas distinguish idle, missing intervals and counter resets") {
  using aiz::platform::CpuTimes;
  const CpuTimes old{100, 1000};
  REQUIRE(!CpuTimes(99, 1010).busySince(old));
  REQUIRE(!CpuTimes(100, 999).busySince(old));
  REQUIRE(!CpuTimes(111, 1010).busySince(old));
  REQUIRE(!old.busySince(old));
  REQUIRE(CpuTimes(110, 1010).busySince(old) == 0);
  REQUIRE(CpuTimes(105, 1010).busySince(old) == 50);
  REQUIRE(CpuTimes(100, 1010).busySince(old) == 100);
}

TEST_CASE("Bandwidth uses overlapping devices, independent directions and one elapsed time") {
  using namespace std::chrono_literals;
  using Tracker = aiz::detail::BandwidthTracker;
  Tracker tracker;
  const Tracker::Clock::time_point t{};
  constexpr std::uint64_t mb = 1 << 20;
  const auto first = tracker.update({{"a", {10000, 0}}}, "", t);
  REQUIRE(!first.input);
  REQUIRE(!first.output);
  const auto reset = tracker.update({{"a", {500, mb}}}, "", t + 1s);
  REQUIRE(!reset.input);
  REQUIRE(reset.output->value == 1);
  const auto added = tracker.update({{"b", {mb * 900, mb * 700}}, {"a", {500 + mb, mb}}}, "", t + 1500ms);
  REQUIRE(added.input->value == 2);
  REQUIRE(added.input->unit == "MiB/s");
  REQUIRE(added.output->value == 0);
  const auto removed = tracker.update({{"b", {mb * 903, mb * 704}}}, "", t + 2500ms);
  REQUIRE(removed.input->value == 3);
  REQUIRE(removed.output->value == 4);
  REQUIRE(!tracker.update({{"b", {1, 1}}}, "", t + 2500ms).output);
  REQUIRE(!tracker.update({}, "", t + 3s).input);
  REQUIRE(!tracker.update({{"b", {mb, 5}}}, "", t + 4s).input);
}

#if defined(AI_Z_PLATFORM_LINUX)
TEST_CASE("Disk aggregation excludes partitions and stacked copies while respecting explicit filters") {
  namespace fs = std::filesystem;
  TestDirectory fixture;
  const auto& root = fixture.root;
  for (auto device : {"sda", "mmcblk0", "nvme0n1", "dm-0", "loop5"})
    fs::create_directories(root / device / "slaves");
  fs::create_directory(root / "dm-0/slaves/sda1");
  const auto read = [&](const std::string& prefix = "") {
    std::istringstream data("8 0 sda 1 2 3 4 5 6 7\n8 1 sda1 1 2 2 4 5 6 4\n"
                            "259 0 nvme0n1 1 2 8 4 5 6 11\n259 1 nvme0n1p1 1 2 7 4 5 6 9\n"
                            "179 0 mmcblk0 1 2 5 4 5 6 8\n179 1 mmcblk0p1 1 2 5 4 5 6 7\n"
                            "254 0 dm-0 1 2 1 4 5 6 2\n7 5 loop5 1 2 2 4 5 6 3\n"
                            "8 2 invalid 1 2\n");
    return aiz::platform::parseDiskStats(data, root, prefix);
  };
  const auto all = read();
  REQUIRE(all.has_value());
  REQUIRE(all->devices.size() == 3);
  REQUIRE(all->readBytes == 16 * 512);
  REQUIRE(all->writeBytes == 26 * 512);
  REQUIRE(read("sda")->readBytes == 3 * 512);
  REQUIRE(read("sda1")->readBytes == 2 * 512);
  REQUIRE(read("nvme")->readBytes == 8 * 512);
  REQUIRE(read("dm-0")->readBytes == 512);
  REQUIRE(!read("absent"));
}

TEST_CASE("Network sampling keeps per-interface data and rejects incomplete rows") {
  std::istringstream data(" lo: 999 0 0 0 0 0 0 0 999\n"
                          " eth0: 100 0 0 0 0 0 0 0 20\n"
                          " veth3: 150 0 0 0 0 0 0 0 12\n"
                          " veth4: 100 0 0\n");
  const auto sample = aiz::platform::parseNetworkStats(data);
  REQUIRE(sample.has_value());
  REQUIRE(sample->devices.size() == 2);
  REQUIRE(sample->rxBytes == 250);
  REQUIRE(sample->devices.at("eth0").output == 20);
  data.clear();
  data.seekg(0);
  REQUIRE(aiz::platform::parseNetworkStats(data, "veth")->rxBytes == 150);
  data.clear();
  data.seekg(0);
  REQUIRE(!aiz::platform::parseNetworkStats(data, "absent"));
}

TEST_CASE("Linux I/O counters reject signs, overflow and trailing junk without losing good devices") {
  std::istringstream network("eth0: 100 0 0 0 0 0 0 0 200 1 2\n"
                             "eth1: -1 0 0 0 0 0 0 0 200\n"
                             "eth2: 100 0 0 0 0 0 0 0 200junk\n"
                             "eth3: 18446744073709551616 0 0 0 0 0 0 0 200\n");
  const auto interfaces = aiz::platform::parseNetworkStats(network);
  REQUIRE(interfaces.has_value());
  REQUIRE(interfaces->devices.size() == 1);
  REQUIRE(interfaces->rxBytes == 100);
  REQUIRE(interfaces->txBytes == 200);

  std::istringstream disks("8 0 sda 1 2 3 4 5 6 7 8 9\n"
                           "8 1 sdb 1 2 3 4 5 6 7junk\n"
                           "8 -1 sdc 1 2 3 4 5 6 7\n"
                           "8 3 sdd 1 2 +3 4 5 6 7\n"
                           "8 4 sde 1 2 3 4 5 6 36028797018963968\n");
  const auto devices = aiz::platform::parseDiskStats(disks, {});
  REQUIRE(devices.has_value());
  REQUIRE(devices->devices.size() == 1);
  REQUIRE(devices->readBytes == 3 * 512);
  REQUIRE(devices->writeBytes == 7 * 512);
}
#endif
