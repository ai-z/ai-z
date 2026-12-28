#pragma once

#include <aiz/metrics/units.h>

#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace aiz {

// Per-device readings shared by vendor collectors and unified GPU samples.
// Keep cumulative counters as integers so callers can take exact deltas.
struct GpuDeviceCounters {
  std::optional<double> jpegUtilPct;
  std::optional<double> ofaUtilPct;
  std::optional<unsigned int> videoClockMHz;
  std::optional<unsigned int> fanRpm;
  std::optional<double> fanPct;
  std::optional<double> powerLimitWatts;
  std::optional<double> powerAverageWatts;  // Averaging window depends on the device.
  std::optional<double> powerInstantWatts;
  std::optional<std::uint64_t> energyMilliJoules;  // Cumulative device counter.
  std::optional<bool> throttled;
  std::optional<std::uint64_t> powerCapNs;
  std::optional<std::uint64_t> thermalThrottleNs;
  std::optional<std::uint64_t> swThermalSlowdownNs;
  std::optional<std::uint64_t> hwThermalSlowdownNs;
  std::optional<std::uint64_t> hwPowerBrakeNs;
  std::optional<unsigned int> pcieLinkWidth;
  std::optional<unsigned int> pcieLinkGen;
  std::optional<std::uint64_t> pcieReplayCount;
  std::optional<std::uint64_t> bar1UsedBytes;
  std::optional<std::uint64_t> bar1TotalBytes;
};

// Shared by the Linux collectors, single-shot API and TUI. Missing samples stay optional.
struct GpuSensors : GpuDeviceCounters {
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
  std::optional<unsigned int> voltageMv;
  std::optional<unsigned int> socVoltageMv;
  std::optional<unsigned int> memVoltageMv;
  std::optional<double> vrGfxTempC;
  std::optional<double> vrSocTempC;
  std::optional<double> vrMemTempC;
  std::optional<double> videoActivityPct;  // Combined multimedia engine activity
  std::optional<double> computeUtilPct;
  std::optional<double> renderUtilPct;
  std::optional<double> clientBusyPct;  // Busiest engine class across readable DRM clients.
  std::optional<double> copyUtilPct;
  std::optional<double> mediaEnhancementUtilPct;
  std::optional<double> threeDUtilPct;
  std::optional<double> euActivePct;
  std::optional<double> euStallPct;
  std::optional<double> euIdlePct;
  // Decimal MB/s. Bandwidth saturation is distinct from controller busy time.
  std::optional<double> memoryReadMBps;
  std::optional<double> memoryWriteMBps;
  std::optional<double> memoryBandwidthPct;
  std::optional<double> xeLinkRxMBps;
  std::optional<double> xeLinkTxMBps;
  std::optional<double> packagePowerWatts;
  std::optional<std::uint64_t> packageEnergyMilliJoules;
  std::optional<double> powerBurstWatts;
  std::optional<double> powerPeakWatts;
  std::optional<double> powerMaxLimitWatts;
  std::optional<double> boardTempC;
  std::optional<double> regulatorTempC;
  std::optional<std::uint64_t> offlineMemoryPages;
  std::optional<bool> eccEnabled;
  std::optional<std::string> deviceHealth;
  std::string throttleReason;
  // Variable numbers of engine instances, fabric ports and RAS categories.
  std::map<std::string, double> engineUtilPct;
  std::map<std::string, double> xeLinkMBps;
  std::map<std::string, std::uint64_t> rasErrors;
  std::optional<double> visibleVramUsedGiB;  // CPU-visible subset of VRAM
  std::optional<double> visibleVramTotalGiB;
  // AMD firmware sampling cycles. These have no fixed duration in ns.
  std::optional<std::uint64_t> sampleCycles;
  std::optional<std::uint64_t> prochotCycles;
  std::optional<std::uint64_t> pptCycles;
  std::optional<std::uint64_t> socketThermalCycles;
  std::optional<std::uint64_t> vrThermalCycles;
  std::optional<std::uint64_t> hbmThermalCycles;
  std::optional<double> gttUsedGiB;
  std::optional<double> gttTotalGiB;
  std::optional<std::uint64_t> eccCorrectable;
  std::optional<std::uint64_t> eccUncorrectable;
  std::optional<std::uint64_t> eccDeferred;

  // Clocks (MHz) when available.
  std::optional<unsigned int> gpuClockMHz;
  std::optional<unsigned int> memClockMHz;
  std::optional<unsigned int> socClockMHz;
  std::optional<unsigned int> fabricClockMHz;
  std::optional<unsigned int> dclkMHz;

  // Encoder/decoder utilization (0..100).
  std::optional<double> encoderUtilPct;
  std::optional<double> decoderUtilPct;

  // Best-effort textual state.
  std::string pstate;

  // MiB/s. Field names retain their original spelling for API compatibility.
  std::optional<double> pcieRxMBps;
  std::optional<double> pcieTxMBps;
  // Firmware may expose only the sum of both directions.
  std::optional<double> pcieCombinedGBps;
  bool pcieEstimated = false;
  std::string pcieTrafficNote;
  bool pciePermissionDenied = false;

  // Short reason when PCIe link fields are unavailable (e.g. "ADLX missing").
  std::string pcieLinkNote;

  std::optional<double> vramPercent() const {
    if (!vramFreeGiB()) return std::nullopt;
    return (*vramUsedGiB / *vramTotalGiB) * 100.0;
  }

  std::optional<double> vramFreeGiB() const {
    if (vramTotalGiB && vramUsedGiB && std::isfinite(*vramTotalGiB) &&
        *vramTotalGiB > 0 && *vramUsedGiB >= 0 && *vramUsedGiB <= *vramTotalGiB)
      return *vramTotalGiB - *vramUsedGiB;
    return {};
  }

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
    return units::toGigabytesPerSecond(*pcieRxMBps + *pcieTxMBps);
  }
};

}  // namespace aiz
