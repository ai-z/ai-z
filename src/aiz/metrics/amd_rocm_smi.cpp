#include <aiz/metrics/amd_rocm_smi.h>

#include <aiz/platform/dynlib.h>

#include "../platform/linux/metrics/driver_probe.h"

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace aiz {
namespace {

using platform::probe::Client;
using platform::probe::Operation;
using platform::probe::Request;

struct RocmReading {
  std::optional<double> utilPct, vramUsedGiB, vramTotalGiB, watts, tempC;
  std::optional<int> perf;
};

using rsmi_status_t = int;
constexpr rsmi_status_t RSMI_STATUS_SUCCESS = 0;

using rsmi_init_t = rsmi_status_t (*)(std::uint64_t);
using rsmi_shut_down_t = rsmi_status_t (*)();
using rsmi_num_monitor_devices_t = rsmi_status_t (*)(std::uint32_t*);
using rsmi_dev_busy_percent_get_t = rsmi_status_t (*)(std::uint32_t, std::uint32_t*);
using rsmi_dev_memory_usage_get_t = rsmi_status_t (*)(std::uint32_t, int, std::uint64_t*);
using rsmi_dev_memory_total_get_t = rsmi_status_t (*)(std::uint32_t, int, std::uint64_t*);
using rsmi_dev_power_ave_get_t = rsmi_status_t (*)(std::uint32_t, std::uint32_t, std::uint64_t*);
using rsmi_dev_temp_metric_get_t = rsmi_status_t (*)(std::uint32_t, std::uint32_t, int, std::int64_t*);
using rsmi_dev_perf_level_get_t = rsmi_status_t (*)(std::uint32_t, int*);
using rsmi_dev_pci_id_get_t = rsmi_status_t (*)(std::uint32_t, std::uint64_t*);

constexpr int RSMI_MEM_TYPE_VRAM = 0;
constexpr int RSMI_TEMP_CURRENT = 0;

struct RocmSmiApi {
  std::unique_ptr<platform::DynamicLibrary> lib;
  bool ok = false;

  rsmi_init_t rsmi_init = nullptr;
  rsmi_shut_down_t rsmi_shut_down = nullptr;
  rsmi_num_monitor_devices_t rsmi_num_monitor_devices = nullptr;
  rsmi_dev_busy_percent_get_t rsmi_dev_busy_percent_get = nullptr;
  rsmi_dev_memory_usage_get_t rsmi_dev_memory_usage_get = nullptr;
  rsmi_dev_memory_total_get_t rsmi_dev_memory_total_get = nullptr;
  rsmi_dev_power_ave_get_t rsmi_dev_power_ave_get = nullptr;
  rsmi_dev_temp_metric_get_t rsmi_dev_temp_metric_get = nullptr;
  rsmi_dev_perf_level_get_t rsmi_dev_perf_level_get = nullptr;
  rsmi_dev_pci_id_get_t rsmi_dev_pci_id_get = nullptr;
};

static RocmSmiApi loadRocmApi() {
  RocmSmiApi api;

  std::string err;
  const std::vector<const char*> candidates = {
      "librocm_smi64.so.1",
      "librocm_smi64.so",
      "librocm_smi64.so.6",
      "/opt/rocm/lib/librocm_smi64.so.1",
      "/opt/rocm/lib/librocm_smi64.so",
  };

  api.lib = platform::loadLibrary(candidates, &err);
  if (!api.lib || !api.lib->isValid()) {
    return {};
  }

  if (!api.lib->loadRequired("rsmi_init", api.rsmi_init, err) ||
      !api.lib->loadRequired("rsmi_shut_down", api.rsmi_shut_down, err) ||
      !api.lib->loadRequired("rsmi_num_monitor_devices", api.rsmi_num_monitor_devices, err) ||
      !api.lib->loadRequired("rsmi_dev_busy_percent_get", api.rsmi_dev_busy_percent_get, err) ||
      !api.lib->loadRequired("rsmi_dev_memory_usage_get", api.rsmi_dev_memory_usage_get, err) ||
      !api.lib->loadRequired("rsmi_dev_memory_total_get", api.rsmi_dev_memory_total_get, err)) {
    return {};
  }

  api.lib->loadSymbol("rsmi_dev_power_ave_get", api.rsmi_dev_power_ave_get);
  api.lib->loadSymbol("rsmi_dev_temp_metric_get", api.rsmi_dev_temp_metric_get);
  api.lib->loadSymbol("rsmi_dev_perf_level_get", api.rsmi_dev_perf_level_get);
  api.lib->loadSymbol("rsmi_dev_pci_id_get", api.rsmi_dev_pci_id_get);

  api.ok = true;
  return api;
}

static RocmSmiApi* rocmApi() {
  static RocmSmiApi api = loadRocmApi();
  return api.ok ? &api : nullptr;
}

static std::string perfLevelToString(int perf) {
  switch (perf) {
    case 0:
      return "auto";
    case 1:
      return "low";
    case 2:
      return "high";
    case 3:
      return "manual";
    case 4:
      return "stable";
    default:
      return "";
  }
}

static std::optional<std::string> bdfFromRocmPciId(std::uint64_t id) {
  // Best-effort decode: domain:bus:device.function
  // This follows the common PCI BDF packing used by some ROCm SMI versions.
  const std::uint16_t domain = static_cast<std::uint16_t>((id >> 32) & 0xffff);
  const std::uint8_t bus = static_cast<std::uint8_t>((id >> 8) & 0xff);
  const std::uint8_t device = static_cast<std::uint8_t>((id >> 3) & 0x1f);
  const std::uint8_t function = static_cast<std::uint8_t>(id & 0x7);

  if (bus == 0 && device == 0 && function == 0 && domain == 0) return std::nullopt;

  char buf[32] = {};
  std::snprintf(buf, sizeof(buf), "%04x:%02x:%02x.%u", domain, bus, device, function);
  return std::string(buf);
}

static std::optional<RocmReading> sample(RocmSmiApi* api, unsigned index,
                                              const std::string& pciBusId, std::uint32_t count) {
  // Resolve the PCI address in this same session, so reordering cannot
  // associate a reading with another GPU. Only one timed probe per sample.
  if (!pciBusId.empty()) {
    index = count;
    for (unsigned int i = 0; api->rsmi_dev_pci_id_get && i < count; ++i) {
      std::uint64_t id = 0;
      if (api->rsmi_dev_pci_id_get(i, &id) == RSMI_STATUS_SUCCESS && bdfFromRocmPciId(id) == pciBusId) {
        index = i;
        break;
      }
    }
  }
  if (index >= count) return {};

  RocmReading m;

  std::uint32_t util = 0;
  if (api->rsmi_dev_busy_percent_get(index, &util) == RSMI_STATUS_SUCCESS && util <= 100) {
    m.utilPct = static_cast<double>(util);
  }

  std::uint64_t used = 0;
  if (api->rsmi_dev_memory_usage_get(index, RSMI_MEM_TYPE_VRAM, &used) == RSMI_STATUS_SUCCESS && used != UINT64_MAX) {
    m.vramUsedGiB = static_cast<double>(used) / (1024.0 * 1024.0 * 1024.0);
  }

  std::uint64_t total = 0;
  if (api->rsmi_dev_memory_total_get(index, RSMI_MEM_TYPE_VRAM, &total) == RSMI_STATUS_SUCCESS && total != UINT64_MAX) {
    m.vramTotalGiB = static_cast<double>(total) / (1024.0 * 1024.0 * 1024.0);
  }

  if (api->rsmi_dev_power_ave_get) {
    std::uint64_t powerUw = 0;
    if (api->rsmi_dev_power_ave_get(index, 0, &powerUw) == RSMI_STATUS_SUCCESS && powerUw != UINT64_MAX) {
      m.watts = static_cast<double>(powerUw) / 1'000'000.0;
    }
  }

  if (api->rsmi_dev_temp_metric_get) {
    std::int64_t tempMilli = 0;
    if (api->rsmi_dev_temp_metric_get(index, 0, RSMI_TEMP_CURRENT, &tempMilli) == RSMI_STATUS_SUCCESS) {
      m.tempC = static_cast<double>(tempMilli) / 1000.0;
    }
  }

  if (api->rsmi_dev_perf_level_get) {
    int perf = 0;
    if (api->rsmi_dev_perf_level_get(index, &perf) == RSMI_STATUS_SUCCESS) {
      m.perf = perf;
    }
  }

  return m;
}

static std::optional<LinuxGpuTelemetry> readTelemetry(unsigned index, const std::string& pciBusId = {}) {
  Request request{Operation::RocmDevice, index};
  if (pciBusId.size() >= sizeof(request.pci)) return {};
  std::memcpy(request.pci, pciBusId.c_str(), pciBusId.size() + 1);
  const auto msg = Client{}.get<RocmReading>(request);
  if (!msg) return {};

  LinuxGpuTelemetry t;
  t.source = "rocm-smi";
  t.utilPct = msg->utilPct;
  t.vramUsedGiB = msg->vramUsedGiB;
  t.vramTotalGiB = msg->vramTotalGiB;
  t.watts = t.powerAverageWatts = msg->watts;
  t.tempC = msg->tempC;
  if (msg->perf) t.pstate = perfLevelToString(*msg->perf);

  const bool any = t.utilPct || t.vramUsedGiB || t.vramTotalGiB || t.watts || t.tempC || !t.pstate.empty();
  if (!any) return std::nullopt;
  return t;
}

}  // namespace

bool platform::probe::serveRocm(const Request& request) {
  auto* api = rocmApi();
  if (!api || api->rsmi_init(0) != RSMI_STATUS_SUCCESS) return reply(nullptr, 0);
  struct Shutdown {
    RocmSmiApi* api;
    ~Shutdown() { api->rsmi_shut_down(); }
  } shutdown{api};
  std::uint32_t count = 0;
  if (api->rsmi_num_monitor_devices(&count) != RSMI_STATUS_SUCCESS) return reply(nullptr, 0);
  if (request.operation == Operation::RocmCount) return reply(&count, sizeof(count));
  if (request.pci[sizeof(request.pci) - 1] != 0) return false;
  return reply(sample(api, request.index, request.pci, count));
}

std::optional<unsigned int> rocmSmiGpuCount() {
  return Client{}.get<unsigned>({Operation::RocmCount});
}

std::optional<LinuxGpuTelemetry> readRocmSmiTelemetryForIndex(unsigned int index) {
  return readTelemetry(index);
}

std::optional<LinuxGpuTelemetry> readRocmSmiTelemetryForPciBusId(const std::string& pciBusId) {
  if (pciBusId.empty()) return {};
  return readTelemetry(0, pciBusId);
}

}  // namespace aiz
