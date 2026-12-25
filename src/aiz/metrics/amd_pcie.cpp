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

namespace {

std::optional<AmdPcieLink> readSysfsLink(const std::filesystem::path& path) {
  std::ifstream speedFile(path / "current_link_speed");
  std::ifstream widthFile(path / "current_link_width");
  double speed;
  unsigned int width;
  std::string unit;
  if (!(speedFile >> speed >> unit) || unit != "GT/s" || !(widthFile >> width)) return std::nullopt;
  if (!(speed > 0 && speed <= 64) || speed * 10 != static_cast<unsigned int>(speed * 10)) return std::nullopt;
  return amdLinkFromSpeed(static_cast<unsigned int>(speed * 10), width);
}

using Bytes = std::span<const std::uint8_t>;

// gpu_metrics uses native kernel integers, sometimes at unaligned offsets.
template <typename T>
T field(Bytes data, std::size_t offset) {
  T value;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

// Linux kgd_pp_interface.h, gpu_metrics_v1_9: encoded attributes followed by
// their inline values. Accept only scalar PCIe fields with the expected units.
void readAttributes(Bytes data, AmdPcieReading& result) {
  if (data.size() < 8) return;
  const auto count = field<std::uint32_t>(data, 4);
  data = data.subspan(8);
  std::uint64_t width = 0, speed = 0;
  std::optional<double> bandwidth;
  for (std::uint32_t i = 0; i < count; ++i) {
    if (data.size() < 8) return;
    const auto encoding = field<std::uint64_t>(data, 0);
    data = data.subspan(8);
    const unsigned unit = (encoding >> 24) & 0xff;
    const unsigned type = (encoding >> 20) & 0xf;
    const unsigned id = (encoding >> 10) & 0x3ff;
    const unsigned instances = encoding & 0x3ff;
    if (type > 7) return;
    const auto length = instances << (type / 2);
    if (length > data.size()) return;
    if (instances == 1 && type % 2 == 0) {
      std::uint64_t value = 0;
      if (length == 1) value = data[0];
      else if (length == 2) value = field<std::uint16_t>(data, 0);
      else if (length == 4) value = field<std::uint32_t>(data, 0);
      else value = field<std::uint64_t>(data, 0);
      if (id == 16 && unit == 0) width = value;
      if (id == 17 && unit == 7) speed = value;
      if (id == 17 && unit == 6 && value <= 64) speed = value * 10;
      if (id == 23 && unit == 8 && value <= 1024 && !(length == 1 && value == 255))
        bandwidth = static_cast<double>(value);
    }
    data = data.subspan(length);
  }
  result.link = amdLinkFromSpeed(speed, width);
  result.combinedGBps = bandwidth;
}

void readMetrics(Bytes data, AmdPcieReading& result, LinuxGpuTelemetry* sensors) {
  if (data.size() < 4 || data[2] != 1 || field<std::uint16_t>(data, 0) != data.size()) return;
  const auto revision = data[3];
  if (revision == 9) return readAttributes(data, result);

  // sizeof and offsetof for the 64-bit Linux gpu_metrics_v1_* tables in
  // drivers/gpu/drm/amd/include/kgd_pp_interface.h. Never guess a new layout.
  struct Layout { unsigned size, linkWidth, bandwidthInst; };
  constexpr Layout layouts[] = {
      {80, 74, 0}, {96, 74, 0}, {104, 74, 0}, {120, 74, 0}, {288, 48, 72},
      {360, 112, 136}, {1664, 60, 88}, {2208, 68, 96}, {3872, 68, 96},
  };
  if (revision >= std::size(layouts)) return;
  const auto [size, link, bandwidth] = layouts[revision];
  if (data.size() != size) return;
  // The discrete v1.1-v1.3 layouts share a prefix. Fill gaps from the same
  // table used for the link, even on machines without ROCm installed.
  if (sensors && revision >= 1 && revision <= 3) {
    auto& t = *sensors;
    const auto u16 = [&](unsigned offset) { return field<std::uint16_t>(data, offset); };
    if (!t.tempC && u16(4) < 200) t.tempC = u16(4);
    if (!t.utilPct && u16(16) <= 100) t.utilPct = u16(16);
    if (!t.memActivityPct && u16(18) <= 100) t.memActivityPct = u16(18);
    if (!t.videoActivityPct && u16(20) <= 100) t.videoActivityPct = u16(20);
    if (!t.watts && u16(22) != UINT16_MAX) t.watts = u16(22);
    if (!t.gpuClockMHz && u16(54) != UINT16_MAX) t.gpuClockMHz = u16(54);
    if (!t.memClockMHz && u16(58) != UINT16_MAX) t.memClockMHz = u16(58);
    if (!t.hotspotC && u16(6) < 200) t.hotspotC = u16(6);
    if (!t.memoryTempC && u16(8) < 200) t.memoryTempC = u16(8);
    if (!t.fanRpm && u16(72) != UINT16_MAX) t.fanRpm = u16(72);
    if (!t.voltageMv && revision == 3 && u16(106) < UINT16_MAX) t.voltageMv = u16(106);
    const auto status = field<std::uint32_t>(data, 68);
    if (!t.throttled && status != UINT32_MAX) t.throttled = status != 0;
  }
  if (revision == 0) result.link = amdLinkFromSpeed(data[link + 1], data[link]);
  else result.link = amdLinkFromSpeed(field<std::uint16_t>(data, link + 2), field<std::uint16_t>(data, link));
  if (bandwidth) {
    // pcie_bandwidth_inst is already in whole GB/s, both directions together.
    const auto value = field<std::uint64_t>(data, bandwidth);
    if (value <= 1024) result.combinedGBps = static_cast<double>(value);
  }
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
  if (!result.link) result.link = readSysfsLink(device);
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
