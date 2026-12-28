// SPDX-License-Identifier: MIT
// Stable record fields shared by the Python properties and numeric JSON writer.
#pragma once

#include <aiz/sdk/json.h>
#include <type_traits>

namespace aiz::sdk {

template<class Fields>
void describe(Fields& f, std::type_identity<Sample>) {
  f.write("value", &Sample::value);
  f.write("unit", &Sample::unit);
  f.write("label", &Sample::label);
}

template<class Fields>
void describe(Fields& f, std::type_identity<RamUsage>) {
  f.write("used_gib", &RamUsage::usedGiB);
  f.write("total_gib", &RamUsage::totalGiB);
  f.write("used_pct", &RamUsage::usedPct);
}

template<class Fields>
void describe(Fields& f, std::type_identity<GpuDeviceCounters>) {
  f.read("jpeg_util_pct", &GpuDeviceCounters::jpegUtilPct);
  f.read("ofa_util_pct", &GpuDeviceCounters::ofaUtilPct);
  f.read("video_clock_mhz", &GpuDeviceCounters::videoClockMHz);
  f.read("fan_pct", &GpuDeviceCounters::fanPct);
  f.read("fan_rpm", &GpuDeviceCounters::fanRpm);
  f.read("power_limit_watts", &GpuDeviceCounters::powerLimitWatts);
  f.read("power_average_watts", &GpuDeviceCounters::powerAverageWatts);
  f.read("power_instant_watts", &GpuDeviceCounters::powerInstantWatts);
  f.read("energy_mj", &GpuDeviceCounters::energyMilliJoules);
  f.read("throttled", &GpuDeviceCounters::throttled);
  f.read("power_cap_ns", &GpuDeviceCounters::powerCapNs);
  f.read("thermal_throttle_ns", &GpuDeviceCounters::thermalThrottleNs);
  f.read("sw_thermal_slowdown_ns", &GpuDeviceCounters::swThermalSlowdownNs);
  f.read("hw_thermal_slowdown_ns", &GpuDeviceCounters::hwThermalSlowdownNs);
  f.read("hw_power_brake_ns", &GpuDeviceCounters::hwPowerBrakeNs);
  f.read("pcie_link_gen", &GpuDeviceCounters::pcieLinkGen);
  f.read("pcie_link_width", &GpuDeviceCounters::pcieLinkWidth);
  f.read("pcie_replay_count", &GpuDeviceCounters::pcieReplayCount);
  f.read("bar1_used_bytes", &GpuDeviceCounters::bar1UsedBytes);
  f.read("bar1_total_bytes", &GpuDeviceCounters::bar1TotalBytes);
}

template<class Fields>
void describe(Fields& f, std::type_identity<NvmlTelemetry>) {
  f.write("gpu_util_pct", &NvmlTelemetry::gpuUtilPct);
  f.write("mem_util_pct", &NvmlTelemetry::memUtilPct);
  f.write("mem_used_gib", &NvmlTelemetry::memUsedGiB);
  f.write("mem_total_gib", &NvmlTelemetry::memTotalGiB);
  f.write("power_watts", &NvmlTelemetry::powerWatts);
  f.write("temp_c", &NvmlTelemetry::tempC);
  f.write("pstate", &NvmlTelemetry::pstate);
  f.write("encoder_util_pct", &NvmlTelemetry::encoderUtilPct);
  f.write("decoder_util_pct", &NvmlTelemetry::decoderUtilPct);
  f.write("gpu_clock_mhz", &NvmlTelemetry::gpuClockMHz);
  f.write("mem_clock_mhz", &NvmlTelemetry::memClockMHz);
  f.read("compute_capability", [](const NvmlTelemetry& t)
                          -> std::optional<std::pair<unsigned, unsigned>> {
    if (!t.smMajor) return {};
    return std::pair{t.smMajor, t.smMinor};
});
  f.read("multiprocessor_count", [](const NvmlTelemetry& t) -> std::optional<unsigned> {
    if (!t.multiprocessorCount) return {};
    return t.multiprocessorCount;
});
  f.read("mem_transfer_rate_mts", [](const NvmlTelemetry& t) -> std::optional<unsigned> {
    if (!t.memTransferRateMHz) return {};
    return t.memTransferRateMHz;
});
  f.read("mem_bus_width_bits", [](const NvmlTelemetry& t) -> std::optional<unsigned> {
    if (!t.memBusWidthBits) return {};
    return t.memBusWidthBits;
});
  f.read("max_mem_bandwidth_gbps", [](const NvmlTelemetry& t) -> std::optional<double> {
    if (!t.maxMemBandwidthGBps) return {};
    return t.maxMemBandwidthGBps;
});
  f.read("max_power_limit_watts", [](const NvmlTelemetry& t) -> std::optional<double> {
    if (!t.maxPowerLimitWatts) return {};
    return t.maxPowerLimitWatts;
});
}

template<class Fields>
void describe(Fields& f, std::type_identity<GpuSensors>) {
  f.read("gpu_clock_mhz", &GpuSensors::gpuClockMHz);
  f.read("mem_clock_mhz", &GpuSensors::memClockMHz);
  f.read("memory_activity_pct", &GpuSensors::memActivityPct);
  f.read("hotspot_c", &GpuSensors::hotspotC);
  f.read("memory_temp_c", &GpuSensors::memoryTempC);
  f.read("voltage_mv", &GpuSensors::voltageMv);
  f.read("video_activity_pct", &GpuSensors::videoActivityPct);
  f.read("encoder_util_pct", &GpuSensors::encoderUtilPct);
  f.read("decoder_util_pct", &GpuSensors::decoderUtilPct);
  f.read("compute_util_pct", &GpuSensors::computeUtilPct);
  f.read("client_busy_pct", &GpuSensors::clientBusyPct);
  f.read("render_util_pct", &GpuSensors::renderUtilPct);
  f.read("copy_util_pct", &GpuSensors::copyUtilPct);
  f.read("media_enhancement_util_pct", &GpuSensors::mediaEnhancementUtilPct);
  f.read("three_d_util_pct", &GpuSensors::threeDUtilPct);
  f.read("eu_active_pct", &GpuSensors::euActivePct);
  f.read("eu_stall_pct", &GpuSensors::euStallPct);
  f.read("eu_idle_pct", &GpuSensors::euIdlePct);
  f.read("memory_read_mbps", &GpuSensors::memoryReadMBps);
  f.read("memory_write_mbps", &GpuSensors::memoryWriteMBps);
  f.read("memory_bandwidth_pct", &GpuSensors::memoryBandwidthPct);
  f.read("xe_link_rx_mbps", &GpuSensors::xeLinkRxMBps);
  f.read("xe_link_tx_mbps", &GpuSensors::xeLinkTxMBps);
  f.read("package_power_watts", &GpuSensors::packagePowerWatts);
  f.read("package_energy_mj", &GpuSensors::packageEnergyMilliJoules);
  f.read("power_burst_watts", &GpuSensors::powerBurstWatts);
  f.read("power_peak_watts", &GpuSensors::powerPeakWatts);
  f.read("power_max_limit_watts", &GpuSensors::powerMaxLimitWatts);
  f.read("vram_util_pct", &GpuSensors::vramPercent);
  f.read("vram_free_gib", &GpuSensors::vramFreeGiB);
  f.read("board_temp_c", &GpuSensors::boardTempC);
  f.read("regulator_temp_c", &GpuSensors::regulatorTempC);
  f.read("engine_util_pct", &GpuSensors::engineUtilPct);
  f.read("xe_link_mbps", &GpuSensors::xeLinkMBps);
  f.read("offline_memory_pages", &GpuSensors::offlineMemoryPages);
  f.read("ecc_enabled", &GpuSensors::eccEnabled);
  f.read("device_health", &GpuSensors::deviceHealth);
  f.read("ras_errors", &GpuSensors::rasErrors);
  f.read("throttle_reason", [](const GpuSensors& t) -> std::optional<std::string> {
    if (t.throttleReason.empty()) return {};
    return t.throttleReason;
});
  f.read("soc_clock_mhz", &GpuSensors::socClockMHz);
  f.read("fabric_clock_mhz", &GpuSensors::fabricClockMHz);
  f.read("dclk_mhz", &GpuSensors::dclkMHz);
  f.read("soc_voltage_mv", &GpuSensors::socVoltageMv);
  f.read("mem_voltage_mv", &GpuSensors::memVoltageMv);
  f.read("vr_gfx_temp_c", &GpuSensors::vrGfxTempC);
  f.read("vr_soc_temp_c", &GpuSensors::vrSocTempC);
  f.read("vr_mem_temp_c", &GpuSensors::vrMemTempC);
  f.read("visible_vram_used_gib", &GpuSensors::visibleVramUsedGiB);
  f.read("visible_vram_total_gib", &GpuSensors::visibleVramTotalGiB);
  f.read("sample_cycles", &GpuSensors::sampleCycles);
  f.read("prochot_cycles", &GpuSensors::prochotCycles);
  f.read("ppt_cycles", &GpuSensors::pptCycles);
  f.read("socket_thermal_cycles", &GpuSensors::socketThermalCycles);
  f.read("vr_thermal_cycles", &GpuSensors::vrThermalCycles);
  f.read("hbm_thermal_cycles", &GpuSensors::hbmThermalCycles);
  f.read("gtt_used_gib", &GpuSensors::gttUsedGiB);
  f.read("gtt_total_gib", &GpuSensors::gttTotalGiB);
  f.read("ecc_correctable", &GpuSensors::eccCorrectable);
  f.read("ecc_uncorrectable", &GpuSensors::eccUncorrectable);
  f.read("ecc_deferred", &GpuSensors::eccDeferred);
  f.read("pcie_rx_mbps", &GpuSensors::pcieRxMBps);
  f.read("pcie_tx_mbps", &GpuSensors::pcieTxMBps);
  f.read("pcie_load_pct", &pcieLoadPct);
  f.read("pcie_load_estimated", &estimatedPcieLoad);
  f.read("pcie_permission_denied", &GpuSensors::pciePermissionDenied);
  f.read("pcie_link_note", &GpuSensors::pcieLinkNote);
  f.read("pcie_estimated", &GpuSensors::pcieEstimated);
  f.read("pcie_capacity_gbps", &GpuSensors::pcieCapacityGBps);
  f.read("pcie_total_gbps", &GpuSensors::pcieTotalGBps);
  f.read("pcie_status", &GpuSensors::pcieStatus);
}

template<class Fields>
void describe(Fields& f, std::type_identity<LinuxGpuTelemetry>) {
  f.read("util_pct", &LinuxGpuTelemetry::utilPct);
  f.read("vram_used_gib", &LinuxGpuTelemetry::vramUsedGiB);
  f.read("vram_total_gib", &LinuxGpuTelemetry::vramTotalGiB);
  f.read("watts", &LinuxGpuTelemetry::watts);
  f.read("temp_c", &LinuxGpuTelemetry::tempC);
  f.read("name", &LinuxGpuTelemetry::name);
  f.write("pstate", &LinuxGpuTelemetry::pstate);
  f.write("source", &LinuxGpuTelemetry::source);
}

template<class Fields>
void describe(Fields& f, std::type_identity<LinuxGpuDevice>) {
  f.write("index", &LinuxGpuDevice::index);
  f.read("name", &LinuxGpuDevice::name);
  f.write("drm_card", &LinuxGpuDevice::drmCard);
  f.write("sysfs_device_path", &LinuxGpuDevice::sysfsDevicePath);
  f.write("pci_slot_name", &LinuxGpuDevice::pciSlotName);
  f.write("vendor", &LinuxGpuDevice::vendor);
  f.write("driver", &LinuxGpuDevice::driver);
}

template<class Fields>
void describe(Fields& f, std::type_identity<GpuTelemetry>) {
  f.write("index", &GpuTelemetry::index);
  f.write("name", &GpuTelemetry::name);
  f.write("vendor", &GpuTelemetry::vendor);
  f.read("pci_slot_name", &GpuTelemetry::pciSlotName);
  f.read("sm_active_pct", &GpuTelemetry::smActivePct);
  f.read("engine_source", &GpuTelemetry::engineSource);
  f.read("util_pct", &GpuTelemetry::utilPct);
  f.read("vram_used_gib", &GpuTelemetry::vramUsedGiB);
  f.read("vram_total_gib", &GpuTelemetry::vramTotalGiB);
  f.read("power_watts", &GpuTelemetry::powerWatts);
  f.read("temp_c", &GpuTelemetry::tempC);
  f.write("pstate", &GpuTelemetry::pstate);
  f.write("source", &GpuTelemetry::source);
}

template<class Fields>
void describe(Fields& f, std::type_identity<HardwareInfo>) {
  f.write("os_pretty", &HardwareInfo::osPretty);
  f.write("kernel_version", &HardwareInfo::kernelVersion);
  f.write("cpu_name", &HardwareInfo::cpuName);
  f.write("cpu_physical_cores", &HardwareInfo::cpuPhysicalCores);
  f.write("cpu_logical_cores", &HardwareInfo::cpuLogicalCores);
  f.write("cpu_cache_l1", &HardwareInfo::cpuCacheL1);
  f.write("cpu_cache_l2", &HardwareInfo::cpuCacheL2);
  f.write("cpu_cache_l3", &HardwareInfo::cpuCacheL3);
  f.write("cpu_instructions", &HardwareInfo::cpuInstructions);
  f.write("ram_summary", &HardwareInfo::ramSummary);
  f.write("gpu_name", &HardwareInfo::gpuName);
  f.write("gpu_driver", &HardwareInfo::gpuDriver);
  f.write("per_gpu_lines", &HardwareInfo::perGpuLines);
  f.write("per_nic_lines", &HardwareInfo::perNicLines);
  f.write("per_disk_lines", &HardwareInfo::perDiskLines);
  f.write("per_npu_lines", &HardwareInfo::perNpuLines);
  f.write("vram_summary", &HardwareInfo::vramSummary);
  f.write("cuda_version", &HardwareInfo::cudaVersion);
  f.write("nvml_version", &HardwareInfo::nvmlVersion);
  f.write("rocm_version", &HardwareInfo::rocmVersion);
  f.write("opencl_version", &HardwareInfo::openclVersion);
  f.write("vulkan_version", &HardwareInfo::vulkanVersion);
  f.write("npu_summary", &HardwareInfo::npuSummary);
}

template<class Fields>
void describe(Fields& f, std::type_identity<InferenceTelemetry>) {
  f.read("engine", &InferenceTelemetry::engine);
  f.read("source", &InferenceTelemetry::source);
  f.read("generation_tps", &InferenceTelemetry::generation);
  f.read("prompt_tps", &InferenceTelemetry::prompt);
  f.read("last_generation_tps", &InferenceTelemetry::lastGeneration);
  f.read("last_prompt_tps", &InferenceTelemetry::lastPrompt);
  f.read("active", &InferenceTelemetry::active);
  f.read("queued", &InferenceTelemetry::queued);
  f.read("kv_pct", &InferenceTelemetry::kvPct);
  f.read("ttft_ms", &InferenceTelemetry::ttftMs);
  f.read("context_used", &InferenceTelemetry::contextUsed);
  f.read("context_size", &InferenceTelemetry::contextSize);
  f.read("kv_max_tokens", &InferenceTelemetry::kvMaxTokens);
  f.read("kv_max_gib", &InferenceTelemetry::kvMaxGiB);
  f.read("kv_type", &InferenceTelemetry::kvType);
  f.read("prefix_hit_pct", &InferenceTelemetry::prefixHitPct);
  f.read("draft_accepted_pct", &InferenceTelemetry::draftAcceptedPct);
  f.read("preemptions", &InferenceTelemetry::preemptions);
  f.read("requests", &InferenceTelemetry::requests);
  f.read("prompt_tokens", &InferenceTelemetry::promptTokens);
  f.read("output_tokens", &InferenceTelemetry::outputTokens);
  f.read("mean_first_ms", &InferenceTelemetry::meanFirstMs);
  f.read("mean_token_ms", &InferenceTelemetry::meanTokenMs);
  f.read("mean_queue_ms", &InferenceTelemetry::meanQueueMs);
  f.read("mean_request_ms", &InferenceTelemetry::meanRequestMs);
}

template<class Fields>
void describe(Fields& f, std::type_identity<ProcessGpuUsage>) {
  f.read("index", &ProcessGpuUsage::index);
  f.read("util_pct", &ProcessGpuUsage::utilPct);
  f.read("vram_used_gib", &ProcessGpuUsage::vramUsedGiB);
  f.read("gtt_used_gib", &ProcessGpuUsage::gttUsedGiB);
}

}  // namespace aiz::sdk
