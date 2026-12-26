#include "amd_smi.h"
#include "amd_pcie.h"
#include "../hw/amd_specs.h"
#include "../bench/gpu_identity.h"

#include <aiz/platform/dynlib.h>

#include <charconv>
#include <cstring>
#include <iterator>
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
#if defined(AI_Z_HAS_AMD_SMI_SPECS)
  decltype(&amdsmi_get_gpu_vram_info) vram = nullptr;
  decltype(&amdsmi_get_gpu_cache_info) cache = nullptr;
#endif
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
#if defined(AI_Z_HAS_AMD_SMI_SPECS)
    lib->loadSymbol("amdsmi_get_gpu_vram_info", vram);
    lib->loadSymbol("amdsmi_get_gpu_cache_info", cache);
#endif
    active = init(AMDSMI_INIT_AMD_GPUS) == AMDSMI_STATUS_SUCCESS;
  }
  ~Smi() { if (active) shutdown(); }

  amdsmi_processor_handle processor(const bench::PciAddress& pci) const {
    if (!active) return nullptr;
    const auto [domain, bus, dev, fn] = pci;
    amdsmi_bdf_t bdf{};
    bdf.as_uint = (std::uint64_t{domain} << 16) | (bus << 8) | (dev << 3) | fn;
    amdsmi_processor_handle handle{};
    return lookup(bdf, &handle) == AMDSMI_STATUS_SUCCESS ? handle : nullptr;
  }
};

Smi& smi() {
  static Smi api;
  return api;
}

template <typename Counts>
void applyEcc(const Counts& errors, LinuxGpuTelemetry& t) {
  if (errors.correctable_count != UINT64_MAX) t.eccCorrectable = errors.correctable_count;
  if (errors.uncorrectable_count != UINT64_MAX) t.eccUncorrectable = errors.uncorrectable_count;
  if constexpr (requires { errors.deferred_count; }) {
    if (errors.deferred_count != UINT64_MAX) t.eccDeferred = errors.deferred_count;
  }
}

// Older AMD SMI headers only expose the scalar fields. Match the firmware
// revision before reading arrays added for multi-die devices.
template <typename Metrics>
void applyMultiInstanceMetrics(const Metrics& m, AmdSmiTelemetry& t) {
  const auto clock = [](std::optional<unsigned>& dst, const auto& instances) {
    if (dst) return;
    for (auto value : instances) {
      if (value == UINT16_MAX) continue;
      dst = value;
      break;
    }
  };
  if constexpr (requires { m.current_gfxclks; m.current_socclks; m.current_vclk0s; m.current_dclk0s; }) {
    clock(t.gpuClockMHz, m.current_gfxclks);
    clock(t.socClockMHz, m.current_socclks);
    clock(t.videoClockMHz, m.current_vclk0s);
    clock(t.dclkMHz, m.current_dclk0s);
  }
  if constexpr (requires { m.current_uclk_aid; }) clock(t.memClockMHz, m.current_uclk_aid);
  if constexpr (requires { m.vcn_activity; }) {
    for (auto v : m.vcn_activity) recordAmdActivity(t.videoActivityPct, v);
  }
  if constexpr (requires { m.jpeg_activity; }) {
    if (*t.metricsRevision >= 5) {
      for (auto v : m.jpeg_activity) recordAmdActivity(t.jpegUtilPct, v);
    }
  }
  if constexpr (requires { m.accumulation_counter; m.ppt_residency_acc; m.prochot_residency_acc;
                           m.socket_thm_residency_acc; m.vr_thm_residency_acc; m.hbm_thm_residency_acc; }) {
    if (*t.metricsRevision >= 6) {
      // SMI widens the firmware's u32 fields to u64. Reject either sentinel.
      const auto cycles = [](std::uint64_t value) -> std::optional<std::uint64_t> {
        if (value == UINT64_MAX || value == UINT32_MAX) return std::nullopt;
        return value;
      };
      t.sampleCycles = cycles(m.accumulation_counter);
      t.prochotCycles = cycles(m.prochot_residency_acc);
      t.pptCycles = cycles(m.ppt_residency_acc);
      t.socketThermalCycles = cycles(m.socket_thm_residency_acc);
      t.vrThermalCycles = cycles(m.vr_thm_residency_acc);
      t.hbmThermalCycles = cycles(m.hbm_thm_residency_acc);
    }
  }
  if constexpr (requires { m.num_partition; m.xcp_stats[0].jpeg_busy; m.xcp_stats[0].vcn_busy; }) {
    if (*t.metricsRevision < 6 || m.num_partition > std::size(m.xcp_stats)) return;
    for (unsigned i = 0; i < m.num_partition; ++i) {
      for (auto v : m.xcp_stats[i].jpeg_busy) recordAmdActivity(t.jpegUtilPct, v);
      for (auto v : m.xcp_stats[i].vcn_busy) recordAmdActivity(t.videoActivityPct, v);
    }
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
  if (m.current_socclk < UINT16_MAX) t.socClockMHz = m.current_socclk;
  if (m.current_vclk0 < UINT16_MAX) t.videoClockMHz = m.current_vclk0;
  if (m.current_dclk0 < UINT16_MAX) t.dclkMHz = m.current_dclk0;
  if (t.metricsRevision && *t.metricsRevision <= 3) {
    if (!t.videoClockMHz && m.current_vclk1 < UINT16_MAX) t.videoClockMHz = m.current_vclk1;
    if (!t.dclkMHz && m.current_dclk1 < UINT16_MAX) t.dclkMHz = m.current_dclk1;
  }
  if (m.temperature_edge < 200) t.tempC = m.temperature_edge;
  if (m.temperature_hotspot < 200) t.hotspotC = m.temperature_hotspot;
  if (m.temperature_mem < 200) t.memoryTempC = m.temperature_mem;
  if (m.temperature_vrgfx < 200) t.vrGfxTempC = m.temperature_vrgfx;
  if (m.temperature_vrsoc < 200) t.vrSocTempC = m.temperature_vrsoc;
  if (m.temperature_vrmem < 200) t.vrMemTempC = m.temperature_vrmem;
  if (m.current_fan_speed < UINT16_MAX) t.fanRpm = m.current_fan_speed;
  if (m.average_socket_power < UINT16_MAX) t.powerAverageWatts = m.average_socket_power;
  if (m.current_socket_power < UINT16_MAX) t.powerInstantWatts = m.current_socket_power;
  t.watts = t.powerAverageWatts ? t.powerAverageWatts : t.powerInstantWatts;
  if (m.voltage_gfx < UINT16_MAX) t.voltageMv = m.voltage_gfx;
  if (m.voltage_soc < UINT16_MAX) t.socVoltageMv = m.voltage_soc;
  if (m.voltage_mem < UINT16_MAX) t.memVoltageMv = m.voltage_mem;
  if (m.throttle_status != UINT32_MAX) t.throttled = m.throttle_status != 0;
  if (!t.metricsRevision) return;
  if (*t.metricsRevision > 0 || m.energy_accumulator < UINT32_MAX)
    t.energyMilliJoules = amdEnergyMilliJoules(m.energy_accumulator);
  if (*t.metricsRevision >= 4) {
    if (m.pcie_bandwidth_inst <= 1024) t.pcieCombinedGBps = m.pcie_bandwidth_inst;
    if (m.pcie_replay_count_acc != UINT64_MAX) t.pcieReplayCount = m.pcie_replay_count_acc;
    applyMultiInstanceMetrics(m, t);
  }
}

template <typename Asic>
void applyAsic(const Asic& info, hw::AmdSpecs& s) {
  if (info.device_id > 0 && info.device_id < UINT16_MAX) s.deviceId = info.device_id;
  if constexpr (requires { info.num_of_compute_units; }) {
    if (info.num_of_compute_units < UINT32_MAX) s.computeUnits = info.num_of_compute_units;
  }
  if constexpr (requires { info.target_graphics_version; }) {
    // The SMI field encodes the suffix of gfx1201 as 0x1201.
    if (info.target_graphics_version && info.target_graphics_version < UINT16_MAX) {
      char digits[4];
      const auto end = std::to_chars(digits, digits + sizeof(digits), info.target_graphics_version, 16).ptr;
      s.architecture = "gfx" + std::string(digits, end);
    }
  }
}

template <typename Metrics>
void applyBoardMetrics(const Metrics& m, hw::AmdSpecs& s) {
  s.link = amdLinkFromSpeed(m.pcie_link_speed, m.pcie_link_width);
  // v1.7 added peak VRAM bandwidth at maximum memory clock. The similarly
  // named field in amdsmi_vram_info_t can reflect the current clock.
  if constexpr (requires { m.vram_max_bandwidth; }) {
    if (m.common_header.format_revision == 1 && m.common_header.content_revision >= 7 &&
        m.vram_max_bandwidth && m.vram_max_bandwidth < UINT32_MAX)
      s.maxBandwidthGBps = static_cast<double>(m.vram_max_bandwidth);
  }
}

#if defined(AI_Z_HAS_AMD_SMI_SPECS)
template <typename Type>
std::string memoryType(Type type) {
  // The list of VRAM types differs across SMI header versions.
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_HBM; })
    if (type == Type::AMDSMI_VRAM_TYPE_HBM) return "HBM";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_HBM2; })
    if (type == Type::AMDSMI_VRAM_TYPE_HBM2) return "HBM2";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_HBM2E; })
    if (type == Type::AMDSMI_VRAM_TYPE_HBM2E) return "HBM2E";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_HBM3; })
    if (type == Type::AMDSMI_VRAM_TYPE_HBM3) return "HBM3";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_HBM3E; })
    if (type == Type::AMDSMI_VRAM_TYPE_HBM3E) return "HBM3E";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_HBM4; })
    if (type == Type::AMDSMI_VRAM_TYPE_HBM4) return "HBM4";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_DDR2; })
    if (type == Type::AMDSMI_VRAM_TYPE_DDR2) return "DDR2";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_DDR3; })
    if (type == Type::AMDSMI_VRAM_TYPE_DDR3) return "DDR3";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_DDR4; })
    if (type == Type::AMDSMI_VRAM_TYPE_DDR4) return "DDR4";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_DDR5; })
    if (type == Type::AMDSMI_VRAM_TYPE_DDR5) return "DDR5";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_GDDR1; })
    if (type == Type::AMDSMI_VRAM_TYPE_GDDR1) return "GDDR1";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_GDDR2; })
    if (type == Type::AMDSMI_VRAM_TYPE_GDDR2) return "GDDR2";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_GDDR3; })
    if (type == Type::AMDSMI_VRAM_TYPE_GDDR3) return "GDDR3";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_GDDR4; })
    if (type == Type::AMDSMI_VRAM_TYPE_GDDR4) return "GDDR4";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_GDDR5; })
    if (type == Type::AMDSMI_VRAM_TYPE_GDDR5) return "GDDR5";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_GDDR6; })
    if (type == Type::AMDSMI_VRAM_TYPE_GDDR6) return "GDDR6";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_GDDR7; })
    if (type == Type::AMDSMI_VRAM_TYPE_GDDR7) return "GDDR7";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_LPDDR4; })
    if (type == Type::AMDSMI_VRAM_TYPE_LPDDR4) return "LPDDR4";
  if constexpr (requires { Type::AMDSMI_VRAM_TYPE_LPDDR5; })
    if (type == Type::AMDSMI_VRAM_TYPE_LPDDR5) return "LPDDR5";
  return {};
}

template <typename Vram>
void applyVram(const Vram& vram, hw::AmdSpecs& s) {
  s.memoryType = memoryType(vram.vram_type);
  if (vram.vram_bit_width < UINT32_MAX) s.memoryBusBits = vram.vram_bit_width;
  if constexpr (requires { strnlen(vram.vram_vendor, sizeof(vram.vram_vendor)); }) {
    const std::string vendor(vram.vram_vendor, strnlen(vram.vram_vendor, sizeof(vram.vram_vendor)));
    if (vendor != "UNKNOWN" && vendor != "N/A" && vendor != "unknown") s.memoryVendor = vendor;
  }
}
#endif

}  // namespace
#endif

hw::AmdSpecs hw::readAmdSmiSpecs(const std::string& pciSlotName) {
  AmdSpecs s;
#if defined(AI_Z_HAS_AMD_SMI)
  const auto pci = bench::parsePciAddress(pciSlotName);
  if (!pci) return s;
  auto& api = smi();
  std::lock_guard lock(api.mutex);
  const auto handle = api.processor(*pci);
  if (!handle) return s;
  amdsmi_asic_info_t info{};
  if (api.asic && api.asic(handle, &info) == AMDSMI_STATUS_SUCCESS) applyAsic(info, s);
  amdsmi_gpu_metrics_t metrics{};
  if (api.metrics && api.metrics(handle, &metrics) == AMDSMI_STATUS_SUCCESS) applyBoardMetrics(metrics, s);
#if defined(AI_Z_HAS_AMD_SMI_SPECS)
  amdsmi_vram_info_t vram{};
  if (api.vram && api.vram(handle, &vram) == AMDSMI_STATUS_SUCCESS) applyVram(vram, s);
  amdsmi_gpu_cache_info_t caches{};
  if (api.cache && api.cache(handle, &caches) == AMDSMI_STATUS_SUCCESS &&
      caches.num_cache_types <= std::size(caches.cache)) {
    for (unsigned i = 0; i < caches.num_cache_types; ++i) {
      const auto& c = caches.cache[i];
      if (c.cache_size == UINT32_MAX || c.num_cache_instance == UINT32_MAX) continue;
      const auto total = std::uint64_t{c.cache_size} * c.num_cache_instance;
      if (c.cache_level == 2) s.l2KiB += total;
      if (c.cache_level == 3) s.l3KiB += total;
    }
  }
#endif
#else
  (void)pciSlotName;
#endif
  return s;
}

bool AmdSmiTelemetry::needsFirmwareRead() const {
  // AMD SMI already read the same table. Only reopen it if a field the
  // raw decoder understands could fill a gap in this sample.
  if (!metricsRevision || !pcieLinkGen || !pcieLinkWidth) return true;
  if (!gpuClockMHz || !memClockMHz || !videoClockMHz || !socClockMHz || !dclkMHz ||
      !hotspotC || !memoryTempC || !utilPct || !memActivityPct || !videoActivityPct) return true;
  if (*metricsRevision >= 4) {
    return !pcieCombinedGBps || !pcieReplayCount || !powerInstantWatts ||
           (*metricsRevision >= 5 && !jpegUtilPct) || (*metricsRevision >= 6 && !sampleCycles);
  }
  return !tempC || !powerAverageWatts || !fanRpm || !throttled ||
         (*metricsRevision == 3 && (!voltageMv || !socVoltageMv || !memVoltageMv));
}

AmdSmiTelemetry readAmdSmi(const std::string& pciSlotName) {
  AmdSmiTelemetry t;
#if defined(AI_Z_HAS_AMD_SMI)
  const auto pci = bench::parsePciAddress(pciSlotName);
  if (!pci) return t;
  auto& api = smi();
  std::lock_guard lock(api.mutex);
  const auto handle = api.processor(*pci);
  if (!handle) return t;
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
  memory(api.usage, AMDSMI_MEM_TYPE_VIS_VRAM, t.visibleVramUsedGiB);
  memory(api.total, AMDSMI_MEM_TYPE_VIS_VRAM, t.visibleVramTotalGiB);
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
  if (!t.memActivityPct) t.memActivityPct = other.memActivityPct;
  if (!t.videoActivityPct) t.videoActivityPct = other.videoActivityPct;
  if (!t.jpegUtilPct) t.jpegUtilPct = other.jpegUtilPct;
  if (!t.vramUsedGiB) t.vramUsedGiB = other.vramUsedGiB;
  if (!t.vramTotalGiB) t.vramTotalGiB = other.vramTotalGiB;
  if (!t.powerAverageWatts) t.powerAverageWatts = other.powerAverageWatts;
  if (!t.powerInstantWatts) t.powerInstantWatts = other.powerInstantWatts;
  if (!t.energyMilliJoules) t.energyMilliJoules = other.energyMilliJoules;
  if (!t.tempC) t.tempC = other.tempC;
  if (!t.hotspotC) t.hotspotC = other.hotspotC;
  if (!t.memoryTempC) t.memoryTempC = other.memoryTempC;
  if (!t.vrGfxTempC) t.vrGfxTempC = other.vrGfxTempC;
  if (!t.vrSocTempC) t.vrSocTempC = other.vrSocTempC;
  if (!t.vrMemTempC) t.vrMemTempC = other.vrMemTempC;
  if (!t.gpuClockMHz) t.gpuClockMHz = other.gpuClockMHz;
  if (!t.memClockMHz) t.memClockMHz = other.memClockMHz;
  if (!t.socClockMHz) t.socClockMHz = other.socClockMHz;
  if (!t.videoClockMHz) t.videoClockMHz = other.videoClockMHz;
  if (!t.dclkMHz) t.dclkMHz = other.dclkMHz;
  if (!t.voltageMv) t.voltageMv = other.voltageMv;
  if (!t.socVoltageMv) t.socVoltageMv = other.socVoltageMv;
  if (!t.memVoltageMv) t.memVoltageMv = other.memVoltageMv;
  if (!t.fanRpm) t.fanRpm = other.fanRpm;
  if (!t.throttled) t.throttled = other.throttled;
  if (!t.sampleCycles) t.sampleCycles = other.sampleCycles;
  if (!t.prochotCycles) t.prochotCycles = other.prochotCycles;
  if (!t.pptCycles) t.pptCycles = other.pptCycles;
  if (!t.socketThermalCycles) t.socketThermalCycles = other.socketThermalCycles;
  if (!t.vrThermalCycles) t.vrThermalCycles = other.vrThermalCycles;
  if (!t.hbmThermalCycles) t.hbmThermalCycles = other.hbmThermalCycles;
  if (!t.pcieReplayCount) t.pcieReplayCount = other.pcieReplayCount;
  if (!t.watts) t.watts = other.watts;
  if (!t.watts) t.watts = t.powerAverageWatts ? t.powerAverageWatts : t.powerInstantWatts;
  if (t.pstate.empty()) t.pstate = other.pstate;
  if (t.source.empty()) t.source = other.source;
}

}  // namespace aiz
