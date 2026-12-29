// SPDX-License-Identifier: MIT
#include <aiz/sdk/benchmarks.h>
#include "../bench/benchmark_metric.h"
#include "../bench/benchmark_runner.h"
#include "../bench/gpu_benchmarks.h"
#include "../hw/cpu_identity.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <stdexcept>

namespace aiz {
namespace {
// Stable public keys, independent of translated labels and backend names.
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
    throw std::logic_error("Missing benchmark metric key");
}

std::string lowercase(std::string value) {
    for (auto& ch : value)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    return value;
}

std::vector<bench::DevicePlan> selectTests(const BenchmarkFilter& filter) {
    const auto device = lowercase(filter.device);
    const auto gpu = filter.gpu;
    if (!device.empty() && device != "cpu" && device != "gpu")
        throw std::invalid_argument("device must be cpu or gpu");
    if (gpu && device == "cpu") throw std::invalid_argument("gpu cannot be combined with device=cpu");
    auto backend = lowercase(filter.backend);
    if (backend == "hip") backend = "rocm";
    constexpr std::string_view backends[] = {"cpu", "cuda", "rocm", "oneapi", "vulkan", "opencl"};
    if (!backend.empty() && std::find(std::begin(backends), std::end(backends), backend) == std::end(backends))
        throw std::invalid_argument("Unknown benchmark backend: " + backend);
    std::vector<std::string> metrics;
    if (filter.metrics) {
        if (filter.metrics->empty()) throw std::invalid_argument("metrics must contain at least one name");
        for (const auto& name : *filter.metrics) metrics.push_back(lowercase(name));
    }
    for (const auto& metric : metrics) {
        if (std::none_of(std::begin(metricKeys), std::end(metricKeys),
                         [&](const auto& entry) { return metric == entry.second; }))
            throw std::invalid_argument("Unknown benchmark metric: " + metric);
    }

    // Resolve GPU indices against the full inventory before filtering. A backend
    // can assign different ordinals to the same physical adapters.
    const auto inventory = device == "cpu" || backend == "cpu"
        ? GpuInventory{0, {}} : detectBenchmarkGpus();
    auto devices = bench::catalog(inventory, hw::cpuIdentity().name);
    std::erase_if(devices, [&](const bench::DevicePlan& plan) {
        const bool cpu = plan.kind == bench::DevicePlan::Kind::Cpu;
        if (gpu) return cpu || plan.index != *gpu;
        return !device.empty() && device != (cpu ? "cpu" : "gpu");
    });
    for (auto& plan : devices) {
        std::erase_if(plan.tests, [&](const BenchSpec& spec) {
            if (!backend.empty() && backend != lowercase(spec.backend)) return true;
            return !metrics.empty() &&
                   std::find(metrics.begin(), metrics.end(), metricKey(spec.metric)) == metrics.end();
        });
    }
    return devices;
}


BenchmarkInfo info(const std::string& device, const std::string& name, const BenchMeasurement& m) {
    BenchmarkInfo row{device, name, m.backend, m.version, metricKey(m.metric),
                      bench::describe(m.metric).unit(), m.available, {}};
    if (!m.outcome.ok) {
        row.error = m.outcome.summary;
        if (row.error->empty()) row.error = m.available ? "Benchmark failed" : "Unavailable";
    }
    return row;
}

template<class Visit>
void visitTests(const BenchmarkFilter& filter, const BenchmarkProgress& progress, Visit visit) {
    const auto devices = selectTests(filter);
    std::size_t total = 0, current = 0;
    for (const auto& plan : devices) total += plan.tests.size();
    for (const auto& plan : devices) {
        const auto label = plan.kind == bench::DevicePlan::Kind::Cpu ? "CPU" : "GPU " + std::to_string(plan.index);
        for (const auto& spec : plan.tests) {
            ++current;
            if (progress) progress(current, total, label, metricKey(spec.metric), spec.backend);
            visit(label, plan.name, spec);
        }
    }
}

}  // namespace

std::vector<BenchmarkInfo> listBenchmarks(const BenchmarkFilter& filter, const BenchmarkProgress& progress) {
    std::vector<BenchmarkInfo> results;
    visitTests(filter, progress, [&](const auto& label, const auto& name, const BenchSpec& spec) {
        auto status = bench::availability(spec);
        results.push_back(info(label, name, {spec.metric, spec.backend, spec.version, status.ok, std::move(status)}));
    });
    return results;
}

std::vector<BenchmarkResult> benchmark(const BenchmarkFilter& filter, const BenchmarkProgress& progress,
                                       const std::optional<std::filesystem::path>& reportPath) {
    if (reportPath && std::filesystem::exists(*reportPath))
        throw std::filesystem::filesystem_error("create report", *reportPath,
                                                std::make_error_code(std::errc::file_exists));
    std::vector<BenchmarkResult> results;
    BenchReport report;
    visitTests(filter, progress, [&](const auto& label, const auto& name, const BenchSpec& spec) {
        auto m = bench::measure(spec);
        const auto& r = m.outcome;
        if (reportPath) {
            if (results.empty() || results.back().device != label) {
                report.hardwareLines.push_back(label + " - " + name);
                report.rows.push_back({report.hardwareLines.back(), true, {}});
            }
            report.rows.push_back({spec.title(), false, m.displayText(), m});
        }
        results.push_back({info(label, name, m), r.ok, r.ok ? r.rate : std::nullopt,
                           r.ok ? r.txGBps : std::nullopt, r.emulated, r.workload, r.summary});
    });
    if (reportPath) {
        const auto html = bench::renderReport(report.rows, report.hardwareLines, std::time(nullptr));
        if (html.empty()) throw std::runtime_error("Could not render benchmark report");
        bench::writeNewReport(*reportPath, html);
    }
    return results;
}

}  // namespace aiz
