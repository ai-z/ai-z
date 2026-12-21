#pragma once

#include <cstddef>
#include <cstring>

namespace aiz::bench {

// Touch the entire transfer buffer before timing. Sample a marker per page
// and the last byte on readback to detect skipped or truncated transfers.
inline void prepareTransfer(void* buffer, std::size_t bytes) {
  auto* data = static_cast<unsigned char*>(buffer);
  if (!bytes) return;
  std::memset(data, 0xa5, bytes);
  for (std::size_t offset = 0; offset < bytes; offset += 4096)
    data[offset] = static_cast<unsigned char>((offset / 4096) ^ 0x5a);
}

inline bool verifyTransfer(const void* buffer, std::size_t bytes) {
  const auto* data = static_cast<const unsigned char*>(buffer);
  for (std::size_t offset = 0; offset < bytes; offset += 4096)
    if (data[offset] != static_cast<unsigned char>((offset / 4096) ^ 0x5a)) return false;
  return bytes && ((bytes - 1) % 4096 == 0 || data[bytes - 1] == 0xa5);
}

}  // namespace aiz::bench
