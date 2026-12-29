// SPDX-License-Identifier: MIT
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "record_fields.h"
#include <aiz/sdk/sampling.h>

namespace py = pybind11;

namespace {

// Device discovery and metadata probes can wait on the driver during construction.
template <class Session>
std::unique_ptr<Session> makeSession() {
    py::gil_scoped_release release;
    return std::make_unique<Session>();
}

using aiz::GpuSampler;
using aiz::InferenceSampler;
using aiz::ProcessGpuUsage;
using ProcessInfo = aiz::UserProcess;
using ProcessSampler = aiz::UserProcessSampler;

// Linux process names and arguments can contain arbitrary filesystem bytes.
py::str processText(const std::string& text) {
    auto* value = PyUnicode_DecodeFSDefaultAndSize(text.data(), text.size());
    if (!value) throw py::error_already_set();
    return py::reinterpret_steal<py::str>(value);
}

}  // namespace

void bindSamplers(py::module_& m) {
    m.def("sample_cpu_temperatures", &aiz::sampleCpuTemperatures,
          py::call_guard<py::gil_scoped_release>(), "Return available CPU package temperatures in degrees Celsius.");

    py::class_<GpuSampler>(m, "GpuSampler", "One GPU inventory and a persistent reader per sampling session.")
        .def(py::init(&makeSession<GpuSampler>))
        .def("sample", &GpuSampler::sample, py::call_guard<py::gil_scoped_release>(),
             "Read all GPUs in unified index order. Delta counters may need a second poll.");

    using aiz::InferenceTelemetry;
    auto clsInferenceTelemetry = py::class_<InferenceTelemetry>(m, "InferenceTelemetry");
    bindFields(clsInferenceTelemetry);

    py::class_<InferenceSampler>(m, "InferenceSampler")
        .def(py::init<>())
        .def("sample", &InferenceSampler::sample, py::arg("metrics") = "", py::kw_only(),
             py::arg("slots") = "", py::arg("timestamp") = py::none(),
             "Parse metrics and/or llama.cpp slots from one server. Replay timestamps must strictly increase.");

    auto clsProcessGpuUsage = py::class_<ProcessGpuUsage>(m, "ProcessGpuUsage");
    bindFields(clsProcessGpuUsage);

    py::class_<ProcessInfo>(m, "ProcessInfo")
        .def_property_readonly("pid", [](const ProcessInfo& p) { return p.cpu.pid; })
        .def_property_readonly("name", [](const ProcessInfo& p) { return processText(p.cpu.name); })
        .def_property_readonly("cmdline", [](const ProcessInfo& p) { return processText(p.cpu.cmdline); })
        .def_property_readonly("cpu_pct", [](const ProcessInfo& p) { return p.cpu.cpuPct; })
        .def_property_readonly("ram_bytes", [](const ProcessInfo& p) { return p.cpu.ramBytes; })
        .def_readonly("gpus", &ProcessInfo::gpus);

    py::class_<ProcessSampler>(m, "ProcessSampler")
        .def(py::init(&makeSession<ProcessSampler>))
        .def("sample", &ProcessSampler::sample, py::arg("limit") = py::none(),
             py::call_guard<py::gil_scoped_release>(),
             "Read the current user's processes in descending CPU order, with per-GPU usage.");
}
