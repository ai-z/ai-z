#include "amd_process.h"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace aiz {
namespace {

struct Client {
  std::string driver, pci;
  std::optional<std::uint64_t> id, gfx, compute;
  std::optional<double> vram, gtt;
  unsigned int gfxCapacity = 1, computeCapacity = 1;
};

Client readClient(const std::filesystem::path& file) {
  Client c;
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) {
    if (!line.starts_with("drm-")) continue;
    std::istringstream fields(line);
    std::string key, unit;
    fields >> key;
    if (key == "drm-driver:") fields >> c.driver;
    else if (key == "drm-pdev:") fields >> c.pci;
    else {
      std::uint64_t value;
      fields >> std::ws;
      if (fields.peek() == '-' || !(fields >> value) || value == UINT64_MAX) continue;
      fields >> unit;
      if (key == "drm-client-id:") c.id = value;
      if (key == "drm-engine-gfx:" && unit == "ns") c.gfx = value;
      if (key == "drm-engine-compute:" && unit == "ns") c.compute = value;
      if (value && value <= UINT32_MAX) {
        if (key == "drm-engine-capacity-gfx:") c.gfxCapacity = value;
        if (key == "drm-engine-capacity-compute:") c.computeCapacity = value;
      }
      // Prefer resident bytes. Older kernels provide only drm-memory-*.
      if (unit != "KiB" && unit != "MiB" && unit != "B") continue;
      const double gib = value / (unit == "KiB" ? 1048576.0 : unit == "MiB" ? 1024.0 : 1073741824.0);
      if (key == "drm-resident-vram:" || (key == "drm-memory-vram:" && !c.vram)) c.vram = gib;
      if (key == "drm-resident-gtt:" || (key == "drm-memory-gtt:" && !c.gtt)) c.gtt = gib;
    }
  }
  return c;
}

}  // namespace

AmdProcessSampler::AmdProcessSampler(const std::vector<LinuxGpuDevice>& devices, unsigned int firstIndex) {
  for (const auto& d : devices) {
    if (d.vendor == GpuVendor::Amd && !d.pciSlotName.empty()) adapters_[d.pciSlotName] = firstIndex;
    ++firstIndex;
  }
}

std::vector<AmdProcessInfo> AmdProcessSampler::sample(const std::vector<CpuProcessInfo>& processes,
                                                    Clock::time_point now, const std::filesystem::path& proc) {
  std::vector<AmdProcessInfo> result;
  if (adapters_.empty()) return result;
  const auto elapsed = std::chrono::duration<double, std::nano>(now - previousTime_).count();
  std::map<Key, Counters> next;
  for (const auto& process : processes) {
    const auto dir = proc / std::to_string(process.pid);
    struct Usage {
      std::optional<double> gfx, compute, vram, gtt;
    };
    std::map<unsigned int, Usage> perGpu;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir / "fd", ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code linkError;
      const auto target = std::filesystem::read_symlink(it->path(), linkError);
      if (linkError || target.parent_path() != "/dev/dri") continue;
      const auto c = readClient(dir / "fdinfo" / it->path().filename());
      const auto gpu = adapters_.find(c.pci);
      if (c.driver != "amdgpu" || gpu == adapters_.end() || !c.id) continue;
      const Key key{process.pid, process.startTicks, gpu->second, *c.id};
      if (!next.emplace(key, Counters{c.gfx, c.compute}).second) continue;
      auto& u = perGpu[gpu->second];
      if (c.vram) u.vram = u.vram.value_or(0) + *c.vram;
      if (c.gtt) u.gtt = u.gtt.value_or(0) + *c.gtt;
      const auto prev = previous_.find(key);
      if (prev == previous_.end() || elapsed <= 0) continue;
      const auto update = [elapsed](auto& pct, auto current, auto before, unsigned int capacity) {
        if (current && before && *current >= *before)
          pct = pct.value_or(0) + 100.0 * (*current - *before) / (elapsed * capacity);
      };
      update(u.gfx, c.gfx, prev->second.gfx, c.gfxCapacity);
      update(u.compute, c.compute, prev->second.compute, c.computeCapacity);
    }
    for (const auto& [index, u] : perGpu) {
      // Graphics and compute may run concurrently. Report the busiest engine.
      auto busy = std::max(u.gfx, u.compute);
      if (busy) busy = std::min(*busy, 100.0);
      result.push_back({process.pid, index, busy, u.vram, u.gtt});
    }
  }
  previous_ = std::move(next);
  previousTime_ = now;
  return result;
}

}  // namespace aiz
