#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

namespace aiz::sysfs {

inline std::optional<std::string> readTextFile(const std::filesystem::path& p) {
  std::ifstream f(p);
  if (!f) return std::nullopt;
  std::string s;
  std::getline(f, s);
  if (!f && s.empty()) return std::nullopt;
  // Trim trailing whitespace/newline.
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
  // Trim leading spaces.
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
  if (s.empty()) return std::nullopt;
  return s;
}

inline std::optional<std::uint64_t> readU64(const std::filesystem::path& p) {
  const auto s = readTextFile(p);
  if (!s) return std::nullopt;
  try {
    std::size_t idx = 0;
    const std::uint64_t v = std::stoull(*s, &idx, 0);
    if (idx != s->size() || s->front() == '-') return std::nullopt;
    return v;
  } catch (...) {
    return std::nullopt;
  }
}

struct DpmClocks {
  std::optional<unsigned> active;
  unsigned maximum = 0;
};

inline DpmClocks readDpmClocks(const std::filesystem::path& file) {
  std::ifstream in(file);
  DpmClocks clocks;
  unsigned levels = 0;
  for (std::string line; std::getline(in, line);) {
    std::istringstream row(line);
    std::string level, unit, mark;
    unsigned mhz;
    if (!(row >> level >> std::ws) || row.peek() == '-' || !(row >> mhz >> unit) || mhz == UINT32_MAX) continue;
    if (!level.ends_with(':') || (unit != "Mhz" && unit != "MHz" && unit != "mhz")) continue;
    if (row >> mark && mark == "*") clocks.active = mhz;
    // The S: row may give an instantaneous deep-sleep clock. Only numbered
    // levels describe the available performance states.
    if (level.size() < 2 || level.find_first_not_of("0123456789") != level.size() - 1) continue;
    ++levels;
    clocks.maximum = std::max(clocks.maximum, mhz);
  }
  // Some drivers publish only the active clock.
  if (levels < 2) clocks.maximum = 0;
  return clocks;
}

}  // namespace aiz::sysfs
