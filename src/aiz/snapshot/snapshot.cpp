// SPDX-License-Identifier: MIT
// Snapshot implementation - aggregates telemetry from all sources

#include <aiz/snapshot/snapshot.h>
#include <aiz/snapshot/json_writer.h>
#include "gpu_snapshot.h"
#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/ram_usage.h>
#include <aiz/metrics/disk_bandwidth.h>
#include <aiz/metrics/network_bandwidth.h>
#include <aiz/metrics/npu_info.h>
#include "../hw/cpu_identity.h"
#include "../metrics/gpu_reader.h"
#include "../metrics/polling.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

#if defined(AI_Z_PLATFORM_WINDOWS)
  #include <windows.h>
#else
  #include <csignal>
  #include <unistd.h>
#endif

namespace aiz {

namespace {

// Format helpers
std::string formatPercent(double pct) {
  std::ostringstream ss;
  ss << std::fixed << std::setprecision(0) << pct << "%";
  return ss.str();
}

std::string formatMHz(unsigned int mhz) {
  return std::to_string(mhz) + "MHz";
}

std::string formatCelsius(double temp) {
  std::ostringstream ss;
  ss << std::fixed << std::setprecision(0) << temp << "C";
  return ss.str();
}

std::string formatWatts(double watts, int precision = 0) {
  std::ostringstream ss;
  ss << std::fixed << std::setprecision(precision) << watts << "W";
  return ss.str();
}

std::string formatGiB(double gib) {
  std::ostringstream ss;
  ss << std::fixed << std::setprecision(1) << gib << "GiB";
  return ss.str();
}

std::string formatBandwidth(double value, const std::string& unit) {
  std::ostringstream ss;
  ss << std::fixed << std::setprecision(1) << value << " " << unit;
  return ss.str();
}

std::string getCurrentTimestamp() {
  auto now = std::chrono::system_clock::now();
  auto time = std::chrono::system_clock::to_time_t(now);
  std::tm tm{};
#if defined(AI_Z_PLATFORM_WINDOWS)
  gmtime_s(&tm, &time);
#else
  gmtime_r(&time, &tm);
#endif
  std::ostringstream ss;
  ss << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
  return ss.str();
}

// Signal handlers are process-wide, unlike individual captures. Only one CLI
// loop can own them, and all exit paths restore the previous handlers.
std::mutex loopMutex;
#if defined(AI_Z_PLATFORM_WINDOWS)
std::atomic<bool> interrupted{false};
BOOL WINAPI consoleHandler(DWORD signal) {
  if (signal != CTRL_C_EVENT && signal != CTRL_BREAK_EVENT) return FALSE;
  interrupted = true;
  return TRUE;
}
struct InterruptHandlers {
  InterruptHandlers() { SetConsoleCtrlHandler(consoleHandler, TRUE); }
  ~InterruptHandlers() { SetConsoleCtrlHandler(consoleHandler, FALSE); }
};
#else
volatile std::sig_atomic_t interrupted = 0;
void signalHandler(int) { interrupted = 1; }
struct InterruptHandlers {
  struct sigaction oldInt{}, oldTerm{};
  bool installedInt, installedTerm;
  InterruptHandlers() {
    struct sigaction sa{};
    sa.sa_handler = signalHandler;
    sigemptyset(&sa.sa_mask);
    installedInt = sigaction(SIGINT, &sa, &oldInt) == 0;
    installedTerm = sigaction(SIGTERM, &sa, &oldTerm) == 0;
  }
  ~InterruptHandlers() {
    if (installedInt) sigaction(SIGINT, &oldInt, nullptr);
    if (installedTerm) sigaction(SIGTERM, &oldTerm, nullptr);
  }
};
#endif

}  // namespace

DeviceSnapshot gpuSnapshot(const GpuTelemetry& gpu) {
  DeviceSnapshot dev;
  dev.device_type = "gpu";
  dev.device_name = gpu.name;
  if (!gpu.source.empty()) dev.source = gpu.source;
  if (!gpu.pciSlotName.empty()) dev.pci_slot = gpu.pciSlotName;
  if (!gpu.pstate.empty()) dev.pstate = gpu.pstate;
  if (gpu.memActivityPct) dev.memory_activity = formatPercent(*gpu.memActivityPct);
  if (gpu.hotspotC) dev.hotspot_temp = formatCelsius(*gpu.hotspotC);
  if (gpu.memoryTempC) dev.memory_temp = formatCelsius(*gpu.memoryTempC);
  if (gpu.fanPct) dev.fan_speed = formatPercent(*gpu.fanPct);
  if (gpu.fanRpm) dev.fan_rpm = std::to_string(*gpu.fanRpm) + " RPM";
  if (gpu.powerLimitWatts) dev.power_limit = formatWatts(*gpu.powerLimitWatts);
  if (gpu.voltageMv) dev.voltage = std::to_string(*gpu.voltageMv) + " mV";
  if (gpu.throttled) dev.throttled = *gpu.throttled ? "yes" : "no";
  if (gpu.videoActivityPct) dev.video_activity = formatPercent(*gpu.videoActivityPct);
  if (gpu.computeUtilPct) dev.compute_util = formatPercent(*gpu.computeUtilPct);
  if (gpu.clientBusyPct) dev.client_busy = formatPercent(*gpu.clientBusyPct);
  if (gpu.renderUtilPct) dev.render_util = formatPercent(*gpu.renderUtilPct);
  if (gpu.copyUtilPct) dev.copy_util = formatPercent(*gpu.copyUtilPct);
  if (gpu.mediaEnhancementUtilPct) dev.media_enhancement_util = formatPercent(*gpu.mediaEnhancementUtilPct);
  if (gpu.threeDUtilPct) dev.three_d_util = formatPercent(*gpu.threeDUtilPct);
  if (gpu.euActivePct) dev.eu_active = formatPercent(*gpu.euActivePct);
  if (gpu.euStallPct) dev.eu_stall = formatPercent(*gpu.euStallPct);
  if (gpu.euIdlePct) dev.eu_idle = formatPercent(*gpu.euIdlePct);
  if (gpu.memoryReadMBps) dev.memory_read = formatBandwidth(*gpu.memoryReadMBps, "MB/s");
  if (gpu.memoryWriteMBps) dev.memory_write = formatBandwidth(*gpu.memoryWriteMBps, "MB/s");
  if (gpu.memoryBandwidthPct) dev.memory_bandwidth_util = formatPercent(*gpu.memoryBandwidthPct);
  if (gpu.xeLinkRxMBps) dev.xe_link_rx = formatBandwidth(*gpu.xeLinkRxMBps, "MB/s");
  if (gpu.xeLinkTxMBps) dev.xe_link_tx = formatBandwidth(*gpu.xeLinkTxMBps, "MB/s");
  if (gpu.packagePowerWatts) dev.package_power = formatWatts(*gpu.packagePowerWatts, 3);
  if (gpu.packageEnergyMilliJoules) dev.package_energy = std::to_string(*gpu.packageEnergyMilliJoules) + " mJ";
  if (gpu.powerBurstWatts) dev.power_burst = formatWatts(*gpu.powerBurstWatts, 3);
  if (gpu.powerPeakWatts) dev.power_peak = formatWatts(*gpu.powerPeakWatts, 3);
  if (gpu.powerMaxLimitWatts) dev.power_max_limit = formatWatts(*gpu.powerMaxLimitWatts, 3);
  if (auto free = gpu.vramFreeGiB()) dev.vram_free = formatGiB(*free);
  if (gpu.boardTempC) dev.board_temp = formatCelsius(*gpu.boardTempC);
  if (gpu.regulatorTempC) dev.regulator_temp = formatCelsius(*gpu.regulatorTempC);
  if (gpu.offlineMemoryPages) dev.offline_memory_pages = std::to_string(*gpu.offlineMemoryPages);
  if (gpu.eccEnabled) dev.ecc_enabled = *gpu.eccEnabled ? "yes" : "no";
  dev.device_health = gpu.deviceHealth;
  if (!gpu.throttleReason.empty()) dev.throttle_reason = gpu.throttleReason;
  for (const auto& [key, pct] : gpu.engineUtilPct)
    dev.gpu_counters.emplace_back("engine_" + key, formatPercent(pct));
  for (const auto& [key, rate] : gpu.xeLinkMBps)
    dev.gpu_counters.emplace_back("xe_link_" + key, formatBandwidth(rate, "MB/s"));
  for (const auto& [key, count] : gpu.rasErrors)
    dev.gpu_counters.emplace_back("ras_" + key, std::to_string(count));
  if (gpu.encoderUtilPct) dev.encoder_util = formatPercent(*gpu.encoderUtilPct);
  if (gpu.decoderUtilPct) dev.decoder_util = formatPercent(*gpu.decoderUtilPct);
  if (gpu.jpegUtilPct) dev.jpeg_util = formatPercent(*gpu.jpegUtilPct);
  if (gpu.ofaUtilPct) dev.ofa_util = formatPercent(*gpu.ofaUtilPct);
  if (gpu.videoClockMHz) dev.video_clock = formatMHz(*gpu.videoClockMHz);
  if (gpu.powerAverageWatts) dev.power_average = formatWatts(*gpu.powerAverageWatts, 3);
  if (gpu.powerInstantWatts) dev.power_instant = formatWatts(*gpu.powerInstantWatts, 3);
  if (gpu.energyMilliJoules) dev.energy = std::to_string(*gpu.energyMilliJoules) + " mJ";
  if (gpu.powerCapNs) dev.power_cap_time = std::to_string(*gpu.powerCapNs) + " ns";
  if (gpu.thermalThrottleNs) dev.thermal_throttle_time = std::to_string(*gpu.thermalThrottleNs) + " ns";
  if (gpu.swThermalSlowdownNs) dev.sw_thermal_slowdown_time = std::to_string(*gpu.swThermalSlowdownNs) + " ns";
  if (gpu.hwThermalSlowdownNs) dev.hw_thermal_slowdown_time = std::to_string(*gpu.hwThermalSlowdownNs) + " ns";
  if (gpu.hwPowerBrakeNs) dev.hw_power_brake_time = std::to_string(*gpu.hwPowerBrakeNs) + " ns";
  if (gpu.pcieReplayCount) dev.pcie_replay_count = std::to_string(*gpu.pcieReplayCount);
  if (gpu.bar1UsedBytes) dev.bar1_used = std::to_string(*gpu.bar1UsedBytes) + " B";
  if (gpu.bar1TotalBytes) dev.bar1_total = std::to_string(*gpu.bar1TotalBytes) + " B";
  if (gpu.socClockMHz) dev.soc_clock = formatMHz(*gpu.socClockMHz);
  if (gpu.fabricClockMHz) dev.fabric_clock = formatMHz(*gpu.fabricClockMHz);
  if (gpu.dclkMHz) dev.dclk = formatMHz(*gpu.dclkMHz);
  if (gpu.socVoltageMv) dev.soc_voltage = std::to_string(*gpu.socVoltageMv) + " mV";
  if (gpu.memVoltageMv) dev.mem_voltage = std::to_string(*gpu.memVoltageMv) + " mV";
  if (gpu.vrGfxTempC) dev.vr_gfx_temp = formatCelsius(*gpu.vrGfxTempC);
  if (gpu.vrSocTempC) dev.vr_soc_temp = formatCelsius(*gpu.vrSocTempC);
  if (gpu.vrMemTempC) dev.vr_mem_temp = formatCelsius(*gpu.vrMemTempC);
  if (gpu.visibleVramUsedGiB) dev.visible_vram_used = formatGiB(*gpu.visibleVramUsedGiB);
  if (gpu.visibleVramTotalGiB) dev.visible_vram_total = formatGiB(*gpu.visibleVramTotalGiB);
  if (gpu.sampleCycles) dev.sample_cycles = std::to_string(*gpu.sampleCycles);
  if (gpu.prochotCycles) dev.prochot_cycles = std::to_string(*gpu.prochotCycles);
  if (gpu.pptCycles) dev.ppt_cycles = std::to_string(*gpu.pptCycles);
  if (gpu.socketThermalCycles) dev.socket_thermal_cycles = std::to_string(*gpu.socketThermalCycles);
  if (gpu.vrThermalCycles) dev.vr_thermal_cycles = std::to_string(*gpu.vrThermalCycles);
  if (gpu.hbmThermalCycles) dev.hbm_thermal_cycles = std::to_string(*gpu.hbmThermalCycles);
  if (gpu.gttUsedGiB) dev.gtt_used = formatGiB(*gpu.gttUsedGiB);
  if (gpu.gttTotalGiB) dev.gtt_total = formatGiB(*gpu.gttTotalGiB);
  if (gpu.eccCorrectable) dev.ecc_correctable = std::to_string(*gpu.eccCorrectable);
  if (gpu.eccUncorrectable) dev.ecc_uncorrectable = std::to_string(*gpu.eccUncorrectable);
  if (gpu.eccDeferred) dev.ecc_deferred = std::to_string(*gpu.eccDeferred);
  if (gpu.pcieLinkGen) dev.pcie_gen = std::to_string(*gpu.pcieLinkGen);
  if (gpu.pcieLinkWidth) dev.pcie_width = std::to_string(*gpu.pcieLinkWidth);
  if (auto cap = gpu.pcieCapacityGBps()) dev.pcie_capacity = formatBandwidth(*cap, "GB/s");
  if (gpu.pcieRxMBps) dev.pcie_rx = formatBandwidth(*gpu.pcieRxMBps, units::mebibytesPerSecond);
  if (gpu.pcieTxMBps) dev.pcie_tx = formatBandwidth(*gpu.pcieTxMBps, units::mebibytesPerSecond);
  if (auto total = gpu.pcieTotalGBps()) dev.pcie_total = formatBandwidth(*total, "GB/s");
  if (auto status = gpu.pcieStatus(); !status.empty()) dev.pcie_status = status;

  if (gpu.gpuClockMHz) {
    dev.gpu_clock = formatMHz(*gpu.gpuClockMHz);
  }
  if (gpu.memClockMHz) {
    dev.mem_clock = formatMHz(*gpu.memClockMHz);
  }
  if (gpu.tempC) {
    dev.temp = formatCelsius(*gpu.tempC);
  }
  if (gpu.powerWatts) {
    dev.power_draw = formatWatts(*gpu.powerWatts);
  }
  if (gpu.utilPct) {
    dev.gpu_util = formatPercent(*gpu.utilPct);
  }
  if (gpu.vramUsedGiB) dev.vram_used = formatGiB(*gpu.vramUsedGiB);
  if (gpu.vramTotalGiB) dev.vram_total = formatGiB(*gpu.vramTotalGiB);
  if (const auto occupancy = gpu.vramPercent()) {
    dev.vram_util = formatPercent(*occupancy);
    dev.mem_util = dev.vram_util;  // Legacy JSON name for VRAM occupancy.
  }
  return dev;
}

namespace {

std::vector<DeviceSnapshot> npuMetadata() {
  std::vector<DeviceSnapshot> devices;
  for (const auto& npu : probeNpuDevices().devices) {
    auto& dev = devices.emplace_back();
    dev.device_type = "npu";
    dev.device_name = npu.name;
    dev.npu_vendor = npuVendorToString(npu.vendor);
    if (npu.peakTops) {
      std::ostringstream ss;
      ss << std::fixed << std::setprecision(1) << *npu.peakTops << " TOPS";
      dev.peak_tops = ss.str();
    }
    if (!npu.driverVersion.empty()) dev.driver_version = npu.driverVersion;
  }
  return devices;
}

class SnapshotSession {
  using Clock = std::chrono::steady_clock;
  CpuUsageCollector cpu_;
  DiskBandwidthCollector disk_;
  NetworkBandwidthCollector network_{NetworkBandwidthMode::Rx};
  hw::CpuIdentity identity_;
  std::vector<DeviceSnapshot> npus_;
  std::optional<metrics::GpuSamplingSession> stream_;
  Clock::time_point refresh_{};

public:
  explicit SnapshotSession(bool streaming) {
    cpu_.sample();
    disk_.sampleBoth();
    network_.sampleBoth();
    const auto ready = Clock::now() + std::chrono::milliseconds(100);
    identity_ = hw::cpuIdentity();
    npus_ = npuMetadata();
    if (streaming) {
      stream_.emplace();
      refresh_ = Clock::now() + std::chrono::seconds(5);
    }
    // Let discovery overlap the first interval. Do not discard a GPU sample.
    std::this_thread::sleep_until(ready);
  }

  SystemSnapshot capture() {
    if (stream_ && Clock::now() >= refresh_) {
      const auto inventory = detectGpus();
      if (!stream_->matches(inventory)) {
        stream_.emplace(inventory);
        npus_ = npuMetadata();
      }
      refresh_ = Clock::now() + std::chrono::seconds(5);
    }
    SystemSnapshot snapshot{getCurrentTimestamp(), {}};
    // The one-shot Intel path takes its own short baseline. Streaming readers
    // instead retain the last poll and expose gaps for unprimed device rates.
    const auto gpus = stream_ ? stream_->sample() : sampleAllGpuTelemetry();
    for (const auto& gpu : gpus) snapshot.devices.push_back(gpuSnapshot(gpu));
    {
      auto& dev = snapshot.devices.emplace_back();
      dev.device_type = "cpu";
      dev.device_name = identity_.name.empty() ? "CPU" : identity_.name;
      if (auto cpu = cpu_.sample()) dev.cpu_util = formatPercent(cpu->value);
      if (!identity_.logicalCores.empty()) dev.core_count = identity_.logicalCores;
    }
    if (auto ram = readRamUsage()) {
      auto& dev = snapshot.devices.emplace_back();
      dev.device_type = "ram";
      dev.device_name = "System Memory";
      dev.ram_used = formatGiB(ram->usedGiB);
      dev.ram_total = formatGiB(ram->totalGiB);
      dev.ram_util = formatPercent(ram->usedPct);
    }
    snapshot.devices.insert(snapshot.devices.end(), npus_.begin(), npus_.end());
    const auto disk = disk_.sampleBoth();
    if (disk.input || disk.output) {
      auto& dev = snapshot.devices.emplace_back();
      dev.device_type = "disk";
      dev.device_name = "Disk I/O";
      if (disk.input) dev.read_bw = formatBandwidth(disk.input->value, disk.input->unit);
      if (disk.output) dev.write_bw = formatBandwidth(disk.output->value, disk.output->unit);
    }
    const auto net = network_.sampleBoth();
    if (net.input || net.output) {
      auto& dev = snapshot.devices.emplace_back();
      dev.device_type = "network";
      dev.device_name = "Network I/O";
      if (net.input) dev.rx_bw = formatBandwidth(net.input->value, net.input->unit);
      if (net.output) dev.tx_bw = formatBandwidth(net.output->value, net.output->unit);
    }
    return snapshot;
  }
};

}  // namespace

SystemSnapshot captureSystemSnapshot() {
  return SnapshotSession(false).capture();
}

std::string snapshotToJson(const SystemSnapshot& snapshot) {
  json::ArrayBuilder devicesArray;
  for (const auto& dev : snapshot.devices) {
    json::ObjectBuilder devObj;
    devObj.addString("device_type", dev.device_type);
    devObj.addString("device_name", dev.device_name);

    // GPU fields
    devObj.addOptionalString("gpu_clock", dev.gpu_clock);
    devObj.addOptionalString("mem_clock", dev.mem_clock);
    devObj.addOptionalString("temp", dev.temp);
    devObj.addOptionalString("fan_speed", dev.fan_speed);
    devObj.addOptionalString("power_draw", dev.power_draw);
    devObj.addOptionalString("gpu_util", dev.gpu_util);
    devObj.addOptionalString("mem_util", dev.mem_util);
    devObj.addOptionalString("vram_used", dev.vram_used);
    devObj.addOptionalString("vram_total", dev.vram_total);

    devObj.addOptionalString("pci_slot", dev.pci_slot);
    devObj.addOptionalString("source", dev.source);
    devObj.addOptionalString("vram_util", dev.vram_util);
    devObj.addOptionalString("memory_activity", dev.memory_activity);
    devObj.addOptionalString("hotspot_temp", dev.hotspot_temp);
    devObj.addOptionalString("memory_temp", dev.memory_temp);
    devObj.addOptionalString("fan_rpm", dev.fan_rpm);
    devObj.addOptionalString("power_limit", dev.power_limit);
    devObj.addOptionalString("voltage", dev.voltage);
    devObj.addOptionalString("throttled", dev.throttled);
    devObj.addOptionalString("video_activity", dev.video_activity);
    devObj.addOptionalString("compute_util", dev.compute_util);
    devObj.addOptionalString("client_busy", dev.client_busy);
    devObj.addOptionalString("render_util", dev.render_util);
    devObj.addOptionalString("copy_util", dev.copy_util);
    devObj.addOptionalString("media_enhancement_util", dev.media_enhancement_util);
    devObj.addOptionalString("three_d_util", dev.three_d_util);
    devObj.addOptionalString("eu_active", dev.eu_active);
    devObj.addOptionalString("eu_stall", dev.eu_stall);
    devObj.addOptionalString("eu_idle", dev.eu_idle);
    devObj.addOptionalString("memory_read", dev.memory_read);
    devObj.addOptionalString("memory_write", dev.memory_write);
    devObj.addOptionalString("memory_bandwidth_util", dev.memory_bandwidth_util);
    devObj.addOptionalString("xe_link_rx", dev.xe_link_rx);
    devObj.addOptionalString("xe_link_tx", dev.xe_link_tx);
    devObj.addOptionalString("package_power", dev.package_power);
    devObj.addOptionalString("package_energy", dev.package_energy);
    devObj.addOptionalString("power_burst", dev.power_burst);
    devObj.addOptionalString("power_peak", dev.power_peak);
    devObj.addOptionalString("power_max_limit", dev.power_max_limit);
    devObj.addOptionalString("vram_free", dev.vram_free);
    devObj.addOptionalString("board_temp", dev.board_temp);
    devObj.addOptionalString("regulator_temp", dev.regulator_temp);
    devObj.addOptionalString("offline_memory_pages", dev.offline_memory_pages);
    devObj.addOptionalString("ecc_enabled", dev.ecc_enabled);
    devObj.addOptionalString("device_health", dev.device_health);
    devObj.addOptionalString("throttle_reason", dev.throttle_reason);
    for (const auto& [key, value] : dev.gpu_counters) devObj.addString(key, value);
    devObj.addOptionalString("encoder_util", dev.encoder_util);
    devObj.addOptionalString("decoder_util", dev.decoder_util);
    devObj.addOptionalString("jpeg_util", dev.jpeg_util);
    devObj.addOptionalString("ofa_util", dev.ofa_util);
    devObj.addOptionalString("video_clock", dev.video_clock);
    devObj.addOptionalString("power_average", dev.power_average);
    devObj.addOptionalString("power_instant", dev.power_instant);
    devObj.addOptionalString("energy", dev.energy);
    devObj.addOptionalString("power_cap_time", dev.power_cap_time);
    devObj.addOptionalString("thermal_throttle_time", dev.thermal_throttle_time);
    devObj.addOptionalString("sw_thermal_slowdown_time", dev.sw_thermal_slowdown_time);
    devObj.addOptionalString("hw_thermal_slowdown_time", dev.hw_thermal_slowdown_time);
    devObj.addOptionalString("hw_power_brake_time", dev.hw_power_brake_time);
    devObj.addOptionalString("pcie_replay_count", dev.pcie_replay_count);
    devObj.addOptionalString("bar1_used", dev.bar1_used);
    devObj.addOptionalString("bar1_total", dev.bar1_total);
    devObj.addOptionalString("soc_clock", dev.soc_clock);
    devObj.addOptionalString("fabric_clock", dev.fabric_clock);
    devObj.addOptionalString("dclk", dev.dclk);
    devObj.addOptionalString("soc_voltage", dev.soc_voltage);
    devObj.addOptionalString("mem_voltage", dev.mem_voltage);
    devObj.addOptionalString("vr_gfx_temp", dev.vr_gfx_temp);
    devObj.addOptionalString("vr_soc_temp", dev.vr_soc_temp);
    devObj.addOptionalString("vr_mem_temp", dev.vr_mem_temp);
    devObj.addOptionalString("visible_vram_used", dev.visible_vram_used);
    devObj.addOptionalString("visible_vram_total", dev.visible_vram_total);
    devObj.addOptionalString("sample_cycles", dev.sample_cycles);
    devObj.addOptionalString("prochot_cycles", dev.prochot_cycles);
    devObj.addOptionalString("ppt_cycles", dev.ppt_cycles);
    devObj.addOptionalString("socket_thermal_cycles", dev.socket_thermal_cycles);
    devObj.addOptionalString("vr_thermal_cycles", dev.vr_thermal_cycles);
    devObj.addOptionalString("hbm_thermal_cycles", dev.hbm_thermal_cycles);
    devObj.addOptionalString("gtt_used", dev.gtt_used);
    devObj.addOptionalString("gtt_total", dev.gtt_total);
    devObj.addOptionalString("ecc_correctable", dev.ecc_correctable);
    devObj.addOptionalString("ecc_uncorrectable", dev.ecc_uncorrectable);
    devObj.addOptionalString("ecc_deferred", dev.ecc_deferred);
    devObj.addOptionalString("pcie_gen", dev.pcie_gen);
    devObj.addOptionalString("pcie_width", dev.pcie_width);
    devObj.addOptionalString("pcie_capacity", dev.pcie_capacity);
    devObj.addOptionalString("pcie_rx", dev.pcie_rx);
    devObj.addOptionalString("pcie_tx", dev.pcie_tx);
    devObj.addOptionalString("pcie_total", dev.pcie_total);
    devObj.addOptionalString("pcie_status", dev.pcie_status);
    devObj.addOptionalString("pstate", dev.pstate);

    // CPU fields
    devObj.addOptionalString("cpu_util", dev.cpu_util);
    devObj.addOptionalString("core_count", dev.core_count);

    // NPU fields
    devObj.addOptionalString("npu_vendor", dev.npu_vendor);
    devObj.addOptionalString("peak_tops", dev.peak_tops);
    devObj.addOptionalString("driver_version", dev.driver_version);

    // Disk fields
    devObj.addOptionalString("read_bw", dev.read_bw);
    devObj.addOptionalString("write_bw", dev.write_bw);
    devObj.addOptionalString("total_bw", dev.total_bw);

    // Network fields
    devObj.addOptionalString("rx_bw", dev.rx_bw);
    devObj.addOptionalString("tx_bw", dev.tx_bw);

    // RAM fields
    devObj.addOptionalString("ram_used", dev.ram_used);
    devObj.addOptionalString("ram_total", dev.ram_total);
    devObj.addOptionalString("ram_util", dev.ram_util);

    devicesArray.addRaw(devObj.build());
  }

  // Manually construct the final JSON with devices array
  std::ostringstream ss;
  ss << "{\"timestamp\": \"" << json::escape(snapshot.timestamp) << "\", ";
  ss << "\"devices\": " << devicesArray.build() << "}";

  return ss.str();
}

void clearScreen() {
#if defined(AI_Z_PLATFORM_WINDOWS)
  DWORD mode = 0;
  if (!GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) ||
      !(mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING)) return;
#else
  if (!::isatty(STDOUT_FILENO)) return;
#endif
  std::cout << "\033[2J\033[H";
}

int runSnapshotLoop(int intervalMs) {
  using namespace std::chrono;
  std::unique_lock lock(loopMutex, std::try_to_lock);
  if (!lock || intervalMs <= 0) return 1;
  interrupted = false;
  InterruptHandlers handlers;
  SnapshotSession session(true);
  auto next = steady_clock::now();
  while (!interrupted) {
    const auto line = snapshotToJson(session.capture());
    if (interrupted) break;
    clearScreen();
    std::cout << line << '\n';
    if (!std::cout.flush()) return 1;
    next = metrics::nextPoll(next, milliseconds(intervalMs));
    while (!interrupted && steady_clock::now() < next)
      std::this_thread::sleep_until(std::min(next, steady_clock::now() + 50ms));
  }
  return 0;
}

}  // namespace aiz
