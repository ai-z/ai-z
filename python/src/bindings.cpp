// SPDX-License-Identifier: MIT
// Python bindings for AI-Z metrics library

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

// pybind11 moved/removed optional caster headers across major versions.
// Prefer the newer location when available.
#if defined(__has_include)
    #if __has_include(<pybind11/stl/optional.h>)
        #include <pybind11/stl/optional.h>
    #elif __has_include(<pybind11/optional.h>)
        #include <pybind11/optional.h>
    #endif
#else
    #include <pybind11/optional.h>
#endif

#include <aiz/metrics/collectors.h>
#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/ram_usage.h>
#include <aiz/metrics/disk_bandwidth.h>
#include <aiz/metrics/network_bandwidth.h>
#include <aiz/metrics/nvidia_nvml.h>
#include <aiz/metrics/linux_gpu_sysfs.h>
#include <aiz/metrics/amd_rocm_smi.h>
#include <aiz/metrics/gpu_sampler.h>
#include <aiz/metrics/telemetry.h>
#include <aiz/hw/hardware_info.h>

namespace py = pybind11;

void bindSamplers(py::module_& m);

// Thread-local collectors for stateful sampling
thread_local aiz::CpuUsageCollector tl_cpuCollector;
thread_local aiz::CpuCoreUsageCollector tl_coresCollector;
thread_local aiz::CpuMaxCoreUsageCollector tl_cpuMaxCoreCollector;
thread_local std::unique_ptr<aiz::DiskBandwidthCollector> tl_diskReadCollector;
thread_local std::unique_ptr<aiz::DiskBandwidthCollector> tl_diskWriteCollector;
thread_local std::unique_ptr<aiz::NetworkBandwidthCollector> tl_netRxCollector;
thread_local std::unique_ptr<aiz::NetworkBandwidthCollector> tl_netTxCollector;

PYBIND11_MODULE(_aiz_core, m) {
    m.doc() = "AI-Z hardware metrics library - Python bindings";

    // --- Sample struct ---
    py::class_<aiz::Sample>(m, "Sample")
        .def(py::init<>())
        .def_readwrite("value", &aiz::Sample::value)
        .def_readwrite("unit", &aiz::Sample::unit)
        .def_readwrite("label", &aiz::Sample::label)
        .def("__repr__", [](const aiz::Sample& s) {
            return "<Sample value=" + std::to_string(s.value) + " unit='" + s.unit + "'>";
        });

    // --- RamUsage struct ---
    py::class_<aiz::RamUsage>(m, "RamUsage")
        .def(py::init<>())
        .def_readwrite("used_gib", &aiz::RamUsage::usedGiB)
        .def_readwrite("total_gib", &aiz::RamUsage::totalGiB)
        .def_readwrite("used_pct", &aiz::RamUsage::usedPct)
        .def("__repr__", [](const aiz::RamUsage& r) {
            return "<RamUsage used=" + std::to_string(r.usedGiB) + " GiB / " +
                   std::to_string(r.totalGiB) + " GiB (" + std::to_string(r.usedPct) + "%)>";
        });

    py::class_<aiz::GpuDeviceCounters>(m, "GpuDeviceCounters")
        .def_readonly("jpeg_util_pct", &aiz::GpuDeviceCounters::jpegUtilPct)
        .def_readonly("ofa_util_pct", &aiz::GpuDeviceCounters::ofaUtilPct)
        .def_readonly("video_clock_mhz", &aiz::GpuDeviceCounters::videoClockMHz)
        .def_readonly("fan_pct", &aiz::GpuDeviceCounters::fanPct)
        .def_readonly("fan_rpm", &aiz::GpuDeviceCounters::fanRpm)
        .def_readonly("power_limit_watts", &aiz::GpuDeviceCounters::powerLimitWatts)
        .def_readonly("power_average_watts", &aiz::GpuDeviceCounters::powerAverageWatts)
        .def_readonly("power_instant_watts", &aiz::GpuDeviceCounters::powerInstantWatts)
        .def_readonly("energy_mj", &aiz::GpuDeviceCounters::energyMilliJoules)
        .def_readonly("throttled", &aiz::GpuDeviceCounters::throttled)
        .def_readonly("power_cap_ns", &aiz::GpuDeviceCounters::powerCapNs)
        .def_readonly("thermal_throttle_ns", &aiz::GpuDeviceCounters::thermalThrottleNs)
        .def_readonly("sw_thermal_slowdown_ns", &aiz::GpuDeviceCounters::swThermalSlowdownNs)
        .def_readonly("hw_thermal_slowdown_ns", &aiz::GpuDeviceCounters::hwThermalSlowdownNs)
        .def_readonly("hw_power_brake_ns", &aiz::GpuDeviceCounters::hwPowerBrakeNs)
        .def_readonly("pcie_link_gen", &aiz::GpuDeviceCounters::pcieLinkGen)
        .def_readonly("pcie_link_width", &aiz::GpuDeviceCounters::pcieLinkWidth)
        .def_readonly("pcie_replay_count", &aiz::GpuDeviceCounters::pcieReplayCount)
        .def_readonly("bar1_used_bytes", &aiz::GpuDeviceCounters::bar1UsedBytes)
        .def_readonly("bar1_total_bytes", &aiz::GpuDeviceCounters::bar1TotalBytes);

    // --- NvmlTelemetry struct ---
    py::class_<aiz::NvmlTelemetry, aiz::GpuDeviceCounters>(m, "NvmlTelemetry")
        .def(py::init<>())
        .def_readwrite("gpu_util_pct", &aiz::NvmlTelemetry::gpuUtilPct)
        .def_readwrite("mem_util_pct", &aiz::NvmlTelemetry::memUtilPct)
        .def_readwrite("mem_used_gib", &aiz::NvmlTelemetry::memUsedGiB)
        .def_readwrite("mem_total_gib", &aiz::NvmlTelemetry::memTotalGiB)
        .def_readwrite("power_watts", &aiz::NvmlTelemetry::powerWatts)
        .def_readwrite("temp_c", &aiz::NvmlTelemetry::tempC)
        .def_readwrite("pstate", &aiz::NvmlTelemetry::pstate)
        .def_readwrite("encoder_util_pct", &aiz::NvmlTelemetry::encoderUtilPct)
        .def_readwrite("decoder_util_pct", &aiz::NvmlTelemetry::decoderUtilPct)
        .def_readwrite("gpu_clock_mhz", &aiz::NvmlTelemetry::gpuClockMHz)
        .def_readwrite("mem_clock_mhz", &aiz::NvmlTelemetry::memClockMHz)
        .def_property_readonly("compute_capability", [](const aiz::NvmlTelemetry& t)
                                  -> std::optional<std::pair<unsigned, unsigned>> {
            if (!t.smMajor) return {};
            return std::pair{t.smMajor, t.smMinor};
        })
        .def_property_readonly("multiprocessor_count", [](const aiz::NvmlTelemetry& t) -> std::optional<unsigned> {
            if (!t.multiprocessorCount) return {};
            return t.multiprocessorCount;
        })
        .def_property_readonly("mem_transfer_rate_mts", [](const aiz::NvmlTelemetry& t) -> std::optional<unsigned> {
            if (!t.memTransferRateMHz) return {};
            return t.memTransferRateMHz;
        })
        .def_property_readonly("mem_bus_width_bits", [](const aiz::NvmlTelemetry& t) -> std::optional<unsigned> {
            if (!t.memBusWidthBits) return {};
            return t.memBusWidthBits;
        })
        .def_property_readonly("max_mem_bandwidth_gbps", [](const aiz::NvmlTelemetry& t) -> std::optional<double> {
            if (!t.maxMemBandwidthGBps) return {};
            return t.maxMemBandwidthGBps;
        })
        .def_property_readonly("max_power_limit_watts", [](const aiz::NvmlTelemetry& t) -> std::optional<double> {
            if (!t.maxPowerLimitWatts) return {};
            return t.maxPowerLimitWatts;
        })
        .def("__repr__", [](const aiz::NvmlTelemetry& t) {
            return "<NvmlTelemetry gpu=" + std::to_string(t.gpuUtilPct) + "% mem=" +
                   std::to_string(t.memUsedGiB) + "/" + std::to_string(t.memTotalGiB) +
                   " GiB temp=" + std::to_string(t.tempC) + "C>";
        });

    py::class_<aiz::GpuSensors, aiz::GpuDeviceCounters>(m, "GpuSensors")
        .def_property_readonly("gpu_clock_mhz", [](const aiz::GpuSensors& t) { return t.gpuClockMHz; })
        .def_property_readonly("mem_clock_mhz", [](const aiz::GpuSensors& t) { return t.memClockMHz; })
        .def_property_readonly("memory_activity_pct", [](const aiz::GpuSensors& t) { return t.memActivityPct; })
        .def_property_readonly("hotspot_c", [](const aiz::GpuSensors& t) { return t.hotspotC; })
        .def_property_readonly("memory_temp_c", [](const aiz::GpuSensors& t) { return t.memoryTempC; })
        .def_property_readonly("voltage_mv", [](const aiz::GpuSensors& t) { return t.voltageMv; })
        .def_property_readonly("video_activity_pct", [](const aiz::GpuSensors& t) { return t.videoActivityPct; })
        .def_property_readonly("encoder_util_pct", [](const aiz::GpuSensors& t) { return t.encoderUtilPct; })
        .def_property_readonly("decoder_util_pct", [](const aiz::GpuSensors& t) { return t.decoderUtilPct; })
        .def_readonly("compute_util_pct", &aiz::GpuSensors::computeUtilPct)
        .def_readonly("client_busy_pct", &aiz::GpuSensors::clientBusyPct)
        .def_readonly("render_util_pct", &aiz::GpuSensors::renderUtilPct)
        .def_readonly("copy_util_pct", &aiz::GpuSensors::copyUtilPct)
        .def_readonly("media_enhancement_util_pct", &aiz::GpuSensors::mediaEnhancementUtilPct)
        .def_readonly("three_d_util_pct", &aiz::GpuSensors::threeDUtilPct)
        .def_readonly("eu_active_pct", &aiz::GpuSensors::euActivePct)
        .def_readonly("eu_stall_pct", &aiz::GpuSensors::euStallPct)
        .def_readonly("eu_idle_pct", &aiz::GpuSensors::euIdlePct)
        .def_readonly("memory_read_mbps", &aiz::GpuSensors::memoryReadMBps)
        .def_readonly("memory_write_mbps", &aiz::GpuSensors::memoryWriteMBps)
        .def_readonly("memory_bandwidth_pct", &aiz::GpuSensors::memoryBandwidthPct)
        .def_readonly("xe_link_rx_mbps", &aiz::GpuSensors::xeLinkRxMBps)
        .def_readonly("xe_link_tx_mbps", &aiz::GpuSensors::xeLinkTxMBps)
        .def_readonly("package_power_watts", &aiz::GpuSensors::packagePowerWatts)
        .def_readonly("package_energy_mj", &aiz::GpuSensors::packageEnergyMilliJoules)
        .def_readonly("power_burst_watts", &aiz::GpuSensors::powerBurstWatts)
        .def_readonly("power_peak_watts", &aiz::GpuSensors::powerPeakWatts)
        .def_readonly("power_max_limit_watts", &aiz::GpuSensors::powerMaxLimitWatts)
        .def_property_readonly("vram_util_pct", &aiz::GpuSensors::vramPercent)
        .def_property_readonly("vram_free_gib", &aiz::GpuSensors::vramFreeGiB)
        .def_readonly("board_temp_c", &aiz::GpuSensors::boardTempC)
        .def_readonly("regulator_temp_c", &aiz::GpuSensors::regulatorTempC)
        .def_readonly("engine_util_pct", &aiz::GpuSensors::engineUtilPct)
        .def_readonly("xe_link_mbps", &aiz::GpuSensors::xeLinkMBps)
        .def_readonly("offline_memory_pages", &aiz::GpuSensors::offlineMemoryPages)
        .def_readonly("ecc_enabled", &aiz::GpuSensors::eccEnabled)
        .def_readonly("device_health", &aiz::GpuSensors::deviceHealth)
        .def_readonly("ras_errors", &aiz::GpuSensors::rasErrors)
        .def_property_readonly("throttle_reason", [](const aiz::GpuSensors& t) -> std::optional<std::string> {
            if (t.throttleReason.empty()) return {};
            return t.throttleReason;
        })
        .def_readonly("soc_clock_mhz", &aiz::GpuSensors::socClockMHz)
        .def_readonly("fabric_clock_mhz", &aiz::GpuSensors::fabricClockMHz)
        .def_readonly("dclk_mhz", &aiz::GpuSensors::dclkMHz)
        .def_readonly("soc_voltage_mv", &aiz::GpuSensors::socVoltageMv)
        .def_readonly("mem_voltage_mv", &aiz::GpuSensors::memVoltageMv)
        .def_readonly("vr_gfx_temp_c", &aiz::GpuSensors::vrGfxTempC)
        .def_readonly("vr_soc_temp_c", &aiz::GpuSensors::vrSocTempC)
        .def_readonly("vr_mem_temp_c", &aiz::GpuSensors::vrMemTempC)
        .def_readonly("visible_vram_used_gib", &aiz::GpuSensors::visibleVramUsedGiB)
        .def_readonly("visible_vram_total_gib", &aiz::GpuSensors::visibleVramTotalGiB)
        .def_readonly("sample_cycles", &aiz::GpuSensors::sampleCycles)
        .def_readonly("prochot_cycles", &aiz::GpuSensors::prochotCycles)
        .def_readonly("ppt_cycles", &aiz::GpuSensors::pptCycles)
        .def_readonly("socket_thermal_cycles", &aiz::GpuSensors::socketThermalCycles)
        .def_readonly("vr_thermal_cycles", &aiz::GpuSensors::vrThermalCycles)
        .def_readonly("hbm_thermal_cycles", &aiz::GpuSensors::hbmThermalCycles)
        .def_property_readonly("gtt_used_gib", [](const aiz::GpuSensors& t) { return t.gttUsedGiB; })
        .def_property_readonly("gtt_total_gib", [](const aiz::GpuSensors& t) { return t.gttTotalGiB; })
        .def_property_readonly("ecc_correctable", [](const aiz::GpuSensors& t) { return t.eccCorrectable; })
        .def_property_readonly("ecc_uncorrectable", [](const aiz::GpuSensors& t) { return t.eccUncorrectable; })
        .def_property_readonly("ecc_deferred", [](const aiz::GpuSensors& t) { return t.eccDeferred; })
        .def_property_readonly("pcie_rx_mbps", [](const aiz::GpuSensors& t) { return t.pcieRxMBps; })
        .def_property_readonly("pcie_tx_mbps", [](const aiz::GpuSensors& t) { return t.pcieTxMBps; })
        .def_property_readonly("pcie_load_pct", &aiz::pcieLoadPct)
        .def_property_readonly("pcie_load_estimated", &aiz::estimatedPcieLoad)
        .def_readonly("pcie_permission_denied", &aiz::GpuSensors::pciePermissionDenied)
        .def_readonly("pcie_link_note", &aiz::GpuSensors::pcieLinkNote)
        .def_property_readonly("pcie_estimated", [](const aiz::GpuSensors& t) { return t.pcieEstimated; })
        .def_property_readonly("pcie_capacity_gbps", [](const aiz::GpuSensors& t) { return t.pcieCapacityGBps(); })
        .def_property_readonly("pcie_total_gbps", [](const aiz::GpuSensors& t) { return t.pcieTotalGBps(); })
        .def_property_readonly("pcie_status", [](const aiz::GpuSensors& t) { return t.pcieStatus(); });

    // --- LinuxGpuTelemetry struct ---
    py::class_<aiz::LinuxGpuTelemetry, aiz::GpuSensors>(m, "LinuxGpuTelemetry")
        .def(py::init<>())
        .def_property_readonly("util_pct", [](const aiz::LinuxGpuTelemetry& t) {
            return t.utilPct;
        })
        .def_property_readonly("vram_used_gib", [](const aiz::LinuxGpuTelemetry& t) {
            return t.vramUsedGiB;
        })
        .def_property_readonly("vram_total_gib", [](const aiz::LinuxGpuTelemetry& t) {
            return t.vramTotalGiB;
        })
        .def_property_readonly("watts", [](const aiz::LinuxGpuTelemetry& t) {
            return t.watts;
        })
        .def_property_readonly("temp_c", [](const aiz::LinuxGpuTelemetry& t) {
            return t.tempC;
        })
        .def_readonly("name", &aiz::LinuxGpuTelemetry::name)
        .def_readwrite("pstate", &aiz::LinuxGpuTelemetry::pstate)
        .def_readwrite("source", &aiz::LinuxGpuTelemetry::source)
        .def("__repr__", [](const aiz::LinuxGpuTelemetry& t) {
            std::string s = "<LinuxGpuTelemetry";
            if (t.utilPct) s += " util=" + std::to_string(*t.utilPct) + "%";
            if (t.vramUsedGiB && t.vramTotalGiB)
                s += " vram=" + std::to_string(*t.vramUsedGiB) + "/" + std::to_string(*t.vramTotalGiB) + " GiB";
            if (t.tempC) s += " temp=" + std::to_string(*t.tempC) + "C";
            s += " source='" + t.source + "'>";
            return s;
        });

    // --- GpuVendor enum ---
    py::enum_<aiz::GpuVendor>(m, "GpuVendor")
        .value("Unknown", aiz::GpuVendor::Unknown)
        .value("Nvidia", aiz::GpuVendor::Nvidia)
        .value("Amd", aiz::GpuVendor::Amd)
        .value("Intel", aiz::GpuVendor::Intel)
        .export_values();

    // --- LinuxGpuDevice struct ---
    py::class_<aiz::LinuxGpuDevice>(m, "LinuxGpuDevice")
        .def(py::init<>())
        .def_readwrite("index", &aiz::LinuxGpuDevice::index)
        .def_readonly("name", &aiz::LinuxGpuDevice::name)
        .def_readwrite("drm_card", &aiz::LinuxGpuDevice::drmCard)
        .def_readwrite("sysfs_device_path", &aiz::LinuxGpuDevice::sysfsDevicePath)
        .def_readwrite("pci_slot_name", &aiz::LinuxGpuDevice::pciSlotName)
        .def_readwrite("vendor", &aiz::LinuxGpuDevice::vendor)
        .def_readwrite("driver", &aiz::LinuxGpuDevice::driver)
        .def("__repr__", [](const aiz::LinuxGpuDevice& d) {
            return "<LinuxGpuDevice index=" + std::to_string(d.index) +
                   " card='" + d.drmCard + "' driver='" + d.driver + "'>";
        });

    // --- GpuTelemetry (unified) struct ---
    py::class_<aiz::GpuTelemetry, aiz::GpuSensors>(m, "GpuTelemetry")
        .def(py::init<>())
        .def_readwrite("index", &aiz::GpuTelemetry::index)
        .def_readwrite("name", &aiz::GpuTelemetry::name)
        .def_readwrite("vendor", &aiz::GpuTelemetry::vendor)
        .def_readonly("pci_slot_name", &aiz::GpuTelemetry::pciSlotName)
        .def_readonly("sm_active_pct", &aiz::GpuTelemetry::smActivePct)
        .def_property_readonly("engine_source", [](const aiz::GpuTelemetry& t) -> std::optional<std::string> {
            if (t.engineUtilPct.empty()) return {};
            return t.source.ends_with("+fdinfo") ? "clients" : "device";
        })
        .def_property_readonly("util_pct", [](const aiz::GpuTelemetry& t) { return t.utilPct; })
        .def_property_readonly("vram_used_gib", [](const aiz::GpuTelemetry& t) { return t.vramUsedGiB; })
        .def_property_readonly("vram_total_gib", [](const aiz::GpuTelemetry& t) { return t.vramTotalGiB; })
        .def_property_readonly("power_watts", [](const aiz::GpuTelemetry& t) { return t.powerWatts; })
        .def_property_readonly("temp_c", [](const aiz::GpuTelemetry& t) { return t.tempC; })
        .def_readwrite("pstate", &aiz::GpuTelemetry::pstate)
        .def_readwrite("source", &aiz::GpuTelemetry::source)
        .def("__repr__", [](const aiz::GpuTelemetry& t) {
            std::string s = "<GpuTelemetry index=" + std::to_string(t.index) + " name='" + t.name + "'";
            if (t.utilPct) s += " util=" + std::to_string(*t.utilPct) + "%";
            if (t.vramUsedGiB && t.vramTotalGiB)
                s += " vram=" + std::to_string(*t.vramUsedGiB) + "/" + std::to_string(*t.vramTotalGiB) + " GiB";
            if (t.tempC) s += " temp=" + std::to_string(*t.tempC) + "C";
            s += ">";
            return s;
        });

    // --- HardwareInfo struct ---
    py::class_<aiz::HardwareInfo>(m, "HardwareInfo")
        .def(py::init<>())
        .def_readwrite("os_pretty", &aiz::HardwareInfo::osPretty)
        .def_readwrite("kernel_version", &aiz::HardwareInfo::kernelVersion)
        .def_readwrite("cpu_name", &aiz::HardwareInfo::cpuName)
        .def_readwrite("cpu_physical_cores", &aiz::HardwareInfo::cpuPhysicalCores)
        .def_readwrite("cpu_logical_cores", &aiz::HardwareInfo::cpuLogicalCores)
        .def_readwrite("cpu_cache_l1", &aiz::HardwareInfo::cpuCacheL1)
        .def_readwrite("cpu_cache_l2", &aiz::HardwareInfo::cpuCacheL2)
        .def_readwrite("cpu_cache_l3", &aiz::HardwareInfo::cpuCacheL3)
        .def_readwrite("cpu_instructions", &aiz::HardwareInfo::cpuInstructions)
        .def_readwrite("ram_summary", &aiz::HardwareInfo::ramSummary)
        .def_readwrite("gpu_name", &aiz::HardwareInfo::gpuName)
        .def_readwrite("gpu_driver", &aiz::HardwareInfo::gpuDriver)
        .def_readwrite("per_gpu_lines", &aiz::HardwareInfo::perGpuLines)
        .def_readwrite("per_nic_lines", &aiz::HardwareInfo::perNicLines)
        .def_readwrite("per_disk_lines", &aiz::HardwareInfo::perDiskLines)
        .def_readwrite("per_npu_lines", &aiz::HardwareInfo::perNpuLines)
        .def_readwrite("vram_summary", &aiz::HardwareInfo::vramSummary)
        .def_readwrite("cuda_version", &aiz::HardwareInfo::cudaVersion)
        .def_readwrite("nvml_version", &aiz::HardwareInfo::nvmlVersion)
        .def_readwrite("rocm_version", &aiz::HardwareInfo::rocmVersion)
        .def_readwrite("opencl_version", &aiz::HardwareInfo::openclVersion)
        .def_readwrite("vulkan_version", &aiz::HardwareInfo::vulkanVersion)
        .def_readwrite("npu_summary", &aiz::HardwareInfo::npuSummary)
        .def("to_lines", &aiz::HardwareInfo::toLines)
        .def_static("probe", &aiz::HardwareInfo::probe)
        .def("__repr__", [](const aiz::HardwareInfo& h) {
            return "<HardwareInfo cpu='" + h.cpuName + "' gpu='" + h.gpuName + "'>";
        });

    // --- CPU sampling functions ---
    m.def("sample_cpu", []() -> std::optional<double> {
        auto s = tl_cpuCollector.sample();
        if (s) return s->value;
        return std::nullopt;
    }, "Sample CPU usage percentage (0-100). The first call establishes a baseline.");

    m.def("sample_cpu_max_core", []() -> std::optional<double> {
        auto s = tl_cpuMaxCoreCollector.sample();
        if (s) return s->value;
        return std::nullopt;
    }, "Sample maximum single-core CPU usage percentage (0-100).");

    m.def("sample_cpu_cores", [] {
        py::dict usage;
        for (const auto& core : tl_coresCollector.sample())
            usage[py::int_(core.index)] = py::cast(core.busyPct);
        return usage;
    }, "Return logical CPU indices mapped to busy percentages or None during warm-up.");

    // --- RAM sampling function ---
    m.def("sample_ram", &aiz::readRamUsage,
        "Sample RAM usage. Returns RamUsage with used_gib, total_gib, used_pct.");

    // --- Disk bandwidth sampling ---
    m.def("sample_disk_read", []() -> std::optional<double> {
        if (!tl_diskReadCollector) {
            tl_diskReadCollector = std::make_unique<aiz::DiskBandwidthCollector>(
                aiz::DiskBandwidthMode::Read);
        }
        auto s = tl_diskReadCollector->sample();
        if (s) return s->value;
        return std::nullopt;
    }, "Sample disk read bandwidth in MB/s.");

    m.def("sample_disk_write", []() -> std::optional<double> {
        if (!tl_diskWriteCollector) {
            tl_diskWriteCollector = std::make_unique<aiz::DiskBandwidthCollector>(
                aiz::DiskBandwidthMode::Write);
        }
        auto s = tl_diskWriteCollector->sample();
        if (s) return s->value;
        return std::nullopt;
    }, "Sample disk write bandwidth in MB/s.");

    // --- Network bandwidth sampling ---
    m.def("sample_network_rx", []() -> std::optional<double> {
        if (!tl_netRxCollector) {
            tl_netRxCollector = std::make_unique<aiz::NetworkBandwidthCollector>(
                aiz::NetworkBandwidthMode::Rx);
        }
        auto s = tl_netRxCollector->sample();
        if (s) return s->value;
        return std::nullopt;
    }, "Sample network receive bandwidth in MB/s.");

    m.def("sample_network_tx", []() -> std::optional<double> {
        if (!tl_netTxCollector) {
            tl_netTxCollector = std::make_unique<aiz::NetworkBandwidthCollector>(
                aiz::NetworkBandwidthMode::Tx);
        }
        auto s = tl_netTxCollector->sample();
        if (s) return s->value;
        return std::nullopt;
    }, "Sample network transmit bandwidth in MB/s.");

    // --- GPU enumeration and sampling ---
    m.def("gpu_count", &aiz::gpuCount, py::call_guard<py::gil_scoped_release>(),
        "Returns the number of detected GPUs (NVML + Linux sysfs).");

    m.def("enumerate_gpus", &aiz::enumerateLinuxGpus,
        "Enumerate all Linux GPUs via /sys/class/drm.");

    m.def("sample_gpu", &aiz::sampleGpuTelemetry,
        py::arg("index"), py::call_guard<py::gil_scoped_release>(),
        "Sample telemetry for GPU at given index. Returns GpuTelemetry or None.");

    m.def("sample_all_gpus", &aiz::sampleAllGpuTelemetry, py::call_guard<py::gil_scoped_release>(),
        "Sample telemetry for all detected GPUs. Returns list of GpuTelemetry.");

    // --- NVML-specific functions ---
    m.def("nvml_gpu_count", &aiz::nvmlGpuCount, py::call_guard<py::gil_scoped_release>(),
        "Returns the number of NVML-visible GPUs, or None if NVML unavailable.");

    m.def("nvml_read_telemetry", &aiz::readNvmlTelemetryForGpu,
        py::arg("index"), py::call_guard<py::gil_scoped_release>(),
        "Read NVML telemetry for specific GPU index.");

    m.def("nvml_read_gpu_name", &aiz::readNvmlGpuNameForGpu,
        py::arg("index"), py::call_guard<py::gil_scoped_release>(),
        "Read GPU name via NVML for specific GPU index.");

    // --- ROCm SMI functions ---
    m.def("rocm_gpu_count", &aiz::rocmSmiGpuCount, py::call_guard<py::gil_scoped_release>(),
        "Returns the number of ROCm SMI-visible GPUs, or None if unavailable.");

    bindSamplers(m);

    // --- Hardware info ---
    m.def("probe_hardware", &aiz::HardwareInfo::probe,
        "Probe system hardware and return HardwareInfo.");
}
