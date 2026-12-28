#pragma once

#include <aiz/metrics/linux_gpu_sysfs.h>

#include <array>
#include <charconv>
#include <cstdio>
#include <cstring>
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

// Match Linux DRM slot names even when NVML supplies an eight-digit domain.
inline std::string pciSlotName(std::string_view slot) {
  const auto address = parsePciAddress(slot);
  if (!address) return {};
  const auto [domain, bus, device, function] = *address;
  char text[17];
  std::snprintf(text, sizeof(text), "%04x:%02x:%02x.%x", domain, bus, device, function);
  return text;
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

inline std::uint64_t readLuid(const void* bytes) {
  std::uint64_t value{};
  std::memcpy(&value, bytes, sizeof(value));
  return value;
}

struct GpuIdentity {
  GpuVendor vendor = GpuVendor::Unknown;
  std::optional<PciAddress> pci{};
  bool hasDomain = true;
  std::optional<std::uint64_t> luid{};
};

inline GpuIdentity gpuIdentity(const LinuxGpuDevice& device) {
  return {device.vendor, parsePciAddress(device.pciSlotName), true, device.luid};
}

// All backend factories treat an out-of-range ordinal as unavailable.
// Preserve the column in Details even when no device can be matched.
inline constexpr unsigned noGpu = std::numeric_limits<unsigned>::max();

// cl_amd_device_attribute_query only supplies bus, device and function.
// Resolve the missing domain only if the inventory rules out collisions.
inline bool uniqueAmdSlot(PciAddress address, const std::vector<LinuxGpuDevice>& drm) {
  bool found = false;
  for (const auto& gpu : drm) {
    if (gpu.vendor != GpuVendor::Amd) continue;
    auto other = parsePciAddress(gpu.pciSlotName);
    if (!other) return false;
    if ((*other)[1] != address[1] || (*other)[2] != address[2] || (*other)[3] != address[3]) continue;
    if (found || *other != address) return false;
    found = true;
  }
  return found;
}

inline unsigned matchGpu(const GpuIdentity& target, const std::vector<GpuIdentity>& devices, bool singleGpu,
                         const std::vector<LinuxGpuDevice>& drm = {}) {
  unsigned match = noGpu;
  for (unsigned i = 0; i < devices.size(); ++i) {
    const auto& device = devices[i];
    if (target.vendor != GpuVendor::Unknown && target.vendor != device.vendor) continue;
    if (target.luid && device.luid) {
      if (target.luid != device.luid) continue;
    } else if (target.pci && device.pci) {
      auto address = *device.pci;
      if (!device.hasDomain) {
        if (!uniqueAmdSlot(*target.pci, drm)) continue;
        address[0] = (*target.pci)[0];
      }
      if (*target.pci != address) continue;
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
