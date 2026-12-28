#pragma once

#include <aiz/metrics/telemetry.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string_view>

namespace aiz::metrics {

// PDH names encode both identities, e.g.
// pid_10160_luid_0x00000000_0x0000acd3_phys_0_eng_0_engtype_3D.
// Reject malformed or overflowing components to avoid matching the wrong GPU.
inline std::optional<std::uint32_t> instanceNumber(std::wstring_view text, unsigned base) {
  if (base == 16 && (text.starts_with(L"0x") || text.starts_with(L"0X"))) text.remove_prefix(2);
  if (text.empty()) return {};
  std::uint64_t value = 0;
  for (const wchar_t ch : text) {
    unsigned digit;
    if (ch >= L'0' && ch <= L'9') digit = ch - L'0';
    else if (ch >= L'a' && ch <= L'f') digit = ch - L'a' + 10;
    else if (ch >= L'A' && ch <= L'F') digit = ch - L'A' + 10;
    else return {};
    if (digit >= base) return {};
    value = value * base + digit;
    if (value > UINT32_MAX) return {};
  }
  return static_cast<std::uint32_t>(value);
}

inline std::optional<std::uint32_t> instancePid(std::wstring_view name) {
  if (!name.starts_with(L"pid_")) return {};
  name.remove_prefix(4);
  const auto pid = instanceNumber(name.substr(0, name.find(L'_')), 10);
  if (pid == 0) return {};
  return pid;
}

inline std::optional<std::uint64_t> instanceLuid(std::wstring_view name) {
  const auto index = name.find(L"luid_");
  if (index == name.npos || (index && name[index - 1] != L'_')) return {};
  name.remove_prefix(index + 5);
  const auto split = name.find(L'_');
  if (split == name.npos) return {};
  const auto high = instanceNumber(name.substr(0, split), 16);
  name.remove_prefix(split + 1);
  const auto low = instanceNumber(name.substr(0, name.find(L'_')), 16);
  if (!high || !low) return {};
  return (static_cast<std::uint64_t>(*high) << 32) | *low;
}

struct WindowsAdapter {
  std::optional<std::uint64_t> luid;
  std::uint64_t dedicatedBytes = 0;
};

struct WindowsAdapterCounters {
  std::optional<double> busiestPct, computePct, copyPct;
  std::optional<double> dedicatedGiB, sharedGiB;
};
using WindowsAdapterMap = std::map<std::uint64_t, WindowsAdapterCounters>;

struct WindowsProcessCounters {
  std::optional<double> busiestEngine, dedicatedGiB, sharedGiB;

  // The process table shows combined GPU memory across the reported segments.
  std::optional<double> memoryGiB() const {
    if (!dedicatedGiB && !sharedGiB) return {};
    return dedicatedGiB.value_or(0) + sharedGiB.value_or(0);
  }
};
using WindowsProcessMap = std::map<std::uint32_t, WindowsProcessCounters>;

// Only match by adapter identity. A process budget or shared system RAM
// cannot be used as a denominator for dedicated memory occupancy.
inline void applyAdapterCounters(GpuTelemetrySnapshot& gpu, const WindowsAdapter& adapter,
                                 const WindowsAdapterMap& readings) {
  if (!adapter.luid) return;
  if ((!gpu.vramTotalGiB || *gpu.vramTotalGiB <= 0) && adapter.dedicatedBytes)
    gpu.vramTotalGiB = static_cast<double>(adapter.dedicatedBytes) / (1ULL << 30);
  const auto it = readings.find(*adapter.luid);
  if (it == readings.end()) return;
  const auto& pdh = it->second;
  if (!gpu.vramUsedGiB) gpu.vramUsedGiB = pdh.dedicatedGiB;
  if (!gpu.utilPct) gpu.utilPct = pdh.busiestPct;
  if (!gpu.computeUtilPct) gpu.computeUtilPct = pdh.computePct;
  if (!gpu.copyUtilPct) gpu.copyUtilPct = pdh.copyPct;
  if (gpu.source.empty()) gpu.source = "pdh";
}

}  // namespace aiz::metrics
