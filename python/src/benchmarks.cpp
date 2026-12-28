// SPDX-License-Identifier: MIT
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "aiz/bench/benchmark_metric.h"
#include "aiz/bench/benchmark_runner.h"
#include "aiz/bench/gpu_benchmarks.h"
#include "aiz/hw/cpu_identity.h"

#include <algorithm>
#include <ctime>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace py = pybind11;

namespace {

using namespace aiz;

// Stable Python keys, independent of translated labels and backend names.
constexpr std::pair<BenchMetric, const char*> metricKeys[] = {
    {BenchMetric::Pcie, "pcie"}, {BenchMetric::VramRead, "vram_read"},
    {BenchMetric::VramWrite, "vram_write"}, {BenchMetric::VramCopy, "vram_copy"},
    {BenchMetric::Fp16, "fp16"}, {BenchMetric::Fp32, "fp32"}, {BenchMetric::Fp64, "fp64"},
    {BenchMetric::Int8, "int8"}, {BenchMetric::Int4, "int4"},
    {BenchMetric::MatMul, "matmul"}, {BenchMetric::Memory, "memory"},
    {BenchMetric::GemmFp16, "gemm_fp16"}, {BenchMetric::GemmBf16, "gemm_bf16"},
    {BenchMetric::GemmInt8, "gemm_int8"},
};

const char* metricKey(BenchMetric metric) {
    for (const auto& [id, key] : metricKeys)
        if (id == metric) return key;
    throw std::logic_error("Missing Python benchmark metric key");
}

std::vector<bench::DevicePlan> selectTests(const std::string& device, std::optional<unsigned> gpu,
                                           const std::string& backend, const std::vector<std::string>& metrics) {
    for (const auto& metric : metrics) {
        if (std::none_of(std::begin(metricKeys), std::end(metricKeys),
                         [&](const auto& entry) { return metric == entry.second; }))
            throw py::value_error("Unknown benchmark metric: " + metric);
    }

    // Resolve GPU indices against the full inventory before filtering. A backend
    // can assign different ordinals to the same physical adapters.
    py::gil_scoped_release release;
    const auto inventory = device == "cpu" || backend == "CPU"
        ? GpuInventory{0, {}} : detectBenchmarkGpus();
    auto devices = bench::catalog(inventory, hw::cpuIdentity().name);
    std::erase_if(devices, [&](const bench::DevicePlan& plan) {
        const bool cpu = plan.kind == bench::DevicePlan::Kind::Cpu;
        if (gpu) return cpu || plan.index != *gpu;
        return !device.empty() && device != (cpu ? "cpu" : "gpu");
    });
    for (auto& plan : devices) {
        std::erase_if(plan.tests, [&](const BenchSpec& spec) {
            if (!backend.empty() && backend != spec.backend) return true;
            return !metrics.empty() &&
                   std::find(metrics.begin(), metrics.end(), metricKey(spec.metric)) == metrics.end();
        });
    }
    return devices;
}

BenchMeasurement checkTest(const BenchSpec& spec, bool run) {
    py::gil_scoped_release release;
    if (run) return bench::measure(spec);
    auto status = bench::availability(spec);
    return {spec.metric, spec.backend, spec.version, status.ok, std::move(status)};
}

py::dict record(const std::string& label, const std::string& name,
                const BenchMeasurement& measurement, bool run) {
    const auto& result = measurement.outcome;
    py::dict row;
    row["device"] = label;
    row["name"] = name;
    row["backend"] = measurement.backend;
    row["version"] = measurement.version;
    row["metric"] = metricKey(measurement.metric);
    row["unit"] = bench::describe(measurement.metric).unit();
    row["available"] = measurement.available;
    row["error"] = py::none();
    if (!result.ok) {
        const auto fallback = measurement.available ? "Benchmark failed" : "Unavailable";
        row["error"] = result.summary.empty() ? fallback : result.summary;
    }
    if (run) {
        row["success"] = result.ok;
        row["value"] = result.ok ? py::cast(result.rate) : py::none();
        row["tx_gbps"] = result.ok ? py::cast(result.txGBps) : py::none();
        row["emulated"] = result.emulated;
        row["workload"] = result.workload;
        row["summary"] = result.summary;
    }
    return row;
}

py::tuple benchmarks(const std::string& device, std::optional<unsigned> gpu,
                     const std::string& backend, const std::vector<std::string>& metrics,
                     bool run, const py::object& progress, bool report) {
    const auto devices = selectTests(device, gpu, backend, metrics);
    std::size_t total = 0;
    for (const auto& plan : devices) total += plan.tests.size();

    py::list results;
    BenchReport html;
    std::size_t current = 0;
    for (const auto& plan : devices) {
        if (plan.tests.empty()) continue;
        const auto label = plan.kind == bench::DevicePlan::Kind::Cpu
            ? std::string("CPU") : "GPU " + std::to_string(plan.index);
        if (report) {
            auto heading = label + " - " + plan.name;
            html.hardwareLines.push_back(heading);
            html.rows.push_back({std::move(heading), true, {}});
        }
        for (const auto& spec : plan.tests) {
            if (PyErr_CheckSignals() != 0) throw py::error_already_set();
            ++current;
            if (!progress.is_none()) progress(current, total, label, metricKey(spec.metric), spec.backend);
            auto measurement = checkTest(spec, run);
            results.append(record(label, plan.name, measurement, run));
            if (report)
                html.rows.push_back({spec.title(), false, measurement.displayText(), std::move(measurement)});
        }
    }
    std::string contents;
    if (report) {
        py::gil_scoped_release release;
        contents = bench::renderReport(html.rows, html.hardwareLines, std::time(nullptr));
        if (contents.empty()) throw std::runtime_error("Could not render benchmark report");
    }
    return py::make_tuple(results, contents);
}

}  // namespace

void bindBenchmarks(py::module_& m) {
    m.def("_benchmarks", &benchmarks, py::arg("device"), py::arg("gpu"), py::arg("backend"),
          py::arg("metrics"), py::arg("run"), py::arg("progress"), py::arg("report"));
}
