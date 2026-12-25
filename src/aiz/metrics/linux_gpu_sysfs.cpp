#include <aiz/metrics/linux_gpu_sysfs.h>

#include <aiz/metrics/amd_rocm_smi.h>
#include <aiz/metrics/intel_level_zero.h>

#if defined(AI_Z_PLATFORM_LINUX)
#include "amd_pcie.h"
#include "amd_smi.h"
#include <cstdio>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace aiz {

namespace {

static std::optional<std::string> readTextFile(const fs::path& p) {
  std::ifstream f(p);
  if (!f) return std::nullopt;
  std::string s;
  std::getline(f, s);
  if (!f && s.empty()) return std::nullopt;
  // Trim trailing whitespace/newline.
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
  // Trim leading spaces.
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
  if (s.empty()) return std::nullopt;
  return s;
}

static std::optional<std::uint64_t> readU64(const fs::path& p) {
  const auto s = readTextFile(p);
  if (!s) return std::nullopt;
  try {
    std::size_t idx = 0;
    const std::uint64_t v = std::stoull(*s, &idx, 0);
    if (idx != s->size() || s->front() == '-') return std::nullopt;
    return v;
  } catch (...) {
    return std::nullopt;
  }
}

static std::optional<double> readDouble(const fs::path& p) {
  const auto s = readTextFile(p);
  if (!s) return std::nullopt;
  try {
    return std::stod(*s);
  } catch (...) {
    return std::nullopt;
  }
}

static std::optional<fs::path> firstExisting(const std::vector<fs::path>& paths) {
  for (const auto& p : paths) {
    std::error_code ec;
    if (fs::exists(p, ec) && !ec) return p;
  }
  return std::nullopt;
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
  for (const auto& ent : fs::directory_iterator(hw, ec)) {
    if (ec) break;
    if (ent.is_directory()) return ent.path();
  }
  return std::nullopt;
}

static void fillTempPowerFromHwmon(const fs::path& devPath, LinuxGpuTelemetry& t, bool readTemp = true) {
  const auto hw = findHwmonDir(devPath);
  if (!hw) return;

  // Temperature is typically millidegrees C.
  if (readTemp && !t.tempC) {
    if (const auto tempMilli = readU64(*hw / "temp1_input")) {
      t.tempC = static_cast<double>(*tempMilli) / 1000.0;
    } else {
      std::optional<double> fallback;
      std::error_code ec;
      for (const auto& ent : fs::directory_iterator(*hw, ec)) {
        if (ec || !ent.is_regular_file()) continue;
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

// Older amdgpu drivers may only expose the active DPM level. Discard
// unmarked levels, including the maximum advertised frequency.
static std::optional<unsigned int> activeDpmClock(const fs::path& file) {
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) {
    if (line.find('*') == std::string::npos) continue;
    std::istringstream row(line);
    std::string level, unit, mark;
    unsigned int mhz;
    if (!(row >> level >> std::ws) || row.peek() == '-') continue;
    if (row >> mhz >> unit >> mark && level.ends_with(':') && mark == "*" &&
        (unit == "Mhz" || unit == "MHz" || unit == "mhz")) return mhz;
  }
  return std::nullopt;
}

static void fillAmdTelemetry(const fs::path& devPath, LinuxGpuTelemetry& t) {
  if (t.source.empty()) t.source = "amdgpu-sysfs";
  if (!t.utilPct) {
    if (auto n = readU64(devPath / "gpu_busy_percent"); n && *n <= 100) t.utilPct = *n;
  }
  if (!t.memActivityPct) {
    if (auto n = readU64(devPath / "mem_busy_percent"); n && *n <= 100) t.memActivityPct = *n;
  }
  const auto memory = [&](const char* file, std::optional<double>& value) {
    if (!value) {
      if (const auto n = readU64(devPath / file); n && *n != UINT64_MAX) value = static_cast<double>(*n) / (1ULL << 30);
    }
  };
  memory("mem_info_vram_used", t.vramUsedGiB);
  memory("mem_info_vram_total", t.vramTotalGiB);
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
    if (const auto n = readU64(*hw / "power1_cap")) t.powerLimitWatts = *n / 1e6;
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
  if (!t.watts) fillTempPowerFromHwmon(devPath, t, false);
}

struct XeIdleSample {
  std::chrono::steady_clock::time_point timestamp;
  std::vector<std::uint64_t> idleMs;
};

static std::vector<std::uint64_t> readXeIdleResidencies(const fs::path& devPath) {
  std::vector<std::uint64_t> idleMs;
  std::error_code ec;
  for (const auto& tile : fs::directory_iterator(devPath, ec)) {
    if (ec || !tile.is_directory()) continue;
    const auto tileName = tile.path().filename().string();
    if (tileName.rfind("tile", 0) != 0) continue;

    for (const auto& gt : fs::directory_iterator(tile.path(), ec)) {
      if (ec || !gt.is_directory()) continue;
      const auto gtName = gt.path().filename().string();
      if (gtName.rfind("gt", 0) != 0) continue;
      if (const auto value = readU64(gt.path() / "gtidle" / "idle_residency_ms")) {
        idleMs.push_back(*value);
      }
    }
  }
  return idleMs;
}

static std::optional<double> readXeUtilization(const fs::path& devPath) {
  const auto idleMs = readXeIdleResidencies(devPath);
  if (idleMs.empty()) return std::nullopt;

  static std::map<std::string, XeIdleSample> previousSamples;
  const auto now = std::chrono::steady_clock::now();
  const auto key = devPath.string();
  const auto previous = previousSamples.find(key);
  if (previous == previousSamples.end() || previous->second.idleMs.size() != idleMs.size()) {
    previousSamples[key] = XeIdleSample{now, idleMs};
    return std::nullopt;
  }

  const double elapsedMs = std::chrono::duration<double, std::milli>(now - previous->second.timestamp).count();
  if (elapsedMs <= 0.0) return std::nullopt;

  double busiestGt = 0.0;
  for (std::size_t index = 0; index < idleMs.size(); ++index) {
    const std::uint64_t idleDelta = idleMs[index] - previous->second.idleMs[index];
    const double busyPct = 100.0 * (1.0 - static_cast<double>(idleDelta) / elapsedMs);
    busiestGt = std::max(busiestGt, std::clamp(busyPct, 0.0, 100.0));
  }

  previousSamples[key] = XeIdleSample{now, idleMs};
  return busiestGt;
}

static void fillIntelTelemetry(const fs::path& devPath, const std::string& driver, LinuxGpuTelemetry& t) {
  t.source = (driver.empty() ? std::string("intel-sysfs") : (driver + "-sysfs"));

  // Utilization files vary across kernels/drivers; probe a small set.
  const auto utilPath = firstExisting({
      devPath / "gt_busy_percent",
      devPath / "gt" / "gt0" / "rps_busy_percent",
      devPath / "gt" / "gt0" / "busy_percent",
  });
  if (utilPath) {
    if (const auto u = readDouble(*utilPath)) {
      t.utilPct = *u;
    }
  }
  if (!t.utilPct && driver == "xe") {
    t.utilPct = readXeUtilization(devPath);
  }

  // dGPU VRAM exists on some Intel parts/drivers (xe); on iGPU, this often won't exist.
  if (const auto used = readU64(devPath / "mem_info_vram_used")) {
    t.vramUsedGiB = static_cast<double>(*used) / (1024.0 * 1024.0 * 1024.0);
  }
  if (const auto total = readU64(devPath / "mem_info_vram_total")) {
    t.vramTotalGiB = static_cast<double>(*total) / (1024.0 * 1024.0 * 1024.0);
  }
  if ((!t.vramUsedGiB || !t.vramTotalGiB) && driver == "xe") {
    const auto pciSlotName = readPciSlotFromUevent(devPath);
    if (pciSlotName) {
      if (const auto memory = readIntelLevelZeroMemoryForPci(*pciSlotName)) {
        t.vramUsedGiB = memory->usedGiB;
        t.vramTotalGiB = memory->totalGiB;
      }
    }
  }

  fillTempPowerFromHwmon(devPath, t);
}

}  // namespace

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
  if (!t.gpuClockMHz) t.gpuClockMHz = activeDpmClock(fs::path(device.sysfsDevicePath) / "pp_dpm_sclk");
  if (!t.memClockMHz) t.memClockMHz = activeDpmClock(fs::path(device.sysfsDevicePath) / "pp_dpm_mclk");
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
  for (const auto& ent : fs::directory_iterator(drm, ec)) {
    if (ec) break;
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
    fillIntelTelemetry(devPath, gpus[index].driver, t);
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
