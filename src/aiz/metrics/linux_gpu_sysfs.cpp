#include <aiz/metrics/linux_gpu_sysfs.h>

#include <aiz/metrics/amd_rocm_smi.h>
#include "intel_gpu.h"

#if defined(AI_Z_PLATFORM_LINUX)
#include "amd_pcie.h"
#include "linux_gpu_files.h"
#include "amd_smi.h"
#include <cstdio>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <thread>
#include <utility>
#include <sstream>

namespace fs = std::filesystem;

namespace aiz {

namespace {

using sysfs::readTextFile;
using sysfs::readU64;

static std::optional<double> readDouble(const fs::path& p) {
  const auto s = readTextFile(p);
  if (!s) return std::nullopt;
  try {
    std::size_t end = 0;
    const auto value = std::stod(*s, &end);
    if (end == s->size()) return value;
    return std::nullopt;
  } catch (...) {
    return std::nullopt;
  }
}

static GpuVendor vendorFromHex(const std::string& v) {
  // Expected forms: "0x10de", "0x1002", "0x8086".
  std::string s = v;
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (s == "0x10de") return GpuVendor::Nvidia;
  if (s == "0x1002" || s == "0x1022") return GpuVendor::Amd;   // 0x1002 is AMD GPU; keep 0x1022 as lenient AMD.
  if (s == "0x8086") return GpuVendor::Intel;
  return GpuVendor::Unknown;
}

static std::optional<std::string> readDriverFromUevent(const fs::path& devPath) {
  std::ifstream f(devPath / "uevent");
  if (!f) return std::nullopt;
  std::string line;
  while (std::getline(f, line)) {
    if (line.rfind("DRIVER=", 0) == 0) {
      return line.substr(std::string("DRIVER=").size());
    }
  }
  return std::nullopt;
}

static std::optional<std::string> readPciSlotFromUevent(const fs::path& devPath) {
  std::ifstream f(devPath / "uevent");
  if (!f) return std::nullopt;
  std::string line;
  while (std::getline(f, line)) {
    if (line.rfind("PCI_SLOT_NAME=", 0) == 0) {
      return line.substr(std::string("PCI_SLOT_NAME=").size());
    }
  }
  return std::nullopt;
}

static bool isDisplayClass(const fs::path& devPath) {
  const auto cls = readTextFile(devPath / "class");
  if (!cls) return true;  // be permissive
  // PCI class: 0x03xxxx = display controller.
  return cls->rfind("0x03", 0) == 0;
}

static bool isCardNodeName(const std::string& name) {
  if (name.size() <= 4 || name.rfind("card", 0) != 0) return false;
  return std::all_of(name.begin() + 4, name.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

static bool isVirtualGpuDriver(const std::string& driver) {
  return driver == "bochs-drm" || driver == "qxl" || driver == "virtio_gpu" ||
         driver == "vmwgfx" || driver == "vboxvideo";
}

static std::optional<fs::path> findHwmonDir(const fs::path& devPath) {
  const fs::path hw = devPath / "hwmon";
  std::error_code ec;
  if (!fs::exists(hw, ec) || ec) return std::nullopt;
  for (fs::directory_iterator entIt(hw, ec), end; !ec && entIt != end; entIt.increment(ec)) {
    const auto& ent = *entIt;
    if (ent.is_directory(ec)) return ent.path();
  }
  return std::nullopt;
}

static void fillTempPowerFromHwmon(const fs::path& devPath, LinuxGpuTelemetry& t) {
  const auto hw = findHwmonDir(devPath);
  if (!hw) return;

  // Temperature is typically millidegrees C.
  if (!t.tempC) {
    if (const auto tempMilli = readU64(*hw / "temp1_input")) {
      t.tempC = static_cast<double>(*tempMilli) / 1000.0;
    } else {
      std::optional<double> fallback;
      std::error_code ec;
      for (fs::directory_iterator entIt(*hw, ec), end; !ec && entIt != end; entIt.increment(ec)) {
        const auto& ent = *entIt;
        if (!ent.is_regular_file(ec)) continue;
        const auto name = ent.path().filename().string();
        if (name.size() <= 10 || name.rfind("temp", 0) != 0 || name.substr(name.size() - 6) != "_input") continue;

        const auto tempMilli = readU64(ent.path());
        if (!tempMilli) continue;
        const double tempC = static_cast<double>(*tempMilli) / 1000.0;
        if (tempC <= 0.0 || tempC >= 200.0) continue;
        if (!fallback) fallback = tempC;

        const auto stem = name.substr(0, name.size() - 6);
        auto label = readTextFile(*hw / (stem + "_label")).value_or(std::string{});
        std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) {
          return static_cast<char>(std::tolower(c));
        });
        if (label == "pkg" || label == "gpu" || label == "edge") {
          t.tempC = tempC;
          break;
        }
      }
      if (!t.tempC) t.tempC = fallback;
    }
  }

  // Power is typically microwatts.
  if (!t.watts) {
    if (const auto pUw = readU64(*hw / "power1_average")) {
      t.watts = static_cast<double>(*pUw) / 1'000'000.0;
    } else if (const auto pUw2 = readU64(*hw / "power1_input")) {
      t.watts = static_cast<double>(*pUw2) / 1'000'000.0;
    }
  }
}

static std::string amdProductName(const fs::path& path) {
  if (const auto name = readTextFile(path / "product_name")) return *name;
  const auto device = readU64(path / "device");
  const auto revision = readU64(path / "revision");
  if (!device || !revision) return {};
  // Distributions ship the same device/revision database as libdrm.
  std::ifstream ids("/usr/share/libdrm/amdgpu.ids");
  for (std::string line; std::getline(ids, line);) {
    unsigned id, rev;
    int offset = 0;
    if (std::sscanf(line.c_str(), "%x, %x, %n", &id, &rev, &offset) == 2 &&
        offset > 0 && id == *device && rev == *revision) return line.substr(offset);
  }
  return {};
}

static void fillAmdTelemetry(const fs::path& devPath, LinuxGpuTelemetry& t) {
  if (t.source.empty()) t.source = "amdgpu-sysfs";
  if (!t.utilPct) {
    if (auto n = readU64(devPath / "gpu_busy_percent"); n && *n <= 100) t.utilPct = *n;
  }
  if (!t.memActivityPct) {
    if (auto n = readU64(devPath / "mem_busy_percent"); n && *n <= 100) t.memActivityPct = *n;
  }
  if (!t.videoActivityPct) {
    if (auto n = readU64(devPath / "vcn_busy_percent"); n && *n <= 100) t.videoActivityPct = *n;
  }
  if (!t.pcieReplayCount) {
    if (auto n = readU64(devPath / "pcie_replay_count"); n && *n != UINT64_MAX) t.pcieReplayCount = *n;
  }
  const auto memory = [&](const char* file, std::optional<double>& value) {
    if (!value) {
      if (const auto n = readU64(devPath / file); n && *n != UINT64_MAX) value = static_cast<double>(*n) / (1ULL << 30);
    }
  };
  memory("mem_info_vram_used", t.vramUsedGiB);
  memory("mem_info_vram_total", t.vramTotalGiB);
  memory("mem_info_vis_vram_used", t.visibleVramUsedGiB);
  memory("mem_info_vis_vram_total", t.visibleVramTotalGiB);
  memory("mem_info_gtt_used", t.gttUsedGiB);
  memory("mem_info_gtt_total", t.gttTotalGiB);
  if (t.pstate.empty()) t.pstate = readTextFile(devPath / "power_dpm_force_performance_level").value_or("");

  if (!t.eccCorrectable || !t.eccUncorrectable || !t.eccDeferred) {
    std::ifstream errors(devPath / "ras/umc_err_count");
    std::string key;
    std::uint64_t count;
    while (errors >> key >> count) {
      if (count == UINT64_MAX) continue;
      if (key == "ce:" && !t.eccCorrectable) t.eccCorrectable = count;
      if (key == "ue:" && !t.eccUncorrectable) t.eccUncorrectable = count;
      if (key == "de:" && !t.eccDeferred) t.eccDeferred = count;
    }
  }
  if (const auto hw = findHwmonDir(devPath)) {
    for (int i = 1; i <= 3; ++i) {
      const auto stem = "temp" + std::to_string(i);
      const auto label = readTextFile(*hw / (stem + "_label"));
      auto* value = label == "junction" ? &t.hotspotC : label == "mem" ? &t.memoryTempC :
                    label == "edge" || (!label && i == 1) ? &t.tempC : nullptr;
      if (value && !*value) {
        if (const auto n = readU64(*hw / (stem + "_input")); n && *n < 200000) *value = *n / 1000.0;
      }
    }
    const auto power = [&](const char* file, std::optional<double>& value) {
      if (value) return;
      if (const auto n = readU64(*hw / file); n && *n != UINT64_MAX) value = *n / 1e6;
    };
    power("power1_cap", t.powerLimitWatts);
    power("power1_average", t.powerAverageWatts);
    power("power1_input", t.powerInstantWatts);
    if (!t.energyMilliJoules) {
      if (const auto n = readU64(*hw / "energy1_input"); n && *n != UINT64_MAX)
        t.energyMilliJoules = *n / 1000;  // hwmon uses microjoules.
    }
    if (!t.fanRpm) {
      if (const auto n = readU64(*hw / "fan1_input"); n && *n < UINT32_MAX) t.fanRpm = *n;
    }
    const auto pwm = readU64(*hw / "pwm1");
    const auto maxPwm = readU64(*hw / "pwm1_max");
    if (pwm && maxPwm && *maxPwm && *pwm <= *maxPwm) t.fanPct = 100.0 * *pwm / *maxPwm;
    if (!t.voltageMv && readTextFile(*hw / "in0_label") == "vddgfx") {
      if (const auto n = readU64(*hw / "in0_input"); n && *n < UINT16_MAX) t.voltageMv = *n;
    }
    if (!t.gpuClockMHz) {
      if (const auto n = readU64(*hw / "freq1_input"); n && *n / 1000000 < UINT32_MAX) t.gpuClockMHz = *n / 1000000;
    }
    if (!t.memClockMHz) {
      if (const auto n = readU64(*hw / "freq2_input"); n && *n / 1000000 < UINT32_MAX) t.memClockMHz = *n / 1000000;
    }
  }
  if (!t.watts) t.watts = t.powerAverageWatts ? t.powerAverageWatts : t.powerInstantWatts;
}

// Keep idle and hwmon baselines by file. Directory iteration order can change
// between samples, and two readers may poll the same device independently.
static void fillIntelSysfs(const LinuxGpuDevice& device, LinuxGpuTelemetry& t, IntelGpuSampler& sampler) {
  const fs::path path(device.sysfsDevicePath);
  if (path.empty()) return;
  const auto previous = std::exchange(sampler.sysfs, {});
  const auto rate = [&](const fs::path& file, std::uint64_t value) -> std::optional<double> {
    using namespace std::chrono;
    const auto now = static_cast<std::uint64_t>(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
    sampler.sysfs[file.string()] = {now, value};
    const auto it = previous.find(file.string());
    if (it == previous.end() || now <= it->second.time || value < it->second.value) return {};
    return static_cast<double>(value - it->second.value) / (now - it->second.time);
  };

  if (!t.utilPct) {
    for (const auto* name : {"gt_busy_percent", "gt/gt0/rps_busy_percent", "gt/gt0/busy_percent"}) {
      if (const auto u = readDouble(path / name); u && *u >= 0 && *u <= 100) {
        t.utilPct = *u;
        break;
      }
    }
  }
  const auto clock = [&](const fs::path& file, std::optional<unsigned>& mhz) {
    if (const auto n = readU64(file); n && *n < UINT32_MAX && (!mhz || *n > *mhz)) mhz = *n;
  };
  if (!t.gpuClockMHz) {
    clock(path / "gt/gt0/rps_act_freq_mhz", t.gpuClockMHz);
    if (!device.drmCard.empty()) {
      const auto card = path / "drm" / device.drmCard;
      clock(card / "gt/gt0/rps_act_freq_mhz", t.gpuClockMHz);
      if (!t.gpuClockMHz) clock(card / "gt_act_freq_mhz", t.gpuClockMHz);
    }
  }
  std::optional<bool> throttled;
  unsigned reasons = 0;
  constexpr const char* flags[] = {"pl1", "pl2", "pl4", "thermal", "prochot", "ratl", "vr_tdc", "vr_thermalert"};
  const auto readThrottle = [&](const fs::path& dir, const std::string& status, const std::string& prefix) {
    if (auto n = readU64(dir / status); n && *n <= 1) {
      throttled = throttled.value_or(false) || *n;
      if (*n) {
        for (unsigned i = 0; i < std::size(flags); ++i) {
          if (readU64(dir / (prefix + flags[i])) == 1) reasons |= 1U << i;
        }
      }
    }
  };
  if (device.driver == "i915" && !device.drmCard.empty() && !t.throttled) {
    std::error_code ec;
    for (fs::directory_iterator gtIt(path / "drm" / device.drmCard / "gt", ec), end; !ec && gtIt != end; gtIt.increment(ec)) {
      const auto& gt = *gtIt;
      if (gt.path().filename().string().starts_with("gt"))
        readThrottle(gt.path(), "throttle_reason_status", "throttle_reason_");
    }
  }
  if (device.driver == "xe" && (!t.utilPct || !t.gpuClockMHz || !t.videoClockMHz || !t.throttled)) {
    std::optional<double> busiest;
    std::optional<unsigned> gpuClock, mediaClock;
    std::error_code ec;
    for (fs::directory_iterator tileIt(path, ec), end; !ec && tileIt != end; tileIt.increment(ec)) {
      const auto& tile = *tileIt;
      if (!tile.path().filename().string().starts_with("tile")) continue;
      for (fs::directory_iterator gtIt(tile.path(), ec); !ec && gtIt != end; gtIt.increment(ec)) {
        const auto& gt = *gtIt;
        if (!gt.path().filename().string().starts_with("gt")) continue;
        const auto freq = gt.path() / "freq0";
        const auto type = readTextFile(gt.path() / "type");
        const auto engines = gt.path() / "engines";
        const bool media = type == "media" || (!type &&
            (fs::exists(engines / "vcs", ec) || fs::exists(engines / "vecs", ec)) &&
            !fs::exists(engines / "rcs", ec) && !fs::exists(engines / "ccs", ec));
        if (media ? !t.videoClockMHz : !t.gpuClockMHz)
          clock(freq / "act_freq", media ? mediaClock : gpuClock);
        if (!t.throttled && !media) readThrottle(freq / "throttle", "status", "reason_");
        if (t.utilPct) continue;
        const auto file = gt.path() / "gtidle/idle_residency_ms";
        const auto idle = readU64(file);
        if (!idle || *idle == UINT64_MAX) continue;
        if (const auto delta = rate(file, *idle)) {
          const double busy = std::clamp(100.0 * (1.0 - *delta * 1000), 0.0, 100.0);
          if (!busiest || busy > *busiest) busiest = busy;
        }
      }
    }
    if (!t.utilPct) t.utilPct = busiest;
    if (!t.gpuClockMHz) t.gpuClockMHz = gpuClock;
    if (!t.videoClockMHz) t.videoClockMHz = mediaClock;
  }
  if (throttled) {
    t.throttled = throttled;
    if (!*throttled) t.throttleReason = "none";
    for (unsigned i = 0; i < std::size(flags); ++i) {
      if (!(reasons & (1U << i))) continue;
      if (!t.throttleReason.empty()) t.throttleReason += '+';
      t.throttleReason += i < 3 ? "PL" + std::string(flags[i] + 2) : flags[i];
    }
  }
  const auto memory = [&](const char* name, std::optional<double>& dst) {
    if (dst) return;
    if (auto n = readU64(path / name); n && *n != UINT64_MAX) dst = static_cast<double>(*n) / (1ULL << 30);
  };
  memory("mem_info_vram_used", t.vramUsedGiB);
  memory("mem_info_vram_total", t.vramTotalGiB);
  if (!t.pcieLinkGen || !t.pcieLinkWidth) {
    if (auto link = readSysfsPcieLink(path, false)) {
      t.pcieLinkGen = link->generation;
      t.pcieLinkWidth = link->width;
    }
  }
  if (const auto hw = findHwmonDir(path)) {
    for (int i = 1; i <= 3; ++i) {
      const auto stem = "temp" + std::to_string(i);
      const auto label = readTextFile(*hw / (stem + "_label"));
      auto* dst = label == "vram" || label == "mem" ? &t.memoryTempC :
                  label == "gpu" || label == "pkg" || (!label && i == 1) ? &t.tempC : nullptr;
      if (dst && !*dst) {
        if (auto n = readU64(*hw / (stem + "_input")); n && *n < 200000) *dst = *n / 1000.0;
      }
    }
    if (!t.fanRpm) {
      if (auto n = readU64(*hw / "fan1_input"); n && *n < UINT32_MAX) t.fanRpm = *n;
    }
    if (!t.voltageMv) {
      if (auto n = readU64(*hw / "in0_input"); n && *n < UINT16_MAX) t.voltageMv = *n;
    }
    for (int i = 1; i <= 2; ++i) {
      const auto suffix = std::to_string(i);
      const auto power = "power" + suffix;
      const auto energy = "energy" + suffix;
      const auto label = readTextFile(*hw / (power + "_label"));
      if (label == "card" || (!label && i == 1)) {
        const auto watts = [&](const char* field, std::optional<double>& dst) {
          if (dst) return;
          if (auto n = readU64(*hw / (power + field)); n && *n != UINT64_MAX) dst = *n / 1e6;
        };
        watts("_average", t.powerAverageWatts);
        watts("_input", t.powerInstantWatts);
        watts("_max", t.powerLimitWatts);
        watts("_cap", t.powerLimitWatts);
        watts("_crit", t.powerPeakWatts);
      }
      auto domain = readTextFile(*hw / (energy + "_label"));
      if (!domain) domain = label;
      const bool package = domain == "pkg";
      if (!package && domain != "card" && (domain || i != 1)) continue;
      auto& mj = package ? t.packageEnergyMilliJoules : t.energyMilliJoules;
      auto& avg = package ? t.packagePowerWatts : t.powerAverageWatts;
      if (mj) continue;
      const auto file = *hw / (energy + "_input");
      if (auto n = readU64(file); n && *n != UINT64_MAX) {
        mj = *n / 1000;
        if (!avg) avg = rate(file, *n);
      }
    }
  }
  if (!t.watts) t.watts = t.powerAverageWatts ? t.powerAverageWatts : t.powerInstantWatts;
}

}  // namespace

std::optional<LinuxGpuTelemetry> sampleIntelGpu(const LinuxGpuDevice& device, IntelGpuSampler* sampler,
                                                IntelReadOptions options) {
  IntelGpuSampler once;
  auto& state = sampler ? *sampler : once;
  auto pci = device.pciSlotName;
  if (pci.empty() && !device.sysfsDevicePath.empty()) pci = readPciSlotFromUevent(device.sysfsDevicePath).value_or("");
  const auto sample = [&]() {
    LinuxGpuTelemetry t;
    fillIntelSysman(pci, t, state, options);
    fillIntelSysfs(device, t, state);
    std::error_code ec;
    if (options.engines && !state.hasEngines && !pci.empty() && fs::exists("/dev/dri", ec))
      state.drm.read(pci, t);
    else
      state.drm = {};
    return t;
  };
  auto t = sample();
  // Snapshot and Python callers have no preceding poll for delta counters.
  if (!sampler && state.primed()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    t = sample();
  }
  if (t.source.empty()) {
    if (!t.utilPct && !t.vramUsedGiB && !t.vramTotalGiB && !t.watts && !t.tempC && !t.memoryTempC &&
        !t.gpuClockMHz && !t.videoClockMHz && !t.voltageMv && !t.throttled && !t.fanRpm && !t.pcieLinkGen &&
        !t.energyMilliJoules && !t.packageEnergyMilliJoules && !t.powerLimitWatts && !t.powerPeakWatts &&
        t.engineUtilPct.empty()) return {};
    t.source = (device.driver.empty() ? "intel" : device.driver) + std::string("-sysfs");
  }
  if (!state.drm.rates.empty() && !t.engineUtilPct.empty()) t.source += "+fdinfo";
  if (t.name.empty()) t.name = device.name;
  return t;
}

LinuxGpuTelemetry sampleAmdGpu(const LinuxGpuDevice& device, AmdPcieSampler* sampler, bool traffic) {
  auto t = readAmdSmi(device.pciSlotName);
  // Never borrow telemetry from another card when the BDF doesn't match.
  if (!device.pciSlotName.empty() &&
      (!t.utilPct || !t.vramUsedGiB || !t.vramTotalGiB || !t.watts || !t.tempC)) {
    if (auto legacy = readRocmSmiTelemetryForPciBusId(device.pciSlotName)) fillMissingAmdSensors(t, *legacy);
  }
  if (t.name.empty() || t.name == "N/A") t.name = device.name;
  fillAmdTelemetry(device.sysfsDevicePath, t);
  AmdPcieSampler once;
  using Traffic = AmdPcieSampler::Traffic;
  const auto mode = !traffic ? Traffic::Skip : sampler ? Traffic::Async : Traffic::Wait;
  const auto reading = (sampler ? *sampler : once).sample(device.sysfsDevicePath, &t, mode);
  const fs::path path(device.sysfsDevicePath);
  if (!t.gpuClockMHz) t.gpuClockMHz = sysfs::readDpmClocks(path / "pp_dpm_sclk").active;
  if (!t.memClockMHz) t.memClockMHz = sysfs::readDpmClocks(path / "pp_dpm_mclk").active;
  if (!t.videoClockMHz) t.videoClockMHz = sysfs::readDpmClocks(path / "pp_dpm_vclk").active;
  if (!t.dclkMHz) t.dclkMHz = sysfs::readDpmClocks(path / "pp_dpm_dclk").active;
  if (!t.socClockMHz) t.socClockMHz = sysfs::readDpmClocks(path / "pp_dpm_socclk").active;
  if (!t.fabricClockMHz) t.fabricClockMHz = sysfs::readDpmClocks(path / "pp_dpm_fclk").active;
  if (reading.link) {
    t.pcieLinkGen = reading.link->generation;
    t.pcieLinkWidth = reading.link->width;
  }
  if (reading.estimated) {
    t.pcieRxMBps = reading.estimated->rxMBps;
    t.pcieTxMBps = reading.estimated->txMBps;
    t.pcieEstimated = true;
    t.pcieCombinedGBps.reset();
  } else if (reading.combinedGBps) {
    t.pcieCombinedGBps = reading.combinedGBps;
  } else {
    t.pciePermissionDenied = reading.permissionDenied;
    if (reading.permissionDenied) t.pcieTrafficNote = "Permission denied";
    else if (reading.sampling) t.pcieTrafficNote = "Sampling";
    else if (reading.readFailed) t.pcieTrafficNote = "Counter read failed";
    else t.pcieTrafficNote = "No traffic counters";
  }
  return t;
}

std::vector<LinuxGpuDevice> enumerateLinuxGpus() {
  std::vector<LinuxGpuDevice> out;

  const fs::path drm("/sys/class/drm");
  std::error_code ec;
  if (!fs::exists(drm, ec) || ec) return out;

  // Collect cardN entries.
  std::vector<std::pair<unsigned int, fs::path>> cards;
  for (fs::directory_iterator entIt(drm, ec), end; !ec && entIt != end; entIt.increment(ec)) {
    const auto& ent = *entIt;
    const auto name = ent.path().filename().string();
    if (!isCardNodeName(name)) continue;
    try {
      const unsigned int idx = static_cast<unsigned int>(std::stoul(name.substr(4)));
      cards.emplace_back(idx, ent.path());
    } catch (...) {
      continue;
    }
  }

  std::sort(cards.begin(), cards.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

  unsigned int stable = 0;
  for (const auto& [cardIdx, cardPath] : cards) {
    (void)cardIdx;
    const fs::path devPath = cardPath / "device";
    if (!fs::exists(devPath, ec) || ec) continue;
    if (!isDisplayClass(devPath)) continue;

    LinuxGpuDevice d;
    d.index = stable++;
    d.drmCard = cardPath.filename().string();
    d.sysfsDevicePath = devPath.string();
    d.pciSlotName = readPciSlotFromUevent(devPath).value_or(std::string{});

    if (const auto vend = readTextFile(devPath / "vendor")) {
      d.vendor = vendorFromHex(*vend);
    }

    d.driver = readDriverFromUevent(devPath).value_or(std::string{});
    if (d.vendor == GpuVendor::Amd) d.name = amdProductName(devPath);

    out.push_back(std::move(d));
  }

  const bool hasPhysicalGpu = std::any_of(out.begin(), out.end(), [](const LinuxGpuDevice& d) {
    return !isVirtualGpuDriver(d.driver);
  });
  if (hasPhysicalGpu) {
    out.erase(std::remove_if(out.begin(), out.end(), [](const LinuxGpuDevice& d) {
      return isVirtualGpuDriver(d.driver);
    }), out.end());
  }

  for (unsigned int index = 0; index < out.size(); ++index) {
    out[index].index = index;
  }

  return out;
}

unsigned int linuxGpuCount() {
  return static_cast<unsigned int>(enumerateLinuxGpus().size());
}

std::optional<LinuxGpuTelemetry> readLinuxGpuTelemetry(unsigned int index) {
  return readLinuxGpuTelemetry(enumerateLinuxGpus(), index);
}

std::optional<LinuxGpuTelemetry> readLinuxGpuTelemetry(const std::vector<LinuxGpuDevice>& gpus, unsigned int index) {
  if (index >= gpus.size()) return std::nullopt;

  const fs::path devPath(gpus[index].sysfsDevicePath);
  LinuxGpuTelemetry t;

  // Vendor-specific probes (best-effort).
  if (gpus[index].vendor == GpuVendor::Amd || gpus[index].driver == "amdgpu") {
    return sampleAmdGpu(gpus[index], nullptr);
  } else if (gpus[index].vendor == GpuVendor::Intel || gpus[index].driver == "i915" || gpus[index].driver == "xe") {
    return sampleIntelGpu(gpus[index], nullptr);
  } else {
    // Unknown vendor: still try generic temp/power from hwmon.
    t.source = "sysfs";
    fillTempPowerFromHwmon(devPath, t);
  }

  const bool any = t.utilPct || t.vramUsedGiB || t.vramTotalGiB || t.watts || t.tempC || !t.pstate.empty();
  if (!any) return std::nullopt;
  return t;
}

}  // namespace aiz

#else

namespace aiz {

std::vector<LinuxGpuDevice> enumerateLinuxGpus() { return {}; }
unsigned int linuxGpuCount() { return 0; }
std::optional<LinuxGpuTelemetry> readLinuxGpuTelemetry(unsigned int) { return std::nullopt; }
std::optional<LinuxGpuTelemetry> readLinuxGpuTelemetry(const std::vector<LinuxGpuDevice>&, unsigned int) {
  return std::nullopt;
}

}  // namespace aiz

#endif
