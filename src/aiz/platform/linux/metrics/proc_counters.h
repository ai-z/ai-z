#pragma once

#include <array>
#include <charconv>
#include <istream>
#include <string>

namespace aiz::platform {

// Read the required fields and leave optional kernel extensions untouched.
// Formatted unsigned extraction accepts negative numbers and partial tokens.
template <typename UInt, std::size_t N>
bool readProcCounters(std::istream& row, std::array<UInt, N>& counters) {
  std::string token;
  for (auto& value : counters) {
    if (!(row >> token)) return false;
    const auto* end = token.data() + token.size();
    const auto [ptr, ec] = std::from_chars(token.data(), end, value);
    if (ec != std::errc{} || ptr != end) return false;
  }
  return true;
}

}  // namespace aiz::platform
