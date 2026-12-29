#include "bridge.h"
#include "../dmon_columns.h"
#include "../platform/windows/process_sampler.h"
#include "../metrics/inference.h"
#include <aiz/hw/hardware_info.h>
#include "../platform/windows/desktop_gpu_sampler.h"

#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/disk_bandwidth.h>
#include <aiz/metrics/network_bandwidth.h>
#include <aiz/metrics/ram_usage.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

using namespace std::chrono;
using json = nlohmann::json;

namespace {
template<class T>
void put(json& row, const char* key, const std::optional<T>& value) {
  if (value) row[key] = *value;
}

auto timestamp() {
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

}  // namespace

struct AizEngine {
  std::mutex mutex;
  std::condition_variable wake;
  milliseconds interval{500};
  bool stopping = false;
  uint64_t generation = 0;
  std::string latest;
  aiz::platform::WindowsProcessSampler processes;
  aiz::inference::Monitor inference;
  std::mutex processMutex, inferenceMutex;
  std::thread worker;

  AizEngine() : worker([this] { run(); }) {}
  ~AizEngine() {
    {
      std::lock_guard lock(mutex);
      stopping = true;
    }
    wake.notify_one();
    worker.join();
  }
  void publish(json snapshot) {
    snapshot["timeMs"] = timestamp();
    auto data = snapshot.dump(-1, ' ', false, json::error_handler_t::replace);
    std::lock_guard lock(mutex);
    latest.swap(data);
    ++generation;
  }
  void run() {
    try {
      aiz::platform::DesktopGpuSampler gpus;
      aiz::CpuUsageCollector cpu;
      aiz::CpuCoreUsageCollector cores;
      aiz::DiskBandwidthCollector disk;
      aiz::NetworkBandwidthCollector network{aiz::NetworkBandwidthMode::Rx};
      for (;;) {
        milliseconds cadence;
        {
          std::unique_lock lock(mutex);
          wake.wait(lock, [&] { return stopping || interval.count() > 0; });
          if (stopping) return;
          cadence = interval;
        }
        const auto start = steady_clock::now();
        try {
          publish(collect(gpus, cpu, cores, disk, network));
        } catch (const std::exception& error) {
          publish({{"error", error.what()}, {"devices", json::array()}});
        } catch (...) {
          publish({{"error", "Sampling failed"}, {"devices", json::array()}});
        }
        std::unique_lock lock(mutex);
        wake.wait_until(lock, start + cadence, [&] { return stopping || cadence != interval; });
        if (stopping) return;
      }
    } catch (...) {
      // Initialization or publication itself failed. Never escape the thread.
      try { publish({{"error", "Telemetry unavailable"}, {"devices", json::array()}}); } catch (...) {}
    }
  }

  static json collect(aiz::platform::DesktopGpuSampler& gpus, aiz::CpuUsageCollector& cpu,
                      aiz::CpuCoreUsageCollector& cores, aiz::DiskBandwidthCollector& disk,
                      aiz::NetworkBandwidthCollector& network) {
    json sample = {{"devices", json::array()}, {"cores", json::array()}};
    if (const auto value = cpu.sample()) sample["cpu"] = value->value;
    for (const auto& core : cores.sample()) {
      json c = {{"group", core.group}, {"index", core.index}};
      put(c, "busy", core.busyPct);
      sample["cores"].push_back(std::move(c));
    }
    if (const auto ram = aiz::readRamUsage()) {
      sample["usedGiB"] = ram->usedGiB;
      sample["totalGiB"] = ram->totalGiB;
    }
    const auto diskRates = disk.sampleBoth();
    if (diskRates.input) sample["diskRead"] = diskRates.input->value;
    if (diskRates.output) sample["diskWrite"] = diskRates.output->value;
    const auto networkRates = network.sampleBoth();
    if (networkRates.input) sample["netRx"] = networkRates.input->value;
    if (networkRates.output) sample["netTx"] = networkRates.output->value;
    for (const auto& reading : gpus.sample()) {
      json d = {{"id", reading.id}, {"name", reading.name}};
      if (const auto& gpu = reading.sensors) {
        put(d, "util", gpu->utilPct);
        put(d, "smActive", gpu->smActivePct);
        put(d, "temperature", gpu->tempC);
        put(d, "power", gpu->watts);
        put(d, "memoryUsed", gpu->vramUsedGiB);
        put(d, "dedicated", gpu->vramUsedGiB);
        put(d, "memoryTotal", gpu->vramTotalGiB);
        put(d, "clock", gpu->gpuClockMHz);
        put(d, "compute", gpu->computeUtilPct);
        put(d, "copy", gpu->copyUtilPct);
        put(d, "rx", gpu->pcieRxMBps);
        put(d, "tx", gpu->pcieTxMBps);
        put(d, "pcieLoad", aiz::pcieLoadPct(*gpu));
        put(d, "pcieGen", gpu->pcieLinkGen);
        put(d, "pcieLanes", gpu->pcieLinkWidth);
        d["metrics"] = json::array();
        for (const char group : aiz::dmon::groups) {
          for (const auto& column : aiz::dmon::dashboardColumns(std::string_view(&group, 1), *gpu, false)) {
            d["metrics"].push_back({{"name", column.name}, {"group", std::string(1, group)},
                                    {"unit", column.unit}, {"value", column.value},
                                    {"available", column.value != "-"}});
          }
        }
      }
      put(d, "shared", reading.sharedGiB);
      sample["devices"].push_back(std::move(d));
    }
    return sample;
  }
};

AizEngine* aiz_create(uint32_t version) {
  if (version != 1) return nullptr;
  try { return new AizEngine; } catch (...) { return nullptr; }
}
void aiz_destroy(AizEngine* engine) { delete engine; }
void aiz_set_interval(AizEngine* engine, uint32_t ms) {
  if (!engine) return;
  {
    std::lock_guard lock(engine->mutex);
    engine->interval = milliseconds(ms == 0 ? 0 : std::clamp(ms, 200u, 5000u));
  }
  engine->wake.notify_one();
}
uint32_t aiz_latest(AizEngine* engine, uint64_t* generation, char* buffer, uint32_t capacity) {
  if (!engine || !generation) return 0;
  std::lock_guard lock(engine->mutex);
  if (*generation == engine->generation) return 0;
  const auto bytes = static_cast<uint32_t>(engine->latest.size());
  if (buffer && capacity >= bytes) {
    std::memcpy(buffer, engine->latest.data(), bytes);
    *generation = engine->generation;
  }
  return bytes;
}

namespace {
template<class F>
char* jsonResult(F&& read) noexcept {
  try {
    const auto data = read().dump(-1, ' ', false, json::error_handler_t::replace);
    auto* result = new char[data.size() + 1];
    std::memcpy(result, data.c_str(), data.size() + 1);
    return result;
  } catch (...) { return nullptr; }
}
}

void aiz_free(char* text) { delete[] text; }
uint32_t aiz_end_task(uint32_t pid, uint64_t creation) {
  return aiz::platform::endWindowsProcess(pid, creation);
}
char* aiz_hardware() {
  return jsonResult([] { return json(aiz::HardwareInfo::probe().toLines()); });
}
char* aiz_processes(AizEngine* engine) {
  if (!engine) return nullptr;
  return jsonResult([&] {
    std::lock_guard lock(engine->processMutex);
    json rows = json::array();
    for (const auto& reading : engine->processes.sample()) {
      const auto& p = reading.process;
      json row = {{"pid", p.pid}, {"name", p.name}, {"path", p.path}};
      put(row, "created", p.created);
      put(row, "workingSet", p.workingSet);
      put(row, "cpu", reading.cpu);
      put(row, "gpu", reading.gpu);
      put(row, "gpuMemory", reading.gpuMemoryGiB);
      put(row, "read", reading.readBytesPerSecond);
      put(row, "write", reading.writeBytesPerSecond);
      rows.push_back(std::move(row));
    }
    return rows;
  });
}
char* aiz_inference(AizEngine* engine, const char* endpoint) {
  if (!engine) return nullptr;
  return jsonResult([&] {
    std::lock_guard lock(engine->inferenceMutex);
    auto cfg = aiz::Config::load().inference;
    if (endpoint && *endpoint) cfg.endpoint = endpoint;
    json rows = json::array();
    for (const auto& server : engine->inference.sample(cfg)) {
      json row = {{"engine", server.engine}, {"address", server.address}, {"model", server.model}, {"source", server.source}};
      put(row, "generation", server.generation);
      put(row, "prompt", server.prompt);
      put(row, "ttft", server.ttftMs);
      put(row, "queued", server.queued);
      rows.push_back(std::move(row));
    }
    return rows;
  });
}
