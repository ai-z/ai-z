// SPDX-License-Identifier: MIT
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <aiz/metrics/gpu_sampler.h>
#include <aiz/metrics/process_list.h>

#include "aiz/metrics/amd_process.h"
#include "aiz/metrics/gpu_inventory.h"
#include "aiz/metrics/gpu_reader.h"
#include "aiz/metrics/inference.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace py = pybind11;

namespace {

// Device discovery and metadata probes can wait on the driver during construction.
template <class Session>
std::unique_ptr<Session> makeSession() {
    py::gil_scoped_release release;
    return std::make_unique<Session>();
}

// GpuReader borrows the device list and owns each adapter's counter baselines.
// Cache only identity fields so a failed read cannot repeat a previous value.
class GpuSampler {
    std::mutex mutex_;
    aiz::GpuInventory inventory_ = aiz::detectGpus();
    aiz::metrics::GpuReader reader_{inventory_.nvmlCount, inventory_.drm};
    std::vector<aiz::GpuTelemetry> devices_;

public:
    GpuSampler() {
        for (unsigned i = 0; i < inventory_.size(); ++i)
            devices_.push_back(aiz::gpuMetadata(inventory_, i));
    }

    std::vector<aiz::GpuTelemetry> sample() {
        std::lock_guard lock(mutex_);
        auto result = devices_;
        for (auto& gpu : result) {
            if (auto reading = reader_.read(gpu.index)) {
                gpu.powerWatts = reading->watts;
                gpu.smActivePct = reading->smActivePct;
                if (!reading->name.empty()) gpu.name = reading->name;
                if (!reading->source.empty()) gpu.source = reading->source;
                static_cast<aiz::GpuSensors&>(gpu) = std::move(*reading);
            }
        }
        return result;
    }
};

struct ProcessGpuUsage {
    unsigned index;
    std::optional<double> utilPct, vramUsedGiB, gttUsedGiB;
};

struct ProcessInfo {
    aiz::CpuProcessInfo cpu;
    std::vector<ProcessGpuUsage> gpus;
};

class ProcessSampler {
    std::mutex mutex_;
    aiz::ProcessSampler cpu_;
    aiz::GpuInventory inventory_ = aiz::detectGpus();
    aiz::AmdProcessSampler amd_{inventory_.drm, inventory_.nvmlCount};

public:
    std::vector<ProcessInfo> sample(std::optional<std::size_t> limit) {
        std::lock_guard lock(mutex_);
        // Keep AMD baselines even when a PID drops out of the top CPU rows.
        auto processes = cpu_.sampleTop(std::numeric_limits<std::size_t>::max());
        const auto amd = amd_.sample(processes);
        if (limit && processes.size() > *limit) processes.resize(*limit);

        std::vector<ProcessInfo> rows;
        rows.reserve(processes.size());
        std::unordered_map<int, std::size_t> byPid;
        for (auto& process : processes) {
            byPid.emplace(process.pid, rows.size());
            rows.push_back({std::move(process), {}});
        }
        // Join only to the current user's processes, retaining one entry per GPU.
        for (const auto& gpu : amd) {
            if (auto it = byPid.find(gpu.pid); it != byPid.end())
                rows[it->second].gpus.push_back({gpu.gpuIndex, gpu.gpuUtilPct, gpu.vramGiB, gpu.gttGiB});
        }
        if (inventory_.nvmlCount) {
            for (const auto& gpu : aiz::readNvmlProcessInfo()) {
                if (auto it = byPid.find(gpu.pid); it != byPid.end()) {
                    const auto vram = gpu.vramReported ? std::optional{gpu.vramUsedGiB} : std::nullopt;
                    rows[it->second].gpus.push_back({gpu.gpuIndex, gpu.gpuUtilPct, vram, {}});
                }
            }
        }
        return rows;
    }
};

// One server per instance. Empty or malformed responses break the corresponding
// baseline, so a later scrape cannot attribute work across a gap.
class InferenceSampler {
    aiz::inference::Samples metrics_, slots_;
    std::optional<double> lastTimestamp_;

public:
    std::optional<aiz::InferenceTelemetry> sample(std::string_view metrics, std::string_view slots,
                                                  std::optional<double> timestamp) {
        using namespace std::chrono;
        if (timestamp && (!std::isfinite(*timestamp) || (lastTimestamp_ && *timestamp <= *lastTimestamp_)))
            throw py::value_error("timestamp must be finite and strictly increasing");
        const double now = timestamp.value_or(duration<double>(steady_clock::now().time_since_epoch()).count());
        const bool changedClock = timestamp.has_value() != lastTimestamp_.has_value();

        // readMetrics replaces its baseline. Stage a combined scrape until we
        // know that both bodies can come from the same server.
        const auto previousStart = metrics_.start;
        aiz::inference::Samples next;
        if (!changedClock) {
            if (slots.empty()) next = std::move(metrics_);
            else if (!metrics.empty()) next = metrics_;
        }
        aiz::InferenceTelemetry row;
        if (aiz::inference::readMetrics(metrics, now, next, row)) {
            if (!slots.empty() && row.engine != "llama.cpp")
                throw py::value_error("slots can only be combined with llama.cpp metrics");
            row.source = "metrics";
        }
        const bool restarted = previousStart && next.start && previousStart != next.start;
        metrics_ = std::move(next);
        lastTimestamp_ = timestamp;
        if (slots.empty() || changedClock || restarted) slots_ = {};
        if (!slots.empty() && aiz::inference::readSlots(slots, now, slots_, row)) {
            row.source = row.source.empty() ? "slots" : "slots + metrics";
        }
        if (row.source.empty()) return {};
        return row;
    }
};

// Linux process names and arguments can contain arbitrary filesystem bytes.
py::str processText(const std::string& text) {
    auto* value = PyUnicode_DecodeFSDefaultAndSize(text.data(), text.size());
    if (!value) throw py::error_already_set();
    return py::reinterpret_steal<py::str>(value);
}

}  // namespace

void bindSamplers(py::module_& m) {
    m.def("sample_cpu_temperatures", &aiz::metrics::readCpuTemperatures, py::call_guard<py::gil_scoped_release>(),
          "Return available CPU package temperatures in degrees Celsius.");

    py::class_<GpuSampler>(m, "GpuSampler", "One GPU inventory and a persistent reader per sampling session.")
        .def(py::init(&makeSession<GpuSampler>))
        .def("sample", &GpuSampler::sample, py::call_guard<py::gil_scoped_release>(),
             "Read all GPUs in unified index order. Delta counters may need a second poll.");

    using aiz::InferenceTelemetry;
    py::class_<InferenceTelemetry>(m, "InferenceTelemetry")
        .def_readonly("engine", &InferenceTelemetry::engine)
        .def_readonly("source", &InferenceTelemetry::source)
        .def_readonly("generation_tps", &InferenceTelemetry::generation)
        .def_readonly("prompt_tps", &InferenceTelemetry::prompt)
        .def_readonly("last_generation_tps", &InferenceTelemetry::lastGeneration)
        .def_readonly("last_prompt_tps", &InferenceTelemetry::lastPrompt)
        .def_readonly("active", &InferenceTelemetry::active)
        .def_readonly("queued", &InferenceTelemetry::queued)
        .def_readonly("kv_pct", &InferenceTelemetry::kvPct)
        .def_readonly("ttft_ms", &InferenceTelemetry::ttftMs)
        .def_readonly("context_used", &InferenceTelemetry::contextUsed)
        .def_readonly("context_size", &InferenceTelemetry::contextSize)
        .def_readonly("kv_max_tokens", &InferenceTelemetry::kvMaxTokens)
        .def_readonly("kv_max_gib", &InferenceTelemetry::kvMaxGiB)
        .def_readonly("kv_type", &InferenceTelemetry::kvType)
        .def_readonly("prefix_hit_pct", &InferenceTelemetry::prefixHitPct)
        .def_readonly("draft_accepted_pct", &InferenceTelemetry::draftAcceptedPct)
        .def_readonly("preemptions", &InferenceTelemetry::preemptions)
        .def_readonly("requests", &InferenceTelemetry::requests)
        .def_readonly("prompt_tokens", &InferenceTelemetry::promptTokens)
        .def_readonly("output_tokens", &InferenceTelemetry::outputTokens)
        .def_readonly("mean_first_ms", &InferenceTelemetry::meanFirstMs)
        .def_readonly("mean_token_ms", &InferenceTelemetry::meanTokenMs)
        .def_readonly("mean_queue_ms", &InferenceTelemetry::meanQueueMs)
        .def_readonly("mean_request_ms", &InferenceTelemetry::meanRequestMs);

    py::class_<InferenceSampler>(m, "InferenceSampler")
        .def(py::init<>())
        .def("sample", &InferenceSampler::sample, py::arg("metrics") = "", py::kw_only(),
             py::arg("slots") = "", py::arg("timestamp") = py::none(),
             "Parse metrics and/or llama.cpp slots from one server. Replay timestamps must strictly increase.");

    py::class_<ProcessGpuUsage>(m, "ProcessGpuUsage")
        .def_readonly("index", &ProcessGpuUsage::index)
        .def_readonly("util_pct", &ProcessGpuUsage::utilPct)
        .def_readonly("vram_used_gib", &ProcessGpuUsage::vramUsedGiB)
        .def_readonly("gtt_used_gib", &ProcessGpuUsage::gttUsedGiB);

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
