#include "dmon.h"
#include "hw/nvidia_specs.h"
#include "tui/ncurses_sampler.h"

#include <algorithm>
#include <charconv>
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

constexpr std::string_view groups = "pucmtevf";
constexpr auto help = R"(Usage: ai-z dmon [options]

List all GPUs, then stream one row per selected GPU. Press Ctrl+C to stop.
CSV and noheader omit the initial GPU list.
A dash means the device did not report a reading.

  -i, --id LIST        GPU indices such as 0,2 (default: all)
  -d, --delay SEC      Seconds between samples (0.01 to 86400, default: 1)
  -c, --count N        Stop after N samples per selected GPU
  -s, --select GROUPS  Metric groups (default: puc, or use all)
                         p  Board power and GPU, memory and hotspot temperatures
                         u  GPU, memory controller, encoder, decoder, video and SM activity
                         c  Memory and GPU clocks
                         m  VRAM used, total and percent occupied
                         t  PCIe RX, TX, total and estimate flag
                         e  Correctable, uncorrectable and deferred ECC errors
                         v  Throttling flag
                         f  Fan speed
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

enum class Line { Headings, Units, Sample };

// Each column defines its heading, unit and value together so metric selection
// cannot put the data and headings in different orders.
std::string row(const Options& opts, Line line, const std::tm& stamp = {}, unsigned index = 0,
                const ncurses::GpuTelemetry& gpu = {}) {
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
  for (char group : opts.groups) {
    switch (group) {
      case 'p':
        field(6, "pwr", "W", decimal(gpu.watts, 1));
        field(5, "gtemp", "C", decimal(gpu.tempC));
        field(5, "mtemp", "C", decimal(gpu.memoryTempC));
        field(4, "hot", "C", decimal(gpu.hotspotC));
        break;
      case 'u':
        field(4, "util", "%", decimal(gpu.utilPct));
        field(3, "mem", "%", decimal(gpu.memActivityPct));
        field(3, "enc", "%", decimal(gpu.encoderUtilPct));
        field(3, "dec", "%", decimal(gpu.decoderUtilPct));
        field(3, "vid", "%", decimal(gpu.videoActivityPct));
        field(3, "sm", "%", decimal(gpu.smActivePct));
        break;
      case 'c':
        field(5, "mclk", "MHz", integer(gpu.memClockMHz));
        field(5, "pclk", "MHz", integer(gpu.gpuClockMHz));
        break;
      case 'm': {
        field(7, "used", "MiB", decimal(gpu.vramUsedGiB, 0, 1024));
        field(7, "total", "MiB", decimal(gpu.vramTotalGiB, 0, 1024));
        const auto total = gpu.vramTotalGiB.value_or(0);
        field(5, "vram", "%", total > 0 && std::isfinite(total) ? decimal(gpu.vramUsedGiB, 1, 100 / total) : "-");
        break;
      }
      case 't': {
        const auto total = gpu.pcieTotalGBps();
        field(9, "rxpci", "MiB/s", decimal(gpu.pcieRxMBps, 1));
        field(9, "txpci", "MiB/s", decimal(gpu.pcieTxMBps, 1));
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
    }
  }
  return out.str() + '\n';
}

volatile std::sig_atomic_t interrupted = 0;
void stop(int) { interrupted = 1; }

}  // namespace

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

int monitor(const Options& opts, const GpuInventory& inventory, const ReadGpu& read,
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
  const ncurses::GpuTelemetry missing;
  std::size_t rows = 0;
  for (unsigned round = 0; !interrupted; ++round) {
    if (opts.header && (round == 0 || (opts.repeatHeader && !opts.csv && rows >= 20))) {
      out << row(opts, Line::Headings);
      if (opts.units && !opts.csv) out << row(opts, Line::Units);
      if (!out.flush()) return 1;
      rows = 0;
    }
    std::tm stamp{};
    if (opts.date || opts.time) {
      const auto now = std::time(nullptr);
#if defined(AI_Z_PLATFORM_WINDOWS)
      localtime_s(&stamp, &now);
#else
      localtime_r(&now, &stamp);
#endif
    }
    for (auto id : ids) {
      if (interrupted) break;
      const auto gpu = read(id);
      out << row(opts, Line::Sample, stamp, id, gpu ? *gpu : missing);
      ++rows;
    }
    if (!out.flush()) return 1;
    if (opts.count && round + 1 == opts.count) break;

    // Account for the time spent reading sensors. Skip missed deadlines.
    next += opts.delay;
    const auto done = steady_clock::now();
    if (next < done) next = done;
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
  const auto inventory = detectBenchmarkGpus();
  ncurses::GpuReader reader(inventory.nvmlCount, inventory.drm,
                            {.smActivity = opts.groups.find('u') != std::string::npos,
                             .pcieTraffic = opts.groups.find('t') != std::string::npos,
                             .pcieLink = false});
  const int result = monitor(opts, inventory, [&](unsigned id) { return reader.read(id); }, std::cout, std::cerr);
  if (previous != SIG_ERR) std::signal(SIGINT, previous);
  return result;
}

}  // namespace aiz::dmon
