#include "npu_devices.h"
#include "linux_gpu_files.h"

#include <charconv>
#include <fstream>
#include <string_view>
#include <utility>

namespace aiz::detail {
namespace {
namespace fs = std::filesystem;

std::uint32_t readHex(const fs::path& path) {
  const auto text = sysfs::readTextFile(path);
  if (!text) return 0;
  std::string_view digits(*text);
  if (digits.starts_with("0x") || digits.starts_with("0X")) digits.remove_prefix(2);
  std::uint32_t value{};
  const auto* end = digits.data() + digits.size();
  const auto [ptr, ec] = std::from_chars(digits.data(), end, value, 16);
  return ec == std::errc{} && ptr == end ? value : 0;
}

std::string devicePath(const fs::path& entry, bool legacy) {
  std::ifstream uevent(entry / "uevent");
  for (std::string line; std::getline(uevent, line);) {
    if (line.starts_with("DEVNAME=") && line.size() > 8) return "/dev/" + line.substr(8);
  }
  return (legacy ? "/dev/" : "/dev/accel/") + entry.filename().string();
}

bool isAccelerator(NpuVendor vendor, std::uint32_t pciClass, const std::string& driver) {
  if (vendor == NpuVendor::AMD)
    return !driver.empty() && (pciClass == 0x0b40 || driver.find("xdna") != driver.npos);
  return pciClass == 0x0b40 || pciClass == 0x1280 || driver.find("intel_vpu") != driver.npos ||
         driver.find("intel_npu") != driver.npos || driver.find("ivpu") != driver.npos;
}

void readAccelerators(const fs::path& sys, NpuProbes& probes) {
  std::error_code ec;
  fs::directory_iterator entry(sys / "class/accel", ec), end;
  const bool legacy = static_cast<bool>(ec);
  if (legacy) entry = fs::directory_iterator(sys / "class/drm", ec);
  for (; !ec && entry != end; entry.increment(ec)) {
    const auto name = entry->path().filename().string();
    if (!name.starts_with("accel") || name.size() == 5 || name.find_first_not_of("0123456789", 5) != name.npos)
      continue;
    const auto device = entry->path() / "device";
    NpuDeviceInfo info;
    info.vendorId = readHex(device / "vendor");
    info.vendor = npuVendorForId(info.vendorId);
    if (info.vendor == NpuVendor::Unknown || (legacy && info.vendor != NpuVendor::Intel)) continue;

    std::error_code linkError;
    const auto driver = fs::read_symlink(device / "driver", linkError).filename().string();
    if (!isAccelerator(info.vendor, readHex(device / "class") >> 8, driver)) continue;
    info.deviceId = readHex(device / "device");
    info.devicePath = devicePath(entry->path(), legacy);
    if (!driver.empty()) {
      info.driverVersion = sysfs::readTextFile(sys / "module" / driver / "version").value_or("");
      if (info.driverVersion.empty()) {
        if (auto kernel = sysfs::readTextFile(sys.parent_path() / "proc/sys/kernel/osrelease"))
          info.driverVersion = "kernel " + *kernel;
      }
    }
    describeNpu(info);
    auto& result = info.vendor == NpuVendor::Intel ? probes.intel : probes.amd;
    result.status = NpuStatus::Available;
    result.devices.push_back(std::move(info));
  }
}

// A PCI device without an accelerator node is diagnostic evidence only.
void checkMissingDrivers(const fs::path& sys, NpuProbes& probes) {
  std::error_code ec;
  for (fs::directory_iterator entry(sys / "bus/pci/devices", ec), end; !ec && entry != end; entry.increment(ec)) {
    const auto& device = entry->path();
    const auto vendor = npuVendorForId(readHex(device / "vendor"));
    if (vendor == NpuVendor::Unknown) continue;
    auto& result = vendor == NpuVendor::Intel ? probes.intel : probes.amd;
    if (result.status != NpuStatus::NoDevice) continue;
    if ((readHex(device / "class") >> 8) == 0x0b40 ||
        (vendor == NpuVendor::AMD && findNpuModel(vendor, readHex(device / "device"))))
      result.status = NpuStatus::NoDriver;
    if (probes.intel.status != NpuStatus::NoDevice && probes.amd.status != NpuStatus::NoDevice) break;
  }
}

}  // namespace

NpuProbes probePlatformNpus(const std::filesystem::path& sys) {
  NpuProbes probes;
  readAccelerators(sys, probes);
  if (probes.intel.devices.empty() || probes.amd.devices.empty()) checkMissingDrivers(sys, probes);
  return probes;
}

NpuAvailability probeIntelNpu() {
  auto result = probePlatformNpus().intel;
  if (result.status == NpuStatus::NoDriver) {
    result.diagnostics = "Intel NPU hardware detected but driver not loaded. "
                         "Install intel-npu-driver package and ensure intel_vpu module is loaded.";
  } else {
    result.diagnostics = result.devices.empty() ? "No Intel NPU detected." : "Intel NPU available.";
  }
  return result;
}

NpuAvailability probeAmdNpu() {
  auto result = probePlatformNpus().amd;
  if (result.status == NpuStatus::NoDriver) {
    result.diagnostics = "AMD Ryzen AI NPU hardware detected but driver not loaded. "
                         "Install amdxdna driver (https://github.com/amd/xdna-driver) and ensure it's loaded.";
  } else {
    result.diagnostics = result.devices.empty() ? "No AMD NPU detected." : "AMD Ryzen AI NPU available.";
  }
  return result;
}

}  // namespace aiz::detail
