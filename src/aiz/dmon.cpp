#include "dmon.h"
#include "metrics/polling.h"
#include "dmon_columns.h"
#include "hw/nvidia_specs.h"
#include "metrics/intel_gpu.h"
#include "metrics/gpu_reader.h"

#include <aiz/config/config.h>
#include <aiz/metrics/units.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

#if defined(AI_Z_PLATFORM_WINDOWS)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace aiz::dmon {
namespace {

constexpr auto help = R"(Usage: ai-z dmon [options]

List all GPUs, then stream one row per selected GPU. Press Ctrl+C to stop.
CSV and noheader omit the initial GPU list.
A dash means the device did not report a reading.

  -i, --id LIST        GPU indices such as 0,2 (default: all)
  -d, --delay SEC      Seconds between samples (0.01 to 86400, default: 1)
  -c, --count N        Stop after N samples per selected GPU
  -s, --select GROUPS  Metric groups (default: puc, or use all)
                         p  Board power and GPU, memory and hotspot temperatures
                         u  GPU, memory controller, encoder, decoder, video, SM and DRM client activity
                         c  Memory and GPU clocks
                         m  VRAM used, total and percent occupied
                         t  PCIe RX, TX, total and estimate flag
                         e  Correctable, uncorrectable and deferred ECC errors
                         v  Throttling flag
                         f  Fan speed
                         b  P-state or policy, power limit, average and instant power, total energy
                         r  Cumulative power and thermal throttling durations
                         l  PCIe generation, lanes, replay count and BAR1 memory
                         a  JPEG, optical flow and video clock
                         h  AMD firmware sampling and throttling cycle counts
                         x  Voltages, regulator temperatures, SoC, fabric and DCLK clocks,
                            CPU-visible VRAM, GTT and PCIe capacity, load and status
                         i  Intel engines, execution units, memory bandwidth, free VRAM, Xe Link,
                            package power and energy, limits, temperatures and throttle reasons
                            engsrc=clients covers only readable Linux DRM clients
                            Set ZET_ENABLE_METRICS=1 for Intel EU profiling
                            On Linux you can also enable it in F4 > Sampling
                         q  Intel RAS errors, offline pages, ECC mode and device health
  -o, --options DT     Include local date (D), time (T) or both (DT)
      --format LIST    Combine csv, noheader and nounit with commas
      --csv            Shortcut for --format csv
  -h, --help           Show this help and exit

Examples:
  ai-z dmon -i 0 -s pucmt -d 0.5 -c 10
  ai-z dmon -o DT -s umt --csv > gpu.csv
)";

template <class T>
bool number(std::string_view value, T& result) {
  if (value.empty()) return false;
  const auto end = value.data() + value.size();
  const auto [ptr, ec] = std::from_chars(value.data(), end, result);
  return ec == std::errc{} && ptr == end;
}

template <class Accept>
bool list(std::string_view value, Accept accept) {
  for (;;) {
    const auto comma = value.find(',');
    if (!accept(value.substr(0, comma))) return false;
    if (comma == value.npos) return true;
    value.remove_prefix(comma + 1);
  }
}

std::string decimal(std::optional<double> value, int precision = 0, double scale = 1) {
  if (!value || !std::isfinite(*value)) return "-";
  std::ostringstream out;
  out << std::fixed << std::setprecision(precision) << *value * scale;
  return out.str();
}

std::string mebibytes(std::optional<std::uint64_t> bytes) {
  return bytes ? decimal(static_cast<double>(*bytes) / units::bytesPerMiB, 2) : "-";
}

std::string gpuDescription(const GpuInventory& inventory, unsigned index) {
  GpuDetails details;
  if (const auto* device = inventory.device(index)) {
#if defined(AI_Z_PLATFORM_LINUX)
    details = readDrmGpuDetails(inventory, index);
#else
    details.name = device->name;
    details.memoryGiB = static_cast<double>(device->dedicatedBytes) / (1ULL << 30);
#endif
    if (details.name.empty() || details.name == "N/A") {
      switch (device->vendor) {
        case GpuVendor::Nvidia: details.name = "NVIDIA GPU"; break;
        case GpuVendor::Amd: details.name = "AMD GPU"; break;
        case GpuVendor::Intel: details.name = "Intel GPU"; break;
        default: details.name = device->driver.empty() ? "Unknown GPU" : device->driver;
      }
      if (!device->pciSlotName.empty()) details.name += " (" + device->pciSlotName + ")";
    }
  } else {
    if (const auto specs = hw::readNvmlSpecs(index)) {
      details.name = specs->name;
      details.memoryGiB = static_cast<double>(specs->memoryBytes) / (1ULL << 30);
    }
    if (details.name.empty()) details.name = "NVIDIA GPU";
  }
  if (details.memoryGiB > 0) {
    auto size = decimal(details.memoryGiB, 1);
    if (size.ends_with(".0")) size.resize(size.size() - 2);
    details.name += " (" + size + " GiB)";
  }
  return details.name;
}

template <class T>
std::string integer(std::optional<T> value) {
  return value ? std::to_string(*value) : "-";
}

// Keep both output paths on the same field definitions. The CLI streams
// each field directly. The dashboard measures its columns across all GPUs.
void metricFields(std::string_view selected, const GpuTelemetrySnapshot& gpu, const auto& field,
                  bool fahrenheit = false) {
  const auto temperature = [&](int width, std::string_view name, std::optional<double> value) {
    if (value && fahrenheit) *value = *value * 1.8 + 32;
    field(width, name, fahrenheit ? "F" : "C", decimal(value));
  };
  for (char group : selected) {
    switch (group) {
      case 'p':
        field(6, "pwr", "W", decimal(gpu.watts, 1));
        temperature(5, "gtemp", gpu.tempC);
        temperature(5, "mtemp", gpu.memoryTempC);
        temperature(4, "hot", gpu.hotspotC);
        break;
      case 'u':
        field(4, "util", "%", decimal(gpu.utilPct));
        field(3, "mem", "%", decimal(gpu.memActivityPct));
        field(3, "enc", "%", decimal(gpu.encoderUtilPct));
        field(3, "dec", "%", decimal(gpu.decoderUtilPct));
        field(3, "vid", "%", decimal(gpu.videoActivityPct));
        field(3, "sm", "%", decimal(gpu.smActivePct));
        field(7, "clients", "%", decimal(gpu.clientBusyPct, 1));
        break;
      case 'c':
        field(5, "mclk", "MHz", integer(gpu.memClockMHz));
        field(5, "pclk", "MHz", integer(gpu.gpuClockMHz));
        break;
      case 'm': {
        field(7, "used", "MiB", decimal(gpu.vramUsedGiB, 0, 1024));
        field(7, "total", "MiB", decimal(gpu.vramTotalGiB, 0, 1024));
        field(5, "vram", "%", decimal(gpu.vramPercent(), 1));
        break;
      }
      case 't': {
        const auto total = gpu.pcieTotalGBps();
        field(9, "rxpci", units::mebibytesPerSecond, decimal(gpu.pcieRxMBps, 1));
        field(9, "txpci", units::mebibytesPerSecond, decimal(gpu.pcieTxMBps, 1));
        field(7, "pcie", "GB/s", decimal(total, 3));
        field(3, "est", "-", !total ? "-" : gpu.pcieEstimated ? "1" : "0");
        break;
      }
      case 'e':
        field(8, "ecc_cor", "count", integer(gpu.eccCorrectable));
        field(8, "ecc_unc", "count", integer(gpu.eccUncorrectable));
        field(8, "ecc_def", "count", integer(gpu.eccDeferred));
        break;
      case 'v':
        field(6, "throt", "-", integer(gpu.throttled));
        break;
      case 'f':
        field(4, "fan", "%", decimal(gpu.fanPct));
        field(6, "rpm", "RPM", integer(gpu.fanRpm));
        break;
      case 'b':
        // IGCL uses pstate for a textual throttle reason.
        field(6, "pstate", "-", gpu.source != "igcl" && !gpu.pstate.empty() ? gpu.pstate : "-");
        field(8, "limit", "W", decimal(gpu.powerLimitWatts, 3));
        field(8, "avgpwr", "W", decimal(gpu.powerAverageWatts, 3));
        field(8, "instpwr", "W", decimal(gpu.powerInstantWatts, 3));
        field(14, "energy", "mJ", integer(gpu.energyMilliJoules));
        break;
      case 'r':
        field(14, "pwrcap", "ns", integer(gpu.powerCapNs));
        field(14, "thermal", "ns", integer(gpu.thermalThrottleNs));
        field(14, "swtherm", "ns", integer(gpu.swThermalSlowdownNs));
        field(14, "hwtherm", "ns", integer(gpu.hwThermalSlowdownNs));
        field(14, "hwbrake", "ns", integer(gpu.hwPowerBrakeNs));
        break;
      case 'l':
        field(3, "gen", "-", integer(gpu.pcieLinkGen));
        field(5, "lanes", "-", integer(gpu.pcieLinkWidth));
        field(10, "replays", "count", integer(gpu.pcieReplayCount));
        field(10, "bar1", "MiB", mebibytes(gpu.bar1UsedBytes));
        field(10, "bar1total", "MiB", mebibytes(gpu.bar1TotalBytes));
        break;
      case 'a':
        field(4, "jpeg", "%", decimal(gpu.jpegUtilPct));
        field(3, "ofa", "%", decimal(gpu.ofaUtilPct));
        field(5, "vclk", "MHz", integer(gpu.videoClockMHz));
        break;
      case 'h':
        field(10, "samples", "cycles", integer(gpu.sampleCycles));
        field(10, "prochot", "cycles", integer(gpu.prochotCycles));
        field(10, "ppt", "cycles", integer(gpu.pptCycles));
        field(10, "socketthm", "cycles", integer(gpu.socketThermalCycles));
        field(10, "vrthm", "cycles", integer(gpu.vrThermalCycles));
        field(10, "hbmthm", "cycles", integer(gpu.hbmThermalCycles));
        break;
      case 'i':
        field(7, "compute", "%", decimal(gpu.computeUtilPct, 1));
        field(6, "render", "%", decimal(gpu.renderUtilPct, 1));
        field(5, "copy", "%", decimal(gpu.copyUtilPct, 1));
        field(7, "enhance", "%", decimal(gpu.mediaEnhancementUtilPct, 1));
        field(5, "3d", "%", decimal(gpu.threeDUtilPct, 1));
        field(5, "euact", "%", decimal(gpu.euActivePct, 1));
        field(7, "eustall", "%", decimal(gpu.euStallPct, 1));
        field(6, "euidle", "%", decimal(gpu.euIdlePct, 1));
        field(10, "memrd", "MB/s", decimal(gpu.memoryReadMBps, 1));
        field(10, "memwr", "MB/s", decimal(gpu.memoryWriteMBps, 1));
        field(5, "membw", "%", decimal(gpu.memoryBandwidthPct, 1));
        field(10, "xerx", "MB/s", decimal(gpu.xeLinkRxMBps, 1));
        field(10, "xetx", "MB/s", decimal(gpu.xeLinkTxMBps, 1));
        field(7, "pkgpwr", "W", decimal(gpu.packagePowerWatts, 1));
        field(14, "pkgmj", "mJ", integer(gpu.packageEnergyMilliJoules));
        field(7, "burst", "W", decimal(gpu.powerBurstWatts, 1));
        field(7, "peak", "W", decimal(gpu.powerPeakWatts, 1));
        temperature(5, "board", gpu.boardTempC);
        temperature(6, "vrtemp", gpu.regulatorTempC);
        field(12, "reason", "-", gpu.throttleReason.empty() ? "-" : gpu.throttleReason);
        field(7, "engsrc", "-", gpu.engineUtilPct.empty() ? "-" : gpu.source.ends_with("+fdinfo") ? "clients" : "device");
        field(7, "maxlim", "W", decimal(gpu.powerMaxLimitWatts, 1));
        field(7, "free", "MiB", decimal(gpu.vramFreeGiB(), 0, 1024));
        break;
      case 'q': {
        const auto ras = [&](std::string_view column, const char* key) {
          const auto it = gpu.rasErrors.find(key);
          field(12, column, "count", it == gpu.rasErrors.end() ? "-" : std::to_string(it->second));
        };
        ras("reset_cor", "reset_correctable");
        ras("reset_unc", "reset_uncorrectable");
        ras("prog_cor", "programming_correctable");
        ras("prog_unc", "programming_uncorrectable");
        ras("drv_cor", "driver_correctable");
        ras("drv_unc", "driver_uncorrectable");
        ras("comp_cor", "compute_correctable");
        ras("comp_unc", "compute_uncorrectable");
        ras("noncomp_cor", "non_compute_correctable");
        ras("noncomp_unc", "non_compute_uncorrectable");
        ras("noncomp_tot", "non_compute_total");
        ras("cache_cor", "cache_correctable");
        ras("cache_unc", "cache_uncorrectable");
        ras("cache_tot", "cache_total");
        ras("disp_cor", "display_correctable");
        ras("disp_unc", "display_uncorrectable");
        ras("scale_cor", "scale_correctable");
        ras("scale_unc", "scale_uncorrectable");
        ras("l3fab_cor", "l3_fabric_correctable");
        ras("l3fab_unc", "l3_fabric_uncorrectable");
        ras("pcie_cor", "pcie_correctable");
        ras("pcie_unc", "pcie_uncorrectable");
        ras("fabric_cor", "fabric_correctable");
        ras("fabric_unc", "fabric_uncorrectable");
        field(8, "offline", "pages", integer(gpu.offlineMemoryPages));
        field(6, "ecc_on", "-", integer(gpu.eccEnabled));
        field(8, "health", "-", gpu.deviceHealth.value_or("-"));
        ras("soc_cor", "soc_internal_correctable");
        ras("soc_unc", "soc_internal_uncorrectable");
        break;
      }
      case 'x': {
        field(5, "volt", "mV", integer(gpu.voltageMv));
        field(7, "socvolt", "mV", integer(gpu.socVoltageMv));
        field(7, "memvolt", "mV", integer(gpu.memVoltageMv));
        temperature(5, "vrgfx", gpu.vrGfxTempC);
        temperature(5, "vrsoc", gpu.vrSocTempC);
        temperature(5, "vrmem", gpu.vrMemTempC);
        field(6, "socclk", "MHz", integer(gpu.socClockMHz));
        field(5, "fclk", "MHz", integer(gpu.fabricClockMHz));
        field(5, "dclk", "MHz", integer(gpu.dclkMHz));
        field(7, "visused", "MiB", decimal(gpu.visibleVramUsedGiB, 0, 1024));
        field(8, "vistotal", "MiB", decimal(gpu.visibleVramTotalGiB, 0, 1024));
        field(7, "gtt", "MiB", decimal(gpu.gttUsedGiB, 0, 1024));
        field(8, "gtttotal", "MiB", decimal(gpu.gttTotalGiB, 0, 1024));
        field(6, "cap", "GB/s", decimal(gpu.pcieCapacityGBps(), 2));
        const auto load = pcieLoadPct(gpu);
        field(6, "link", "%", (load && estimatedPcieLoad(gpu) ? "~" : "") + decimal(load, 1));
        const auto status = gpu.pcieStatus();
        field(9, "pcie_mode", "-", status.empty() ? "-" : status);
        break;
      }
    }
  }
}

enum class Line { Headings, Units, Sample };

// Each column defines its heading, unit and value together so metric selection
// cannot put the data and headings in different orders.
std::string row(const Options& opts, Line line, const std::tm& stamp = {}, unsigned index = 0,
                const metrics::GpuTelemetry& gpu = {}) {
  std::ostringstream out;
  const bool header = line != Line::Sample;
  if (!opts.csv) out << (header ? "# " : "  ");
  bool first = true;
  auto field = [&](int width, std::string_view name, std::string_view unit, std::string_view value) {
    if (!first) out << (opts.csv ? ',' : ' ');
    first = false;
    if (!opts.csv) out << std::setw(width);
    if (line == Line::Headings) {
      out << name;
      if (opts.csv && opts.units && unit != "-" && unit != "Idx") out << '[' << unit << ']';
    } else {
      out << (header ? unit : value);
    }
  };
  char date[9]{}, time[9]{};
  if (opts.date) {
    if (!header) std::strftime(date, sizeof(date), "%Y%m%d", &stamp);
    field(8, "date", "YYYYMMDD", date);
  }
  if (opts.time) {
    if (!header) std::strftime(time, sizeof(time), "%H:%M:%S", &stamp);
    field(8, "time", "HH:MM:SS", time);
  }
  field(3, "gpu", "Idx", std::to_string(index));
  metricFields(opts.groups, gpu, field);
  return out.str() + '\n';
}

volatile std::sig_atomic_t interrupted = 0;
void stop(int) { interrupted = 1; }

std::tm localTime(std::time_t now) {
  std::tm stamp{};
#if defined(AI_Z_PLATFORM_WINDOWS)
  localtime_s(&stamp, &now);
#else
  localtime_r(&now, &stamp);
#endif
  return stamp;
}

}  // namespace

std::string sampleTime(std::chrono::system_clock::time_point now) {
  using namespace std::chrono;
  const auto secondsPart = floor<seconds>(now);
  const auto stamp = localTime(system_clock::to_time_t(secondsPart));
  const auto ms = duration_cast<milliseconds>(now - secondsPart).count();
  char text[32]{};
  std::snprintf(text, sizeof(text), "%02d:%02d:%02d.%03d", stamp.tm_hour, stamp.tm_min, stamp.tm_sec,
                static_cast<int>(ms));
  return text;
}

void recordReportedColumns(const GpuTelemetrySnapshot& gpu, std::set<std::string_view>& reported) {
  // Use the same missing-value rules as the table, including derived fields and counters.
  metricFields(groups, gpu, [&](int, std::string_view name, std::string_view, std::string_view value) {
    if (!value.empty() && value != "-") reported.insert(name);
  });
}

std::vector<Column> dashboardColumns(std::string_view selected, const GpuTelemetrySnapshot& gpu, bool fahrenheit) {
  std::vector<Column> result;
  const auto append = [&](int width, std::string_view name, std::string_view unit, std::string value) {
    result.push_back({width, name, unit, std::move(value)});
  };
  metricFields(selected, gpu, append, fahrenheit);
  return result;
}

std::string parse(std::span<const std::string_view> args, Options& opts) {
  for (std::size_t i = 0; i < args.size(); ++i) {
    const auto arg = args[i];
    if (arg == "--csv") {
      opts.csv = true;
      continue;
    }
    const auto eq = arg.find('=');
    const auto key = arg.substr(0, eq);
    std::string_view value;
    if (eq != arg.npos) value = arg.substr(eq + 1);
    else if (i + 1 < args.size()) value = args[++i];
    if (key == "-i" || key == "--id") {
      opts.ids.clear();
      if (value == "all") continue;
      const bool valid = list(value, [&](std::string_view token) {
        unsigned id;
        if (!number(token, id)) return false;
        if (std::ranges::find(opts.ids, id) == opts.ids.end()) opts.ids.push_back(id);
        return true;
      });
      if (!valid) return "Expected comma-separated GPU indices for --id";
    } else if (key == "-d" || key == "--delay" || key == "--interval") {
      double seconds;
      if (!number(value, seconds) || !std::isfinite(seconds) || seconds < 0.01 || seconds > 86400)
        return "Expected --delay between 0.01 and 86400 seconds";
      opts.delay = std::chrono::milliseconds(std::llround(seconds * 1000));
    } else if (key == "-c" || key == "--count") {
      if (!number(value, opts.count) || !opts.count) return "Expected a positive integer for --count";
    } else if (key == "-s" || key == "--select") {
      opts.groups.clear();
      for (char group : value == "all" ? groups : value) {
        if (groups.find(group) == groups.npos) return "Unknown metric group '" + std::string(1, group) + "'";
        if (opts.groups.find(group) == opts.groups.npos) opts.groups += group;
      }
      if (opts.groups.empty()) return "Expected metric groups for --select";
    } else if (key == "-o" || key == "--options") {
      if (value != "D" && value != "T" && value != "DT" && value != "TD") return "Expected D, T or DT for --options";
      opts.date = value.find('D') != value.npos;
      opts.time = value.find('T') != value.npos;
    } else if (key == "--format") {
      const bool valid = list(value, [&](std::string_view token) {
        if (token == "csv") opts.csv = true;
        else if (token == "noheader") opts.header = false;
        else if (token == "nounit") opts.units = false;
        else return false;
        return true;
      });
      if (!valid) return "Expected csv, noheader or nounit for --format";
    } else {
      return "Unknown option " + std::string(arg);
    }
  }
  return {};
}

int monitor(const Options& opts, const GpuInventory& inventory, const BeginPoll& beginPoll,
            std::ostream& out, std::ostream& error) {
  if (!inventory.size()) {
    error << "ai-z dmon: No GPUs detected.\n";
    return 1;
  }
  auto ids = opts.ids;
  if (ids.empty()) {
    for (unsigned i = 0; i < inventory.size(); ++i) ids.push_back(i);
  }
  for (auto id : ids) {
    if (id >= inventory.size()) {
      error << "ai-z dmon: GPU index " << id << " is unavailable (" << inventory.size() << " detected).\n";
      return 1;
    }
  }

  if (opts.header && !opts.csv) {
    const auto width = static_cast<int>(std::to_string(inventory.size() - 1).size());
    for (unsigned i = 0; i < inventory.size() && !interrupted; ++i) {
      out << "# GPU " << std::setw(width) << i << " = " << gpuDescription(inventory, i) << '\n';
      if (!out.flush()) return 1;
    }
    out << '\n';
  }

  using namespace std::chrono;
  auto next = steady_clock::now();
  const metrics::GpuTelemetry missing;
  std::size_t rows = 0;
  for (unsigned round = 0; !interrupted; ++round) {
    if (opts.header && (round == 0 || (opts.repeatHeader && !opts.csv && rows >= 20))) {
      out << row(opts, Line::Headings);
      if (opts.units && !opts.csv) out << row(opts, Line::Units);
      if (!out.flush()) return 1;
      rows = 0;
    }
    const auto stamp = opts.date || opts.time ? localTime(std::time(nullptr)) : std::tm{};
    const auto read = beginPoll();
    for (auto id : ids) {
      if (interrupted) break;
      const auto gpu = read(id);
      out << row(opts, Line::Sample, stamp, id, gpu ? *gpu : missing);
      ++rows;
    }
    if (!out.flush()) return 1;
    if (opts.count && round + 1 == opts.count) break;

    // Account for the time spent reading sensors. Skip missed deadlines.
    next = metrics::nextPoll(next, opts.delay);
    while (!interrupted && steady_clock::now() < next)
      std::this_thread::sleep_until(std::min(next, steady_clock::now() + 50ms));
  }
  return 0;
}

int run(int argc, char** argv) {
  std::vector<std::string_view> args;
  for (int i = 0; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "-h" || arg == "--help") {
      std::cout << help;
      return 0;
    }
    args.push_back(arg);
  }
  Options opts;
  if (auto message = parse(args, opts); !message.empty()) {
    std::cerr << "ai-z dmon: " << message << ". See 'ai-z dmon --help'.\n";
    return 1;
  }
#if defined(AI_Z_PLATFORM_WINDOWS)
  opts.repeatHeader = _isatty(_fileno(stdout)) != 0;
#else
  opts.repeatHeader = ::isatty(STDOUT_FILENO);
#endif
  interrupted = 0;
  const auto previous = std::signal(SIGINT, stop);
  const auto selected = [&](char group) { return opts.groups.find(group) != std::string::npos; };
  if (selected('i')) configureIntelEuProfiling(Config::load().intelEuProfiling);
  const auto inventory = detectBenchmarkGpus();
  metrics::GpuReader reader(inventory,
                            {.smActivity = selected('u'),
                             .pcieTraffic = selected('t') || selected('x'),
                             .intelBandwidth = selected('i'), .intelRas = selected('e') || selected('q'),
                             .intelEu = selected('i'),
                             .counters = {.power = selected('b'), .durations = selected('r'),
                                          .pcieLink = selected('l') || selected('x'), .media = selected('a'),
                                          .fan = selected('f'), .throttling = selected('v')}});
  const int result = monitor(opts, inventory, [&] { return reader.beginPoll(); }, std::cout, std::cerr);
  if (previous != SIG_ERR) std::signal(SIGINT, previous);
  return result;
}

}  // namespace aiz::dmon
