#include "bridge.h"
#include "pages.h"
#include "../metrics/inference.h"
#include <aiz/hw/hardware_info.h>
#include "../bench/benchmark_runner.h"
#include "../metrics/gpu_inventory.h"
#include "../metrics/gpu_reader.h"

#include <aiz/metrics/cpu_usage.h>
#include <aiz/metrics/ram_usage.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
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

json deviceList(const aiz::GpuInventory& inventory, const std::vector<std::optional<uint64_t>>& luids) {
  json result = json::array();
  for (unsigned i = 0; i < inventory.size(); ++i) {
    json device;
    if (const auto* adapter = inventory.device(i)) {
      device["id"] = "dxgi:" + std::to_string(*adapter->luid);
      device["name"] = adapter->name;
    } else {
      device["id"] = "nvml:" + aiz::readNvmlPciBusIdForGpu(i).value_or(std::to_string(i));
      if (luids[i]) device["id"] = "dxgi:" + std::to_string(*luids[i]);
      device["name"] = aiz::readNvmlGpuNameForGpu(i).value_or("NVIDIA GPU");
    }
    result.push_back(std::move(device));
  }
  return result;
}
}  // namespace

struct AizEngine {
  std::mutex mutex;
  std::condition_variable wake;
  milliseconds interval{500};
  bool stopping = false;
  uint64_t generation = 0;
  std::string latest;
  WindowsProcesses processes;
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
      const auto inventory = aiz::detectGpus();
      const auto nvmlLuids = aiz::windowsNvmlLuids(inventory.nvmlCount);
      const auto devices = deviceList(inventory, nvmlLuids);
      aiz::ncurses::GpuReader reader(inventory.nvmlCount, inventory.drm);
      aiz::CpuUsageCollector cpu;
      for (;;) {
        milliseconds cadence;
        {
          std::unique_lock lock(mutex);
          wake.wait(lock, [&] { return stopping || interval.count() > 0; });
          if (stopping) return;
          cadence = interval;
        }
        const auto start = steady_clock::now();
        json sample = {{"devices", devices}};
        if (const auto value = cpu.sample()) sample["cpu"] = value->value;
        if (const auto ram = aiz::readRamUsage()) {
          sample["usedGiB"] = ram->usedGiB;
          sample["totalGiB"] = ram->totalGiB;
        }
        const auto windows = aiz::ncurses::readWindowsAdapterCounters();
        for (unsigned i = 0; i < inventory.size(); ++i) {
          const auto* adapter = inventory.device(i);
          const auto luid = adapter ? adapter->luid : nvmlLuids[i];
          if (const auto gpu = reader.read(i)) {
            auto& d = sample["devices"][i];
            put(d, "util", gpu->utilPct);
            put(d, "temperature", gpu->tempC);
            put(d, "power", gpu->watts);
            put(d, "memoryUsed", gpu->vramUsedGiB);
            put(d, "memoryTotal", gpu->vramTotalGiB);
            put(d, "clock", gpu->gpuClockMHz);
            put(d, "compute", gpu->computeUtilPct);
            put(d, "copy", gpu->copyUtilPct);
            put(d, "rx", gpu->pcieRxMBps);
            put(d, "tx", gpu->pcieTxMBps);
          }
          if (luid) {
            if (const auto it = windows.find(*luid); it != windows.end()) {
              auto& d = sample["devices"][i];
              put(d, "shared", it->second.sharedGiB);
              put(d, "dedicated", it->second.dedicatedGiB);
              put(d, "util", it->second.busiestPct);
              put(d, "compute", it->second.computePct);
              put(d, "copy", it->second.copyPct);
            }
          }
        }
        publish(std::move(sample));
        std::unique_lock lock(mutex);
        wake.wait_until(lock, start + cadence, [&] { return stopping || cadence != interval; });
        if (stopping) return;
      }
    } catch (const std::exception& error) {
      publish({{"error", error.what()}, {"devices", json::array()}});
    }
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
int aiz_run_benchmarks() {
  try {
    const auto progress = [](std::size_t index, std::size_t total, const std::string& device, const std::string& test) {
      const json update = {{"index", index}, {"total", total}, {"device", device}, {"test", test}};
      const auto line = update.dump(-1, ' ', false, json::error_handler_t::replace);
      std::fprintf(stdout, "AI-Z-BENCH %s\n", line.c_str());
      std::fflush(stdout);
    };
    return aiz::bench::runReportIn(".", progress) ? 0 : 1;
  } catch (...) { return 1; }
}
char* aiz_hardware() {
  return jsonResult([] { return json(aiz::HardwareInfo::probe().toLines()); });
}
char* aiz_processes(AizEngine* engine) {
  if (!engine) return nullptr;
  return jsonResult([&] {
    std::lock_guard lock(engine->processMutex);
    return engine->processes.sample();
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
