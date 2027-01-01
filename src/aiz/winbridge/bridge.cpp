#include "bridge.h"
#include "dashboard.h"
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

std::string trim(std::string value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

void hardwareField(json& fields, const std::string& label, const std::string& value) {
  if (!label.empty() && !value.empty()) fields.push_back({{"name", label}, {"value", value}});
}

void hardwareLine(json& fields, const std::string& line) {
  const auto separator = line.find(':');
  if (separator == std::string::npos) hardwareField(fields, "Details", trim(line));
  else hardwareField(fields, trim(line.substr(0, separator)), trim(line.substr(separator + 1)));
}

json hardwareLines(const std::vector<std::string>& lines) {
  json fields = json::array();
  for (const auto& line : lines) hardwareLine(fields, line);
  return fields;
}

json hardwareDevices(const std::vector<std::string>& lines, const std::string& kind) {
  json devices = json::array();
  json* current = nullptr;
  for (const auto& line : lines) {
    const auto separator = line.find(':');
    const bool header = !line.empty() && line.front() != ' ' && line.front() != '\t' &&
        line.starts_with(kind) && separator != std::string::npos;
    if (header) {
      devices.push_back({{"name", trim(line.substr(separator + 1))}, {"fields", json::array()}});
      current = &devices.back();
    } else if (current) hardwareLine((*current)["fields"], line);
  }
  return devices;
}

json hardwareInventory(const aiz::HardwareInfo& info) {
  json cpu = json::array();
  hardwareField(cpu, "Physical cores", info.cpuPhysicalCores);
  hardwareField(cpu, "Logical cores", info.cpuLogicalCores);
  hardwareField(cpu, "Sockets", info.cpuSockets);
  hardwareField(cpu, "NUMA nodes", info.cpuNumaNodes);
  hardwareField(cpu, "Processor groups", info.cpuProcessorGroups);
  hardwareField(cpu, "Base clock", info.cpuBaseClock);
  hardwareField(cpu, "Virtualization", info.cpuVirtualization);
  hardwareField(cpu, "Cache L1", info.cpuCacheL1);
  hardwareField(cpu, "Cache L2", info.cpuCacheL2);
  hardwareField(cpu, "Cache L3", info.cpuCacheL3);
  hardwareField(cpu, "Instructions", info.cpuInstructions);
  json system = json::array();
  hardwareField(system, "Kernel", info.kernelVersion);
  hardwareField(system, "GPU Driver", info.gpuDriver);
  hardwareField(system, "Memory", info.ramSummary);
  for (const auto& line : info.ramDetails) hardwareLine(system, line);
  json drivers = json::array();
  hardwareField(drivers, "CUDA", info.cudaVersion);
  hardwareField(drivers, "NVML", info.nvmlVersion);
  for (const auto& line : info.driverDetails) hardwareLine(drivers, line);
  hardwareField(drivers, "ROCm", info.rocmVersion);
  hardwareField(drivers, "OpenCL platform", info.openclVersion);
  hardwareField(drivers, "Vulkan loader", info.vulkanVersion);
  auto gpus = hardwareDevices(info.perGpuLines, "GPU");
  if (gpus.empty() && !info.gpuName.empty()) {
    json fields = json::array();
    hardwareField(fields, "Memory", info.vramSummary);
    gpus.push_back({{"name", info.gpuName}, {"fields", std::move(fields)}});
  }
  return {{"cpu", {{"name", info.cpuName}, {"fields", std::move(cpu)}}},
          {"system", {{"name", info.osPretty}, {"fields", std::move(system)}}},
          {"gpus", std::move(gpus)},
          {"npus", hardwareDevices(info.perNpuLines, "NPU")},
          {"networks", hardwareDevices(info.perNicLines, "NIC")},
          {"disks", hardwareDevices(info.perDiskLines, "Disk")},
          {"drivers", std::move(drivers)}};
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
  aiz::desktop::WindowsDashboard dashboard;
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
          publish(collect(gpus, cpu, cores, disk, network, cadence));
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

  json collect(aiz::platform::DesktopGpuSampler& gpus, aiz::CpuUsageCollector& cpu,
                      aiz::CpuCoreUsageCollector& cores, aiz::DiskBandwidthCollector& disk,
                      aiz::NetworkBandwidthCollector& network, milliseconds cadence) {
    aiz::TelemetrySnapshot live;
    std::vector<std::string> ids, names;
    json sample = {{"devices", json::array()}, {"cores", json::array()}};
    live.cpu = cpu.sample();
    if (live.cpu) sample["cpu"] = live.cpu->value;
    live.cpuCores = cores.sample();
    for (const auto& core : live.cpuCores) {
      json c = {{"group", core.group}, {"index", core.index}};
      put(c, "busy", core.busyPct);
      sample["cores"].push_back(std::move(c));
    }
    live.ram = aiz::readRamUsage();
    if (const auto& ram = live.ram) {
      sample["usedGiB"] = ram->usedGiB;
      sample["totalGiB"] = ram->totalGiB;
    }
    const auto diskRates = disk.sampleBoth();
    live.diskRead = diskRates.input;
    live.diskWrite = diskRates.output;
    if (diskRates.input) sample["diskRead"] = diskRates.input->value;
    if (diskRates.output) sample["diskWrite"] = diskRates.output->value;
    const auto networkRates = network.sampleBoth();
    live.netRx = networkRates.input;
    live.netTx = networkRates.output;
    if (networkRates.input) sample["netRx"] = networkRates.input->value;
    if (networkRates.output) sample["netTx"] = networkRates.output->value;
    for (const auto& reading : gpus.sample()) {
      json d = {{"id", reading.id}, {"name", reading.name}};
      ids.push_back(reading.id);
      names.push_back(reading.name);
      live.gpus.emplace_back();
      if (const auto& gpu = reading.sensors) {
        live.gpus.back() = *gpu;
        auto add = [](auto& total, auto value) {
          if (!value) return;
          if (!total) total = aiz::Sample{0, "MB/s", "PCIe"};
          total->value += *value;
        };
        add(live.pcieRx, gpu->pcieRxMBps);
        add(live.pcieTx, gpu->pcieTxMBps);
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
    dashboard.publish(std::move(live), std::move(ids), std::move(names), static_cast<unsigned>(cadence.count()));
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
  return jsonResult([] { return hardwareInventory(aiz::HardwareInfo::probe()); });
}
char* aiz_dashboard(AizEngine* engine, const char* screen, int width, const char* command) {
  if (!engine || !screen || !command) return nullptr;
  return jsonResult([&] { return engine->dashboard.read(screen, width, command); });
}
char* aiz_processes(AizEngine* engine) {
  if (!engine) return nullptr;
  return jsonResult([&] {
    std::lock_guard lock(engine->processMutex);
    json rows = json::array();
    std::vector<aiz::ProcessEntry> entries;
    for (const auto& reading : engine->processes.sample()) {
      const auto& p = reading.process;
      entries.push_back({static_cast<int>(p.pid), p.name, {}, reading.cpu.value_or(0), p.workingSet.value_or(0),
                         reading.gpu, reading.gpuMemoryGiB, {}, {}, p.created.value_or(0)});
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
    engine->dashboard.processes(std::move(entries));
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
