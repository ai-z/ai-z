#include "amd_specs.h"

#include "../bench/gpu_identity.h"
#include "../metrics/amd_pcie.h"
#include "../metrics/linux_gpu_files.h"

#include <cctype>
#include <charconv>
#include <fstream>
#include <map>
#include <sstream>

#if __has_include(<drm/amdgpu_drm.h>)
#include <drm/amdgpu_drm.h>
#elif __has_include(<libdrm/amdgpu_drm.h>)
#include <libdrm/amdgpu_drm.h>
#endif
#ifdef DRM_IOCTL_AMDGPU_INFO
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace aiz::hw {
namespace {
namespace fs = std::filesystem;

// KFD exposes one properties file per node, memory bank and cache. Ignore
// non-scalar properties (such as a cache's sibling map) and invalid values.
std::map<std::string, unsigned> properties(const fs::path& dir) {
  std::map<std::string, unsigned> values;
  std::ifstream file(dir / "properties");
  std::string key, text;
  while (file >> key >> text) {
    unsigned n;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, n);
    if (result.ec == std::errc{} && result.ptr == end && n != UINT32_MAX) values[key] = n;
  }
  return values;
}

void fillTopology(AmdSpecs& s, const fs::path& nodes, const bench::PciAddress& pci) {
  const auto [domain, bus, dev, fn] = pci;
  const auto location = (bus << 8) | (dev << 3) | fn;
  std::error_code ec;
  for (fs::directory_iterator it(nodes, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    auto p = properties(it->path());
    if (p["vendor_id"] != 0x1002 || !p.contains("domain") || p["domain"] != domain ||
        !p.contains("location_id") || p["location_id"] != location) continue;
    if (s.deviceId && p["device_id"] && s.deviceId != p["device_id"]) continue;
    if (!s.deviceId && p["device_id"] < UINT16_MAX) s.deviceId = p["device_id"];
    if (!s.computeUnits && p["simd_per_cu"] && p["simd_count"] % p["simd_per_cu"] == 0)
      s.computeUnits = p["simd_count"] / p["simd_per_cu"];
    // KFD uses decimal major * 10000 + minor * 100 + stepping.
    const auto gfx = p["gfx_target_version"];
    if (s.architecture.empty() && gfx >= 10000 && gfx < 1000000 && gfx % 100 < 16 && gfx / 100 % 100 < 16) {
      std::ostringstream name;
      name << "gfx" << gfx / 10000 << std::hex << gfx / 100 % 100 << gfx % 100;
      s.architecture = name.str();
    }
    s.graphicsMaxMHz = p["max_engine_clk_fcompute"];
    auto memory = properties(it->path() / "mem_banks/0");
    if (!s.memoryBusBits) s.memoryBusBits = memory["width"];
    s.memoryMaxMHz = memory["mem_clk_max"];

    if (s.l2KiB && s.l3KiB) return;
    std::uint64_t l2 = 0, l3 = 0;
    for (fs::directory_iterator cache(it->path() / "caches", ec);
         !ec && cache != fs::directory_iterator(); cache.increment(ec)) {
      auto c = properties(cache->path());
      if (c["level"] == 2) l2 += c["size"];
      if (c["level"] == 3) l3 += c["size"];
    }
    if (!s.l2KiB) s.l2KiB = l2;
    if (!s.l3KiB) s.l3KiB = l3;
    return;
  }
}

#ifdef DRM_IOCTL_AMDGPU_INFO
// Query codec support and fill gaps left by AMD SMI and KFD.
// The render node must belong to this DRM device, irrespective of card order.
void fillDrm(AmdSpecs& s, const fs::path& path) {
  std::error_code ec;
  for (fs::directory_iterator it(path / "drm", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    const auto name = it->path().filename().string();
    if (!name.starts_with("renderD") || name.size() == 7 || name.find_first_not_of("0123456789", 7) != name.npos)
      continue;
    const int fd = open(("/dev/dri/" + name).c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) continue;
    drm_amdgpu_info_device info{};
    drm_amdgpu_info query{};
    query.query = AMDGPU_INFO_DEV_INFO;
    query.return_pointer = reinterpret_cast<std::uintptr_t>(&info);
    query.return_size = sizeof(info);
    if (ioctl(fd, DRM_IOCTL_AMDGPU_INFO, &query) || (s.deviceId && s.deviceId != info.device_id)) {
      close(fd);
      continue;
    }
#ifdef AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_AV1
    {
      const auto supports = [fd](unsigned type) -> std::optional<bool> {
        drm_amdgpu_info_video_caps caps{};
        drm_amdgpu_info video{};
        video.query = AMDGPU_INFO_VIDEO_CAPS;
        video.video_cap.type = type;
        video.return_pointer = reinterpret_cast<std::uintptr_t>(&caps);
        video.return_size = sizeof(caps);
        if (ioctl(fd, DRM_IOCTL_AMDGPU_INFO, &video)) return std::nullopt;
        return caps.codec_info[AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_AV1].valid != 0;
      };
      const auto decode = supports(AMDGPU_INFO_VIDEO_CAPS_DECODE);
      const auto encode = supports(AMDGPU_INFO_VIDEO_CAPS_ENCODE);
      if (decode && encode && *decode) s.av1 = *encode ? "Encode + decode" : "Decode only";
      else if (decode && encode && !*encode) s.av1 = "Unsupported";
    }
#endif
    close(fd);

    // AMDGPU_VRAM_TYPE_* UAPI numbers, including types added in newer headers.
    constexpr const char* types[] = {"", "GDDR1", "DDR2", "GDDR3", "GDDR4", "GDDR5", "HBM", "DDR3",
                                     "DDR4", "GDDR6", "DDR5", "LPDDR4", "LPDDR5", "HBM3E", "HBM4"};
    if (s.memoryType.empty() && info.vram_type < std::size(types)) s.memoryType = types[info.vram_type];
    if (!s.memoryBusBits && info.vram_bit_width < UINT32_MAX) s.memoryBusBits = info.vram_bit_width;
    if (!s.computeUnits && info.cu_active_number < UINT32_MAX) s.computeUnits = info.cu_active_number;
    if (!s.graphicsMaxMHz && info.max_engine_clock < UINT32_MAX) s.graphicsMaxMHz = info.max_engine_clock / 1000;
    if (!s.memoryMaxMHz && info.max_memory_clock < UINT32_MAX) s.memoryMaxMHz = info.max_memory_clock / 1000;
    return;
  }
}
#endif

std::string boardText(const fs::path& path) {
  auto text = sysfs::readTextFile(path).value_or("");
  if (text == "unknown" || text == "UNKNOWN" || text == "N/A" || text == "--") return {};
  return text;
}

}  // namespace

void fillAmdLinuxSpecs(AmdSpecs& s, const LinuxGpuDevice& device, const fs::path& nodes) {
  const fs::path path(device.sysfsDevicePath);
  if (path.empty()) return;
  const auto id = sysfs::readU64(path / "device").value_or(0);
  if (id && id < UINT16_MAX) s.deviceId = static_cast<unsigned>(id);
  s.vbios = boardText(path / "vbios_version");
  const auto vendor = boardText(path / "mem_info_vram_vendor");
  if (!vendor.empty()) {
    s.memoryVendor = vendor;
    s.memoryVendor.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(vendor.front())));
  }
  if (auto pci = bench::parsePciAddress(device.pciSlotName)) fillTopology(s, nodes, *pci);
#ifdef DRM_IOCTL_AMDGPU_INFO
  fillDrm(s, path);
#endif
  if (!s.graphicsMaxMHz) s.graphicsMaxMHz = sysfs::readDpmClocks(path / "pp_dpm_sclk").maximum;
  if (!s.memoryMaxMHz) s.memoryMaxMHz = sysfs::readDpmClocks(path / "pp_dpm_mclk").maximum;
  std::error_code ec;
  for (fs::directory_iterator it(path / "hwmon", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    if (sysfs::readTextFile(it->path() / "name") != "amdgpu") continue;
    const auto power = [&](const char* key) {
      const auto value = sysfs::readU64(it->path() / key).value_or(0);
      return value == UINT64_MAX || value == UINT32_MAX ? 0 : value;
    };
    s.powerCapUw = power("power1_cap");
    s.minPowerUw = power("power1_cap_min");
    s.maxPowerUw = power("power1_cap_max");
    break;
  }
  if (!s.link) s.link = AmdPcieSampler{}.sample(path, nullptr, AmdPcieSampler::Traffic::Skip).link;
  s.maxLink = readSysfsPcieLink(path, true);
}

}  // namespace aiz::hw
