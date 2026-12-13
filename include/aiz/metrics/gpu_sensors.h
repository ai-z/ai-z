#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace aiz {

// Shared by the Linux collectors, single-shot API and TUI. Missing samples stay optional.
struct GpuSensors {
  // Percent (0..100).
  std::optional<double> utilPct;
  std::optional<double> memActivityPct;

  // Absolute memory.
  std::optional<double> vramUsedGiB;
  std::optional<double> vramTotalGiB;

  // Board sensors.
  std::optional<double> tempC;

  std::optional<double> hotspotC;
  std::optional<double> memoryTempC;
  std::optional<double> powerLimitWatts;
  std::optional<unsigned int> fanRpm;
  std::optional<double> fanPct;
  std::optional<unsigned int> voltageMv;
  std::optional<bool> throttled;
  std::optional<double> videoActivityPct;  // Combined multimedia engine activity
  std::optional<double> gttUsedGiB;
  std::optional<double> gttTotalGiB;
  std::optional<std::uint64_t> eccCorrectable;
  std::optional<std::uint64_t> eccUncorrectable;
  std::optional<std::uint64_t> eccDeferred;

  // Clocks (MHz) when available.
  std::optional<unsigned int> gpuClockMHz;
  std::optional<unsigned int> memClockMHz;

  // Encoder/decoder utilization (0..100).
  std::optional<double> encoderUtilPct;
  std::optional<double> decoderUtilPct;

  // Best-effort textual state.
  std::string pstate;

  // PCIe link info (if known).
  std::optional<unsigned int> pcieLinkWidth;
  std::optional<unsigned int> pcieLinkGen;

  std::optional<double> pcieRxMBps;
  std::optional<double> pcieTxMBps;
  // Firmware may expose only the sum of both directions.
  std::optional<double> pcieCombinedGBps;
  bool pcieEstimated = false;
  std::string pcieTrafficNote;
  bool pciePermissionDenied = false;

  // Short reason when PCIe link fields are unavailable (e.g. "ADLX missing").
  std::string pcieLinkNote;

  std::optional<double> pcieCapacityGBps() const {
    if (!pcieLinkGen || !pcieLinkWidth || !*pcieLinkWidth) return std::nullopt;
    const double lanes = *pcieLinkWidth;
    switch (*pcieLinkGen) {
      case 1: return lanes * 0.25;
      case 2: return lanes * 0.5;
      case 3: return lanes * 128 / 130;
      case 4: return lanes * 2 * 128 / 130;
      case 5: return lanes * 4 * 128 / 130;
      case 6: return lanes * 8;
      default: return std::nullopt;
    }
  }

  std::string pcieStatus() const {
    if (pciePermissionDenied) return "Permission denied";
    if (!pcieTrafficNote.empty()) return pcieTrafficNote;
    if (pcieEstimated) return "Estimated RX/TX";
    if (pcieCombinedGBps) return "Combined only";
    return pcieRxMBps && pcieTxMBps ? "RX/TX" : "";
  }

  std::optional<double> pcieTotalGBps() const {
    if (pcieCombinedGBps) return pcieCombinedGBps;
    if (!pcieRxMBps || !pcieTxMBps) return std::nullopt;
    // Existing RX and TX readings use 1024^2 bytes per displayed MB.
    return (*pcieRxMBps + *pcieTxMBps) * (1024.0 * 1024.0 / 1e9);
  }
};

}  // namespace aiz
