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

#include "record_fields.h"
#include <aiz/sdk/sampling.h>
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
void bindBenchmarks(py::module_& m);

PYBIND11_MODULE(_aiz_core, m) {
    m.doc() = "AI-Z hardware metrics library - Python bindings";

    // --- Sample struct ---
    auto clsSample = py::class_<aiz::Sample>(m, "Sample")
        .def(py::init<>())
        .def("__repr__", [](const aiz::Sample& s) {
            return "<Sample value=" + std::to_string(s.value) + " unit='" + s.unit + "'>";
        });
    bindFields(clsSample);

    // --- RamUsage struct ---
    auto clsRamUsage = py::class_<aiz::RamUsage>(m, "RamUsage")
        .def(py::init<>())
        .def("__repr__", [](const aiz::RamUsage& r) {
            return "<RamUsage used=" + std::to_string(r.usedGiB) + " GiB / " +
                   std::to_string(r.totalGiB) + " GiB (" + std::to_string(r.usedPct) + "%)>";
        });
    bindFields(clsRamUsage);

    auto clsGpuDeviceCounters = py::class_<aiz::GpuDeviceCounters>(m, "GpuDeviceCounters");
    bindFields(clsGpuDeviceCounters);

    // --- NvmlTelemetry struct ---
    auto clsNvmlTelemetry = py::class_<aiz::NvmlTelemetry, aiz::GpuDeviceCounters>(m, "NvmlTelemetry")
        .def(py::init<>())
        .def("__repr__", [](const aiz::NvmlTelemetry& t) {
            return "<NvmlTelemetry gpu=" + std::to_string(t.gpuUtilPct) + "% mem=" +
                   std::to_string(t.memUsedGiB) + "/" + std::to_string(t.memTotalGiB) +
                   " GiB temp=" + std::to_string(t.tempC) + "C>";
        });
    bindFields(clsNvmlTelemetry);

    auto clsGpuSensors = py::class_<aiz::GpuSensors, aiz::GpuDeviceCounters>(m, "GpuSensors");
    bindFields(clsGpuSensors);

    // --- LinuxGpuTelemetry struct ---
    auto clsLinuxGpuTelemetry = py::class_<aiz::LinuxGpuTelemetry, aiz::GpuSensors>(m, "LinuxGpuTelemetry")
        .def(py::init<>())
        .def("__repr__", [](const aiz::LinuxGpuTelemetry& t) {
            std::string s = "<LinuxGpuTelemetry";
            if (t.utilPct) s += " util=" + std::to_string(*t.utilPct) + "%";
            if (t.vramUsedGiB && t.vramTotalGiB)
                s += " vram=" + std::to_string(*t.vramUsedGiB) + "/" + std::to_string(*t.vramTotalGiB) + " GiB";
            if (t.tempC) s += " temp=" + std::to_string(*t.tempC) + "C";
            s += " source='" + t.source + "'>";
            return s;
        });
    bindFields(clsLinuxGpuTelemetry);

    // --- GpuVendor enum ---
    py::enum_<aiz::GpuVendor>(m, "GpuVendor")
        .value("Unknown", aiz::GpuVendor::Unknown)
        .value("Nvidia", aiz::GpuVendor::Nvidia)
        .value("Amd", aiz::GpuVendor::Amd)
        .value("Intel", aiz::GpuVendor::Intel)
        .export_values();

    // --- LinuxGpuDevice struct ---
    auto clsLinuxGpuDevice = py::class_<aiz::LinuxGpuDevice>(m, "LinuxGpuDevice")
        .def(py::init<>())
        .def("__repr__", [](const aiz::LinuxGpuDevice& d) {
            return "<LinuxGpuDevice index=" + std::to_string(d.index) +
                   " card='" + d.drmCard + "' driver='" + d.driver + "'>";
        });
    bindFields(clsLinuxGpuDevice);

    // --- GpuTelemetry (unified) struct ---
    auto clsGpuTelemetry = py::class_<aiz::GpuTelemetry, aiz::GpuSensors>(m, "GpuTelemetry")
        .def(py::init<>())
        .def("__repr__", [](const aiz::GpuTelemetry& t) {
            std::string s = "<GpuTelemetry index=" + std::to_string(t.index) + " name='" + t.name + "'";
            if (t.utilPct) s += " util=" + std::to_string(*t.utilPct) + "%";
            if (t.vramUsedGiB && t.vramTotalGiB)
                s += " vram=" + std::to_string(*t.vramUsedGiB) + "/" + std::to_string(*t.vramTotalGiB) + " GiB";
            if (t.tempC) s += " temp=" + std::to_string(*t.tempC) + "C";
            s += ">";
            return s;
        });
    bindFields(clsGpuTelemetry);

    // --- HardwareInfo struct ---
    auto clsHardwareInfo = py::class_<aiz::HardwareInfo>(m, "HardwareInfo")
        .def(py::init<>())
        .def("to_lines", &aiz::HardwareInfo::toLines)
        .def_static("probe", &aiz::HardwareInfo::probe)
        .def("__repr__", [](const aiz::HardwareInfo& h) {
            return "<HardwareInfo cpu='" + h.cpuName + "' gpu='" + h.gpuName + "'>";
        });
    bindFields(clsHardwareInfo);

    // --- CPU sampling functions ---
    m.def("sample_cpu", &aiz::sampleCpu, "Sample CPU usage percentage (0-100). The first call establishes a baseline.");

    m.def("sample_cpu_max_core", &aiz::sampleCpuMaxCore, "Sample maximum single-core CPU usage percentage (0-100).");

    m.def("sample_cpu_cores", [] {
        py::dict usage;
        for (const auto& core : aiz::sampleCpuCores())
            usage[py::int_(core.index)] = py::cast(core.busyPct);
        return usage;
    }, "Return logical CPU indices mapped to busy percentages or None during warm-up.");

    // --- RAM sampling function ---
    m.def("sample_ram", &aiz::readRamUsage,
        "Sample RAM usage. Returns RamUsage with used_gib, total_gib, used_pct.");

    // Independent calls retain their own baseline. Batch callers take one
    // snapshot of each kernel table for both directions.
    m.def("sample_disk_read", &aiz::sampleDiskRead,
          "Sample disk read bandwidth in MiB/s.");
    m.def("sample_disk_write", &aiz::sampleDiskWrite,
          "Sample disk write bandwidth in MiB/s.");
    m.def("sample_network_rx", &aiz::sampleNetworkRx,
          "Sample network receive bandwidth in MiB/s.");
    m.def("sample_network_tx", &aiz::sampleNetworkTx,
          "Sample network transmit bandwidth in MiB/s.");
    m.def("_sample_io", [] {
        const auto io = aiz::sampleIo();
        return py::make_tuple(io.diskReadMiBs, io.diskWriteMiBs, io.networkRxMiBs, io.networkTxMiBs);
    });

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
    bindBenchmarks(m);

    // --- Hardware info ---
    m.def("probe_hardware", &aiz::HardwareInfo::probe,
        "Probe system hardware and return HardwareInfo.");
}
