#include "amd_smi.h"
#include "amd_pcie.h"

#include <aiz/platform/dynlib.h>

#include <cstdio>
#include <cstring>
#include <mutex>

#if defined(AI_Z_HAS_AMD_SMI)
#include <amd_smi/amdsmi.h>
#endif

namespace aiz {

#if defined(AI_Z_HAS_AMD_SMI)
namespace {

// Load only the ABI matching the headers. AMD SMI writes versioned structures
// through caller-owned pointers. An unversioned library may have a different ABI.
struct Smi {
  std::unique_ptr<platform::DynamicLibrary> lib;
  decltype(&amdsmi_shut_down) shutdown = nullptr;
  decltype(&amdsmi_get_processor_handle_from_bdf) lookup = nullptr;
  decltype(&amdsmi_get_gpu_metrics_info) metrics = nullptr;
  decltype(&amdsmi_get_gpu_memory_usage) usage = nullptr;
  decltype(&amdsmi_get_gpu_memory_total) total = nullptr;
  decltype(&amdsmi_get_gpu_total_ecc_count) ecc = nullptr;
  decltype(&amdsmi_get_gpu_asic_info) asic = nullptr;
  bool active = false;
  std::mutex mutex;

  Smi() {
    const std::string soname = "libamd_smi.so." + std::to_string(AMDSMI_LIB_VERSION_MAJOR);
    const std::string rocm = "/opt/rocm/lib/" + soname;
    lib = platform::loadLibrary({soname.c_str(), rocm.c_str()});
    decltype(&amdsmi_init) init = nullptr;
    if (!lib || !lib->loadSymbol("amdsmi_init", init) ||
        !lib->loadSymbol("amdsmi_shut_down", shutdown) ||
        !lib->loadSymbol("amdsmi_get_processor_handle_from_bdf", lookup)) return;
    lib->loadSymbol("amdsmi_get_gpu_metrics_info", metrics);
    lib->loadSymbol("amdsmi_get_gpu_memory_usage", usage);
    lib->loadSymbol("amdsmi_get_gpu_memory_total", total);
    lib->loadSymbol("amdsmi_get_gpu_total_ecc_count", ecc);
    lib->loadSymbol("amdsmi_get_gpu_asic_info", asic);
    active = init(AMDSMI_INIT_AMD_GPUS) == AMDSMI_STATUS_SUCCESS;
  }
  ~Smi() { if (active) shutdown(); }
};

template <typename Counts>
void applyEcc(const Counts& errors, LinuxGpuTelemetry& t) {
  if (errors.correctable_count != UINT64_MAX) t.eccCorrectable = errors.correctable_count;
  if (errors.uncorrectable_count != UINT64_MAX) t.eccUncorrectable = errors.uncorrectable_count;
  if constexpr (requires { errors.deferred_count; }) {
    if (errors.deferred_count != UINT64_MAX) t.eccDeferred = errors.deferred_count;
  }
}

void applyMetrics(const amdsmi_gpu_metrics_t& m, AmdSmiTelemetry& t) {
  if (m.common_header.format_revision == 1) t.metricsRevision = m.common_header.content_revision;
  if (const auto link = amdLinkFromSpeed(m.pcie_link_speed, m.pcie_link_width)) {
    t.pcieLinkWidth = link->width;
    t.pcieLinkGen = link->generation;
  }
  if (m.average_gfx_activity <= 100) t.utilPct = m.average_gfx_activity;
  if (m.average_umc_activity <= 100) t.memActivityPct = m.average_umc_activity;
  if (m.average_mm_activity <= 100) t.videoActivityPct = m.average_mm_activity;
  if (m.current_gfxclk < UINT16_MAX) t.gpuClockMHz = m.current_gfxclk;
  if (m.current_uclk < UINT16_MAX) t.memClockMHz = m.current_uclk;
  if (m.temperature_edge < 200) t.tempC = m.temperature_edge;
  if (m.temperature_hotspot < 200) t.hotspotC = m.temperature_hotspot;
  if (m.temperature_mem < 200) t.memoryTempC = m.temperature_mem;
  if (m.current_fan_speed < UINT16_MAX) t.fanRpm = m.current_fan_speed;
  if (m.average_socket_power < UINT16_MAX) t.watts = m.average_socket_power;
  else if (m.current_socket_power < UINT16_MAX) t.watts = m.current_socket_power;
  if (m.voltage_gfx < UINT16_MAX) t.voltageMv = m.voltage_gfx;
  if (m.throttle_status != UINT32_MAX) t.throttled = m.throttle_status != 0;
  if (m.common_header.format_revision == 1 && m.common_header.content_revision >= 4 &&
      m.pcie_bandwidth_inst <= 1024) t.pcieCombinedGBps = m.pcie_bandwidth_inst;
}

}  // namespace
#endif

bool AmdSmiTelemetry::needsFirmwareRead() const {
  // AMD SMI already read the same table. Only reopen it if a field the
  // raw decoder understands could fill a gap in this sample.
  if (!metricsRevision || !pcieLinkGen || !pcieLinkWidth) return true;
  if (*metricsRevision >= 4) return !pcieCombinedGBps;
  if (*metricsRevision == 0) return false;
  return !tempC || !hotspotC || !memoryTempC || !utilPct || !memActivityPct ||
         !videoActivityPct || !watts || !gpuClockMHz || !memClockMHz || !fanRpm ||
         !throttled || (*metricsRevision == 3 && !voltageMv);
}

AmdSmiTelemetry readAmdSmi(const std::string& pciSlotName) {
  AmdSmiTelemetry t;
#if defined(AI_Z_HAS_AMD_SMI)
  unsigned domain, bus, dev, fn;
  char extra;
  if (std::sscanf(pciSlotName.c_str(), "%4x:%2x:%2x.%1x%c", &domain, &bus, &dev, &fn, &extra) != 4 ||
      dev > 31 || fn > 7) return t;
  static Smi api;
  if (!api.active) return t;
  std::lock_guard lock(api.mutex);
  amdsmi_bdf_t bdf{};
  bdf.as_uint = (std::uint64_t{domain} << 16) | (bus << 8) | (dev << 3) | fn;
  amdsmi_processor_handle handle{};
  if (api.lookup(bdf, &handle) != AMDSMI_STATUS_SUCCESS || !handle) return t;
  amdsmi_gpu_metrics_t m{};
  if (api.metrics && api.metrics(handle, &m) == AMDSMI_STATUS_SUCCESS) {
    applyMetrics(m, t);
    t.source = "amd-smi";
  }
  amdsmi_asic_info_t info{};
  if (api.asic && api.asic(handle, &info) == AMDSMI_STATUS_SUCCESS)
    t.name.assign(info.market_name, strnlen(info.market_name, sizeof(info.market_name)));
  const auto memory = [&](auto get, amdsmi_memory_type_t kind, std::optional<double>& dst) {
    std::uint64_t bytes = 0;
    if (get && get(handle, kind, &bytes) == AMDSMI_STATUS_SUCCESS && bytes != UINT64_MAX) {
      dst = static_cast<double>(bytes) / (1ULL << 30);
      t.source = "amd-smi";
    }
  };
  memory(api.usage, AMDSMI_MEM_TYPE_VRAM, t.vramUsedGiB);
  memory(api.total, AMDSMI_MEM_TYPE_VRAM, t.vramTotalGiB);
  memory(api.usage, AMDSMI_MEM_TYPE_GTT, t.gttUsedGiB);
  memory(api.total, AMDSMI_MEM_TYPE_GTT, t.gttTotalGiB);
  amdsmi_error_count_t errors{};
  if (api.ecc && api.ecc(handle, &errors) == AMDSMI_STATUS_SUCCESS) applyEcc(errors, t);
#else
  (void)pciSlotName;
#endif
  return t;
}

void fillMissingAmdSensors(LinuxGpuTelemetry& t, const LinuxGpuTelemetry& other) {
  if (!t.utilPct) t.utilPct = other.utilPct;
  if (!t.vramUsedGiB) t.vramUsedGiB = other.vramUsedGiB;
  if (!t.vramTotalGiB) t.vramTotalGiB = other.vramTotalGiB;
  if (!t.watts) t.watts = other.watts;
  if (!t.tempC) t.tempC = other.tempC;
  if (t.pstate.empty()) t.pstate = other.pstate;
  if (t.source.empty()) t.source = other.source;
}

}  // namespace aiz
