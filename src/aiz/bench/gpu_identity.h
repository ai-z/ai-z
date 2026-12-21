#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>

#include <array>
#include <charconv>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

namespace aiz::bench {

using PciAddress = std::array<unsigned, 4>;  // domain, bus, device, function

inline std::optional<PciAddress> parsePciAddress(std::string_view slot) {
  // NVML may use eight hex digits for the domain, sysfs and CUDA use four.
  PciAddress address{};
  constexpr unsigned limits[]{0xffffffffu, 0xff, 0x1f, 7};
  for (unsigned i = 0; i < address.size(); ++i) {
    if (slot.empty()) return std::nullopt;
    const auto* end = slot.data() + slot.size();
    const auto [ptr, error] = std::from_chars(slot.data(), end, address[i], 16);
    if (error != std::errc{} || address[i] > limits[i]) return std::nullopt;
    if (i == 3) {
      if (ptr != end) return std::nullopt;
    } else {
      if (ptr == end || *ptr != (i == 2 ? '.' : ':')) return std::nullopt;
      slot.remove_prefix(ptr - slot.data() + 1);
    }
  }
  return address;
}

inline GpuVendor gpuVendor(unsigned vendorId) {
  switch (vendorId) {
    case 0x10de: return GpuVendor::Nvidia;
    case 0x1002:
    case 0x1022: return GpuVendor::Amd;
    case 0x8086: return GpuVendor::Intel;
    default: return GpuVendor::Unknown;
  }
}

struct GpuIdentity {
  GpuVendor vendor = GpuVendor::Unknown;
  std::optional<PciAddress> pci;
};

// All backend factories treat an out-of-range ordinal as unavailable.
// Preserve the column in Details even when no device can be matched.
inline constexpr unsigned noGpu = std::numeric_limits<unsigned>::max();

inline unsigned matchGpu(const GpuIdentity& target, const std::vector<GpuIdentity>& devices, bool singleGpu) {
  unsigned match = noGpu;
  for (unsigned i = 0; i < devices.size(); ++i) {
    const auto& device = devices[i];
    if (target.vendor != GpuVendor::Unknown && target.vendor != device.vendor) continue;
    if (target.pci && device.pci) {
      if (target.pci != device.pci) continue;
    } else if (!singleGpu || devices.size() != 1) {
      // A runtime may expose only a subset of the cards in the inventory.
      continue;
    }
    if (match != noGpu) return noGpu;
    match = i;
  }
  return match;
}

}  // namespace aiz::bench
