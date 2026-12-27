#include "intel_specs_linux.h"
#include "../metrics/linux_gpu_files.h"

#include <algorithm>
#include <array>
#include <bit>
#include <filesystem>

#if __has_include(<drm/i915_drm.h>)
#include <drm/i915_drm.h>
#elif __has_include(<libdrm/i915_drm.h>)
#include <libdrm/i915_drm.h>
#endif
#ifdef DRM_IOCTL_I915_GETPARAM
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace aiz::hw {
namespace {
namespace fs = std::filesystem;

void addMissing(std::vector<std::string>& specs, const std::string& key, const std::string& value) {
  const auto prefix = " " + key + ": ";
  if (!value.empty() && std::none_of(specs.begin(), specs.end(),
      [&](const auto& line) { return line.starts_with(prefix); })) {
    specs.push_back(prefix + value);
  }
}

std::string engineList(const fs::path& card) {
  // i915 sysfs uses the DRM engine class numbers, with one directory per instance.
  constexpr std::array names{"render", "copy", "video", "video enhance", "compute"};
  std::array<unsigned, names.size()> counts{};
  std::error_code ec;
  for (fs::directory_iterator it(card / "engine", ec), end; !ec && it != end; it.increment(ec)) {
    if (const auto id = sysfs::readU64(it->path() / "class"); id && *id < counts.size()) ++counts[*id];
  }
  std::string result;
  for (std::size_t i = 0; i < counts.size(); ++i) {
    if (!counts[i]) continue;
    if (!result.empty()) result += ", ";
    result += std::to_string(counts[i]) + " " + names[i];
  }
  return result;
}

#ifdef DRM_I915_QUERY_MEMORY_REGIONS
std::string memoryRegions(int fd) {
  drm_i915_query_item item{};
  item.query_id = DRM_I915_QUERY_MEMORY_REGIONS;
  drm_i915_query query{};
  query.num_items = 1;
  query.items_ptr = reinterpret_cast<std::uintptr_t>(&item);
  if (ioctl(fd, DRM_IOCTL_I915_QUERY, &query) || item.length <= 0 || item.length > 65536) return {};
  const auto bytes = static_cast<std::size_t>(item.length);
  std::vector<std::uint64_t> buffer((bytes + 7) / 8);
  item.data_ptr = reinterpret_cast<std::uintptr_t>(buffer.data());
  if (ioctl(fd, DRM_IOCTL_I915_QUERY, &query) || item.length != static_cast<int>(bytes) ||
      bytes < sizeof(drm_i915_query_memory_regions)) return {};
  const auto* regions = reinterpret_cast<const drm_i915_query_memory_regions*>(buffer.data());
  if (regions->num_regions > (bytes - sizeof(*regions)) / sizeof(regions->regions[0])) return {};
  bool system = false, local = false;
  for (std::uint32_t i = 0; i < regions->num_regions; ++i) {
    const auto type = regions->regions[i].region.memory_class;
    system |= type == I915_MEMORY_CLASS_SYSTEM;
    local |= type == I915_MEMORY_CLASS_DEVICE;
  }
  if (system && local) return "System RAM and device-local memory";
  if (system) return "Shared system RAM";
  return local ? "Device-local memory" : "";
}
#endif

#ifdef DRM_IOCTL_I915_GETPARAM
void appendDrmSpecs(std::vector<std::string>& specs, const fs::path& drm) {
  std::error_code ec;
  for (fs::directory_iterator it(drm, ec), end; !ec && it != end; it.increment(ec)) {
    const auto name = it->path().filename().string();
    if (!name.starts_with("renderD")) continue;
    const int fd = open(("/dev/dri/" + name).c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) continue;
    const auto param = [fd](int id) {
      int value = 0;
      drm_i915_getparam p{id, &value};
      return ioctl(fd, DRM_IOCTL_I915_GETPARAM, &p) == 0 ? value : 0;
    };
    if (const int eus = param(I915_PARAM_EU_TOTAL); eus > 0)
      addMissing(specs, "Execution units", std::to_string(eus));
    if (const int count = param(I915_PARAM_SUBSLICE_TOTAL); count > 0)
      addMissing(specs, "Subslices", std::to_string(count));
#ifdef I915_PARAM_SLICE_MASK
    if (const int mask = param(I915_PARAM_SLICE_MASK); mask > 0)
      addMissing(specs, "Slices", std::to_string(std::popcount(static_cast<unsigned>(mask))));
#endif
#ifdef DRM_I915_QUERY_MEMORY_REGIONS
    addMissing(specs, "Memory regions", memoryRegions(fd));
#endif
    close(fd);
    return;
  }
}
#endif
}  // namespace

void appendIntelLinuxSpecs(std::vector<std::string>& specs, const LinuxGpuDevice& device) {
  if (device.sysfsDevicePath.empty()) return;
  const fs::path path(device.sysfsDevicePath);
  if (auto id = sysfs::readTextFile(path / "device")) addMissing(specs, "Device ID", *id);
  if (auto rev = sysfs::readTextFile(path / "revision")) addMissing(specs, "PCI revision", *rev);
  if (device.driver != "i915") return;
  const auto drm = path / "drm";
#ifdef DRM_IOCTL_I915_GETPARAM
  appendDrmSpecs(specs, drm);
#endif
  if (device.drmCard.empty()) return;
  const auto card = drm / device.drmCard;
  addMissing(specs, "Engines", engineList(card));
  const auto clock = [&](const std::string& level, const char* key) {
    auto mhz = sysfs::readU64(card / "gt/gt0" / ("rps_" + level + "_freq_mhz"));
    if (!mhz) mhz = sysfs::readU64(card / ("gt_" + level + "_freq_mhz"));
    if (mhz && *mhz > 0 && *mhz < UINT32_MAX) addMissing(specs, key, std::to_string(*mhz) + " MHz");
  };
  clock("RPn", "Min Graphics Clock");
  clock("RP0", "Max Graphics Clock");
}

}  // namespace aiz::hw
