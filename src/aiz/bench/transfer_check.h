#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace aiz::bench {

inline std::string transferWorkload(std::size_t bytes, int copies, const char* hostMemory) {
  const auto size = bytes >= (1u << 20) ? std::to_string(bytes >> 20) + " MiB" : std::to_string(bytes >> 10) + " KiB";
  return size + ", " + std::to_string(copies) + " copies, " +
         hostMemory + ", host elapsed";
}

// Each page has a distinct marker, including pages more than 1 MiB apart.
// Change the source after upload warmup, and poison the destination after
// download warmup. A successful warmup alone cannot satisfy verification.
inline constexpr std::size_t transferPage = 4096;

inline void prepareTransfer(void* buffer, std::size_t bytes) {
  auto* data = static_cast<unsigned char*>(buffer);
  if (!bytes) return;
  std::memset(data, 0xa5, bytes);
  for (std::size_t offset = 0; offset < bytes; offset += transferPage) {
    const auto marker = static_cast<std::uint32_t>(offset / transferPage) ^ 0x5a5a5a5au;
    std::memcpy(data + offset, &marker, std::min(sizeof(marker), bytes - offset));
  }
}

inline bool verifyTransfer(const void* buffer, std::size_t bytes) {
  const auto* data = static_cast<const unsigned char*>(buffer);
  std::array<unsigned char, transferPage> expected;
  expected.fill(0xa5);
  for (std::size_t offset = 0; offset < bytes; offset += transferPage) {
    const auto marker = static_cast<std::uint32_t>(offset / transferPage) ^ 0x5a5a5a5au;
    std::memcpy(expected.data(), &marker, sizeof(marker));
    if (std::memcmp(data + offset, expected.data(), std::min(transferPage, bytes - offset))) return false;
  }
  return bytes != 0;
}

}  // namespace aiz::bench
