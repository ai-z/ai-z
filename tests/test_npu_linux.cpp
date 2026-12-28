#include "test_framework.h"
#include "test_directory.h"
#include "../src/aiz/metrics/npu_devices.h"

namespace {
namespace fs = std::filesystem;
using namespace aiz;

void pciDevice(TestDirectory& tree, const fs::path& path, const char* vendor,
               const char* device, const char* deviceClass, const char* driver = nullptr) {
  tree.write(path / "vendor", vendor);
  tree.write(path / "device", device);
  tree.write(path / "class", deviceClass);
  if (driver) fs::create_symlink(fs::path("drivers") / driver, tree.root / path / "driver");
}

TEST_CASE("One Linux accelerator inventory keeps model hints, paths and drivers scoped to the device") {
  TestDirectory tree;
  pciDevice(tree, "sys/class/accel/accel1/device", "0x8086", "0x7d1d", "0x0b4000", "intel_vpu");
  pciDevice(tree, "sys/class/accel/accel3/device", "0x1022", "0x17f1", "0x118000", "amdxdna");
  pciDevice(tree, "sys/class/accel/accel4/device", "0x8086bad!", "0x7d1d", "0x0b4000");
  pciDevice(tree, "sys/class/accel/accel5/device", "0x1002", "0x7d1d", "0x030000", "amdgpu");
  pciDevice(tree, "sys/class/accel/accel6/device", "0x8086", "0x7d1d", "0x030000", "xe");
  tree.write("sys/class/accel/accel3/uevent", "MAJOR=261\nDEVNAME=accel/renamed\n");
  tree.write("sys/module/amdxdna/version", " 2.8.0 \n");
  tree.write("proc/sys/kernel/osrelease", "6.12.0-test\n");
  const auto [intel, amd] = detail::probePlatformNpus(tree.root / "sys");
  REQUIRE(intel.status == NpuStatus::Available);
  REQUIRE(amd.status == NpuStatus::Available);
  REQUIRE(intel.devices.size() == 1);
  REQUIRE(amd.devices.size() == 1);
  const auto& first = intel.devices.front();
  const auto& second = amd.devices.front();
  REQUIRE(first.devicePath == "/dev/accel/accel1");
  REQUIRE(first.name == "Intel AI Boost (Meteor Lake NPU)");
  REQUIRE(first.peakTops == 10);
  REQUIRE(first.driverVersion == "kernel 6.12.0-test");
  REQUIRE(second.devicePath == "/dev/accel/renamed");
  REQUIRE(second.name == "AMD Ryzen AI (Strix Point NPU)");
  REQUIRE(second.peakTops == 50);
  REQUIRE(second.driverVersion == "2.8.0");
  REQUIRE(second.detailLines.back() == " Architecture: AMD XDNA");
}

TEST_CASE("PCI evidence without an accelerator node is never a usable NPU") {
  TestDirectory tree;
  const auto root = tree.root / "sys";
  pciDevice(tree, "sys/bus/pci/devices/0", "8086", "ffff", "0b4000");
  pciDevice(tree, "sys/bus/pci/devices/1", "1002", "1502", "118000");
  pciDevice(tree, "sys/class/accel/accel0/device", "0x1002", "1502", "0x0b4000");
  const auto missing = detail::probePlatformNpus(root);
  REQUIRE(missing.intel.status == NpuStatus::NoDriver);
  REQUIRE(missing.amd.status == NpuStatus::NoDriver);
  REQUIRE(missing.intel.devices.empty());
  REQUIRE(missing.amd.devices.empty());

  fs::remove_all(root / "class/accel");
  pciDevice(tree, "sys/class/drm/accel0/device", "8086", "1502", "0", "ivpu");
  const auto legacy = detail::probePlatformNpus(root);
  REQUIRE(legacy.intel.status == NpuStatus::Available);
  REQUIRE(legacy.intel.devices.size() == 1);
  REQUIRE(legacy.intel.devices[0].name == "Intel Neural Processing Unit");
  REQUIRE(!legacy.intel.devices[0].peakTops);
  REQUIRE(legacy.amd.status == NpuStatus::NoDriver);
  fs::remove_all(root);
  const auto gone = detail::probePlatformNpus(root);
  REQUIRE(gone.intel.status == NpuStatus::NoDevice);
  REQUIRE(gone.amd.status == NpuStatus::NoDevice);
}
}  // namespace
