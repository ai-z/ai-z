#include "amd_pcie.h"

#include <array>
#include <bit>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <span>
#include <string>
#include <system_error>

namespace aiz {

std::optional<AmdPcieLink> amdLinkFromSpeed(std::uint64_t speedTenths, std::uint64_t width) {
  if (width != 1 && width != 2 && width != 4 && width != 8 && width != 12 && width != 16 && width != 32)
    return std::nullopt;
  constexpr unsigned int speeds[] = {25, 50, 80, 160, 320, 640};
  for (unsigned int i = 0; i < std::size(speeds); ++i) {
    if (speedTenths == speeds[i]) return AmdPcieLink{.width = static_cast<unsigned int>(width), .generation = i + 1};
  }
  return std::nullopt;
}

std::optional<AmdPcieLink> readSysfsPcieLink(const std::filesystem::path& path, bool maximum) {
  std::ifstream speedFile(path / (maximum ? "max_link_speed" : "current_link_speed"));
  std::ifstream widthFile(path / (maximum ? "max_link_width" : "current_link_width"));
  double speed;
  unsigned int width;
  std::string unit;
  if (!(speedFile >> speed >> unit) || unit != "GT/s" || !(widthFile >> width)) return std::nullopt;
  if (!(speed > 0 && speed <= 64) || speed * 10 != static_cast<unsigned int>(speed * 10)) return std::nullopt;
  return amdLinkFromSpeed(static_cast<unsigned int>(speed * 10), width);
}

namespace {

using Bytes = std::span<const std::uint8_t>;

// gpu_metrics uses native kernel integers, sometimes at unaligned offsets.
template <typename T>
T field(Bytes data, std::size_t offset) {
  T value;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

// gpu_metrics v1.6-v1.9 use the same order for accumulation and residency.
void setCycles(LinuxGpuTelemetry& t, unsigned index, std::uint64_t value) {
  std::optional<std::uint64_t>* counters[] = {&t.sampleCycles, &t.prochotCycles, &t.pptCycles,
                                             &t.socketThermalCycles, &t.vrThermalCycles, &t.hbmThermalCycles};
  if (index < std::size(counters) && value != UINT32_MAX && value != UINT64_MAX)
    *counters[index] = value;
}

// Linux kgd_pp_interface.h, gpu_metrics_v1_9. Only consume known unsigned
// attributes with matching units. Commit nothing from a truncated table.
void readAttributes(Bytes data, AmdPcieReading& result, LinuxGpuTelemetry* sensors) {
  if (data.size() < 8) return;
  const auto count = field<std::uint32_t>(data, 4);
  data = data.subspan(8);
  std::uint64_t width = 0, speed = 0;
  std::optional<double> bandwidth;
  LinuxGpuTelemetry t{};
  for (std::uint32_t i = 0; i < count; ++i) {
    if (data.size() < 8) return;
    const auto encoding = field<std::uint64_t>(data, 0);
    data = data.subspan(8);
    const unsigned unit = (encoding >> 24) & 0xff;
    const unsigned type = (encoding >> 20) & 0xf;
    const unsigned id = (encoding >> 10) & 0x3ff;
    const unsigned instances = encoding & 0x3ff;
    if (type > 7 || !instances) return;
    const auto stride = 1u << (type / 2);
    const auto length = instances * stride;
    if (length > data.size()) return;
    const bool clocks = id >= 33 && id <= 37 && unit == 1;
    const bool media = (id == 41 || id == 42) && unit == 10;
    if (type % 2 == 0 && (instances == 1 || clocks || media)) {
      for (unsigned offset = 0; offset < length; offset += stride) {
        std::uint64_t value;
        if (stride == 1) value = data[offset];
        else if (stride == 2) value = field<std::uint16_t>(data, offset);
        else if (stride == 4) value = field<std::uint32_t>(data, offset);
        else value = field<std::uint64_t>(data, offset);
        if (value == (UINT64_MAX >> (64 - stride * 8))) continue;
        if (id == 0 && unit == 2 && value < 200) t.hotspotC = value;
        if (id == 1 && unit == 2 && value < 200) t.memoryTempC = value;
        if (id == 2 && unit == 2 && value < 200) t.vrSocTempC = value;
        if (id == 3 && unit == 3 && value < UINT16_MAX) t.powerInstantWatts = value;
        if (id == 4 && unit == 10 && value <= 100) t.utilPct = value;
        if (id == 5 && unit == 10 && value <= 100) t.memActivityPct = value;
        if (id == 7 && unit == 0) t.energyMilliJoules = amdEnergyMilliJoules(value);
        if (id >= 9 && id <= 14 && unit == 0) setCycles(t, id - 9, value);
        if (id == 16 && unit == 0) width = value;
        if (id == 17 && unit == 7) speed = value;
        if (id == 17 && unit == 6 && value <= 64) speed = value * 10;
        if (id == 23 && unit == 8 && value <= 1024) bandwidth = value;
        if (id == 25 && unit == 0) t.pcieReplayCount = value;
        if (clocks && value < UINT16_MAX) {
          std::optional<unsigned>* fields[] = {&t.gpuClockMHz, &t.socClockMHz, &t.videoClockMHz,
                                               &t.dclkMHz, &t.memClockMHz};
          auto& clock = *fields[id - 33];
          if (!clock) clock = value;
        }
        if (media && value <= 100)
          recordAmdActivity(id == 41 ? t.jpegUtilPct : t.videoActivityPct, value);
      }
    }
    data = data.subspan(length);
  }
  result.link = amdLinkFromSpeed(speed, width);
  result.combinedGBps = bandwidth;
  if (sensors) fillMissingAmdSensors(*sensors, t);
}

void readMetrics(Bytes data, AmdPcieReading& result, LinuxGpuTelemetry* sensors) {
  if (data.size() < 4 || data[2] != 1 || field<std::uint16_t>(data, 0) != data.size()) return;
  const auto revision = data[3];
  if (revision == 9) return readAttributes(data, result, sensors);

  // sizeof and offsetof for the 64-bit Linux gpu_metrics_v1_* tables in
  // drivers/gpu/drm/amd/include/kgd_pp_interface.h. Never guess a new layout.
  struct Layout { unsigned size, linkWidth, bandwidthInst, energy, gfxClocks, partitionStride; };
  constexpr Layout layouts[] = {
      {80, 74, 0, 36, 54, 0},       {96, 74, 0, 24, 54, 0},       {104, 74, 0, 24, 54, 0},
      {120, 74, 0, 24, 54, 0},      {288, 48, 72, 24, 240, 0},    {360, 112, 136, 88, 312, 0},
      {1664, 60, 88, 16, 264, 168}, {2208, 68, 96, 24, 296, 232}, {3872, 68, 96, 24, 296, 440},
  };
  if (revision >= std::size(layouts)) return;
  const auto [size, link, bandwidth, energy, clocks, partitionStride] = layouts[revision];
  if (data.size() != size) return;
  const auto u16 = [&](unsigned offset) { return field<std::uint16_t>(data, offset); };
  if (revision == 0) result.link = amdLinkFromSpeed(data[link + 1], data[link]);
  else result.link = amdLinkFromSpeed(u16(link + 2), u16(link));
  if (bandwidth) {
    // pcie_bandwidth_inst is already in whole GB/s, both directions together.
    const auto value = field<std::uint64_t>(data, bandwidth);
    if (value <= 1024) result.combinedGBps = static_cast<double>(value);
  }
  if (!sensors) return;

  LinuxGpuTelemetry t;
  const auto clock = [&](unsigned offset, unsigned count = 1) -> std::optional<unsigned> {
    for (unsigned i = 0; i < count; ++i)
      if (auto v = u16(offset + 2 * i); v != UINT16_MAX) return v;
    return std::nullopt;
  };
  const auto activity = [&](std::optional<double>& peak, unsigned offset, unsigned count) {
    for (unsigned i = 0; i < count; ++i) recordAmdActivity(peak, u16(offset + 2 * i));
  };
  if (revision == 0) {
    const auto ticks = field<std::uint32_t>(data, energy);
    if (ticks != UINT32_MAX) t.energyMilliJoules = amdEnergyMilliJoules(ticks);
  } else {
    t.energyMilliJoules = amdEnergyMilliJoules(field<std::uint64_t>(data, energy));
  }
  if (revision <= 3) {
    // In v1.0 the driver timestamp precedes the temperatures.
    const unsigned start = revision == 0 ? 16 : 4;
    if (u16(start) < 200) t.tempC = u16(start);
    if (u16(start + 2) < 200) t.hotspotC = u16(start + 2);
    if (u16(start + 4) < 200) t.memoryTempC = u16(start + 4);
    if (u16(start + 6) < 200) t.vrGfxTempC = u16(start + 6);
    if (u16(start + 8) < 200) t.vrSocTempC = u16(start + 8);
    if (u16(start + 10) < 200) t.vrMemTempC = u16(start + 10);
    activity(t.utilPct, start + 12, 1);
    activity(t.memActivityPct, start + 14, 1);
    activity(t.videoActivityPct, start + 16, 1);
    if (u16(start + 18) != UINT16_MAX) t.powerAverageWatts = u16(start + 18);
    t.gpuClockMHz = clock(clocks);
    t.socClockMHz = clock(clocks + 2);
    t.memClockMHz = clock(clocks + 4);
    t.videoClockMHz = clock(clocks + 6);
    t.dclkMHz = clock(clocks + 8);
    if (!t.videoClockMHz) t.videoClockMHz = clock(clocks + 10);
    if (!t.dclkMHz) t.dclkMHz = clock(clocks + 12);
    if (u16(72) != UINT16_MAX) t.fanRpm = u16(72);
    if (revision == 3) {
      if (u16(104) < UINT16_MAX) t.socVoltageMv = u16(104);
      if (u16(106) < UINT16_MAX) t.voltageMv = u16(106);
      if (u16(108) < UINT16_MAX) t.memVoltageMv = u16(108);
    }
  } else {
    if (u16(4) < 200) t.hotspotC = u16(4);
    if (u16(6) < 200) t.memoryTempC = u16(6);
    if (u16(8) < 200) t.vrSocTempC = u16(8);
    if (u16(10) != UINT16_MAX) t.powerInstantWatts = u16(10);
    activity(t.utilPct, 12, 1);
    activity(t.memActivityPct, 14, 1);
    const auto replays = field<std::uint64_t>(data, bandwidth + 16);
    if (replays != UINT64_MAX) t.pcieReplayCount = replays;
    t.gpuClockMHz = clock(clocks, 8);
    t.socClockMHz = clock(clocks + 16, 4);
    t.videoClockMHz = clock(clocks + 24, 4);
    t.dclkMHz = clock(clocks + 32, 4);
    t.memClockMHz = clock(clocks + 40);
    if (revision <= 5) {
      activity(t.videoActivityPct, 16, 4);
      if (revision == 5) activity(t.jpegUtilPct, 24, 32);
    } else {
      for (unsigned i = 0; i < 6; ++i)
        setCycles(t, i, field<std::uint32_t>(data, link - 28 + 4 * i));
      const unsigned partitions = u16(clocks + 42);
      const unsigned jpegEngines = revision == 8 ? 40 : 32;
      if (partitions <= 8) {
        for (unsigned i = 0; i < partitions; ++i) {
          const unsigned jpeg = clocks + 48 + i * partitionStride + 32;
          activity(t.jpegUtilPct, jpeg, jpegEngines);
          activity(t.videoActivityPct, jpeg + 2 * jpegEngines, 4);
        }
      }
    }
  }
  if (revision <= 5) {
    const auto status = field<std::uint32_t>(data, revision <= 3 ? 68 : link - 8);
    if (status != UINT32_MAX) t.throttled = status != 0;
  }
  fillMissingAmdSensors(*sensors, t);
}

}  // namespace

std::optional<AmdPcieRates> parseAmdPcieBw(std::string_view line) {
  // amdgpu reports received packets, sent packets and maximum payload bytes.
  // Using the maximum for each packet gives an estimate, even for small transfers.
  std::uint64_t fields[3]{};
  for (auto& value : fields) {
    const auto start = line.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) return std::nullopt;
    line.remove_prefix(start);
    const auto [end, error] = std::from_chars(line.data(), line.data() + line.size(), value);
    if (error != std::errc{}) return std::nullopt;
    line.remove_prefix(end - line.data());
  }
  const auto [rx, tx, payload] = fields;
  if (line.find_first_not_of(" \t\r\n") != std::string_view::npos ||
      payload < 128 || payload > 4096 || !std::has_single_bit(payload)) return std::nullopt;
  // Match the existing NVML and Level Zero displays (1024^2 bytes per MB).
  const double scale = static_cast<double>(payload) / (1024.0 * 1024.0);
  return AmdPcieRates{rx * scale, tx * scale};
}

AmdPcieReading AmdPcieSampler::sample(const std::filesystem::path& device, AmdSmiTelemetry* sensors, Traffic traffic) {
  AmdPcieReading result;
  if (device.empty()) return result;
  // A valid SMI link does not guarantee that SMI reported every sensor.
  if (!sensors || sensors->needsFirmwareRead()) {
    std::ifstream metrics(device / "gpu_metrics", std::ios::binary);
    if (metrics) {
      std::array<std::uint8_t, 4096> buffer;
      metrics.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
      readMetrics(Bytes(buffer.data(), metrics.gcount()), result, sensors);
    } else {
      result.permissionDenied = errno == EACCES || errno == EPERM;
    }
  }
  if (sensors) {
    if (sensors->pcieLinkGen && sensors->pcieLinkWidth)
      result.link = AmdPcieLink{.width = *sensors->pcieLinkWidth, .generation = *sensors->pcieLinkGen};
    if (sensors->pcieCombinedGBps) result.combinedGBps = sensors->pcieCombinedGBps;
  }
  // A guest's virtual root port can report a different speed from the GPU.
  if (!result.link) result.link = readSysfsPcieLink(device, false);
  if (traffic == Traffic::Skip) return result;

  using namespace std::chrono_literals;
  if (pending_.valid() && pending_.wait_for(0s) == std::future_status::ready) {
    last_ = pending_.get();
    readFailed_ = !last_;
  }
  if (!pending_.valid()) {
    std::ifstream counter(device / "pcie_bw");
    if (counter && traffic == Traffic::Wait) {
      std::string line;
      std::getline(counter, line);
      last_ = parseAmdPcieBw(line);
      readFailed_ = !last_;
    } else if (counter) {
      try {
        pending_ = std::async(std::launch::async, [file = std::move(counter)]() mutable {
          std::string line;
          std::getline(file, line);
          return parseAmdPcieBw(line);
        });
      } catch (const std::system_error&) {
        last_.reset();
        readFailed_ = true;
      }
    } else {
      result.permissionDenied |= errno == EACCES || errno == EPERM;
      last_.reset();
      readFailed_ = false;
    }
  }
  result.readFailed = readFailed_;
  result.sampling = pending_.valid() && !last_ && !readFailed_;
  result.estimated = last_;
  if (result.estimated || result.combinedGBps) result.permissionDenied = false;
  return result;
}

}  // namespace aiz
