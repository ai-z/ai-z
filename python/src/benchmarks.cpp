// SPDX-License-Identifier: MIT
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <pybind11/stl/filesystem.h>
#include <aiz/sdk/benchmarks.h>

namespace py = pybind11;
namespace {

py::dict record(const aiz::BenchmarkInfo& entry) {
    py::dict row;
    row["device"] = entry.device;
    row["name"] = entry.name;
    row["backend"] = entry.backend;
    row["version"] = entry.version;
    row["category"] = entry.category;
    row["metric"] = entry.metric;
    row["unit"] = entry.unit;
    row["available"] = entry.available;
    row["error"] = entry.error;
    return row;
}

py::list benchmarks(const std::string& device, std::optional<unsigned> gpu, const std::string& backend,
                    std::optional<std::vector<std::string>> metrics, const std::string& category,
                    bool run, const py::object& callback, const std::optional<std::filesystem::path>& reportPath) {
    const aiz::BenchmarkFilter filter{device, gpu, backend, std::move(metrics), category};
    aiz::BenchmarkProgress progress = [&](auto current, auto total, const auto& label,
                                          const auto& metric, const auto& backendName) {
        py::gil_scoped_acquire acquire;
        if (PyErr_CheckSignals() != 0) throw py::error_already_set();
        if (!callback.is_none()) callback(current, total, label, metric, backendName);
    };
    py::list rows;
    if (run) {
        std::vector<aiz::BenchmarkResult> results;
        try {
            py::gil_scoped_release release;
            results = aiz::benchmark(filter, progress, reportPath);
        } catch (const std::filesystem::filesystem_error& error) {
            errno = error.code().value();
            auto path = py::cast(error.path1());
            PyErr_SetFromErrnoWithFilenameObject(PyExc_OSError, path.ptr());
            throw py::error_already_set();
        }
        for (const auto& result : results) {
            auto row = record(result);
            row["success"] = result.success;
            row["value"] = result.value;
            row["emulated"] = result.emulated;
            row["workload"] = result.workload;
            row["summary"] = result.summary;
            row["tx_gbps"] = result.txGBps;
            rows.append(row);
        }
    } else {
        std::vector<aiz::BenchmarkInfo> entries;
        {
            py::gil_scoped_release release;
            entries = aiz::listBenchmarks(filter, progress);
        }
        for (const auto& entry : entries) rows.append(record(entry));
    }
    return rows;
}

}  // namespace

void bindBenchmarks(py::module_& m) {
    m.def("_benchmarks", &benchmarks, py::arg("device"), py::arg("gpu"), py::arg("backend"),
          py::arg("metrics"), py::arg("category"), py::arg("run"), py::arg("progress"), py::arg("report"));
}
