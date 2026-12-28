#pragma once

namespace aiz::units {

// Directional PCIe and host I/O rates retain the original binary scale.
// PCIe capacity and combined throughput use decimal GB/s.
inline constexpr char mebibytesPerSecond[] = "MiB/s";
inline constexpr double bytesPerMiB = 1024.0 * 1024.0;
constexpr double toGigabytesPerSecond(double mibPerSecond) {
  return mibPerSecond * (bytesPerMiB / 1e9);
}

}  // namespace aiz::units
