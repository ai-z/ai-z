#include "intel_gpu.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <utility>

namespace aiz {
namespace {

namespace fs = std::filesystem;

struct Engine {
  std::optional<std::uint64_t> busy, cycles, total;
  std::uint64_t capacity = 1;
};

struct Client {
  std::optional<std::uint64_t> id;
  std::map<std::string, Engine> engines;
};

Client readClient(const fs::path& file, const std::string& pci) {
  Client client;
  std::ifstream in(file);
  std::string driver, address;
  for (std::string line; std::getline(in, line);) {
    if (!line.starts_with("drm-")) continue;
    std::istringstream row(line);
    std::string key;
    row >> key >> std::ws;
    if (key == "drm-driver:") row >> driver;
    else if (key == "drm-pdev:") row >> address;
    else {
      std::uint64_t n;
      if (row.peek() == '-' || !(row >> n) || n == UINT64_MAX) continue;
      if (key == "drm-client-id:") client.id = n;
      if (!key.ends_with(':')) continue;
      key.pop_back();
      if (key.starts_with("drm-engine-capacity-")) client.engines[key.substr(20)].capacity = n;
      else if (key.starts_with("drm-cycles-")) client.engines[key.substr(11)].cycles = n;
      else if (key.starts_with("drm-total-cycles-")) client.engines[key.substr(17)].total = n;
      else if (key.starts_with("drm-engine-")) {
        std::string unit;
        if (row >> unit && unit == "ns") client.engines[key.substr(11)].busy = n;
      }
    }
  }
  if (address != pci || (driver != "i915" && driver != "xe")) return {};
  return client;
}

}  // namespace

// Xe reports busy and total cycles, i915 reports nanoseconds per class.
// Count each DRM client once, including when several processes share a file.
void IntelGpuSampler::Drm::read(const std::string& pci, GpuSensors& t, Clock::time_point now, const fs::path& proc) {
  if (now >= nextPoll) {
    using namespace std::chrono;
    const auto ns = static_cast<std::uint64_t>(duration_cast<nanoseconds>(now.time_since_epoch()).count());
    const auto previous = std::exchange(clients, {});
    rates.clear();
    std::error_code ec;
    for (fs::directory_iterator pid(proc, ec), end; !ec && pid != end; pid.increment(ec)) {
      if (pid->path().filename().string().find_first_not_of("0123456789") != std::string::npos) continue;
      std::error_code fdError;
      for (fs::directory_iterator fd(pid->path() / "fd", fdError); !fdError && fd != end; fd.increment(fdError)) {
        std::error_code linkError;
        if (fs::read_symlink(fd->path(), linkError).parent_path() != "/dev/dri") continue;
        const auto client = readClient(pid->path() / "fdinfo" / fd->path().filename(), pci);
        if (!client.id) continue;
        for (const auto& [name, engine] : client.engines) {
          const auto busy = engine.cycles ? engine.cycles : engine.busy;
          if (!busy || !engine.capacity || (engine.cycles && !engine.total)) continue;
          const auto time = engine.cycles ? *engine.total : ns;
          const auto key = std::make_pair(*client.id, name);
          if (!clients.emplace(key, Counter{time, *busy, engine.capacity}).second) continue;
          const auto it = previous.find(key);
          if (it == previous.end()) continue;
          const auto& old = it->second;
          if (time <= old.time || *busy < old.value || old.second != engine.capacity) continue;
          rates[name] += 100.0 * (*busy - old.value) / (time - old.time) / engine.capacity;
        }
      }
    }
    // Allow a second poll for one-shot readers. Limit full process walks during fast polling.
    if (!previous.empty() || clients.empty()) nextPoll = now + milliseconds(250);
  }

  // This covers only readable clients. Keep whole-device utilization independent.
  for (const auto& [name, rate] : rates) {
    const double pct = std::min(100.0, rate);
    if (name == "rcs" || name == "render") t.renderUtilPct = pct;
    else if (name == "ccs" || name == "compute") t.computeUtilPct = pct;
    else if (name == "bcs" || name == "copy") t.copyUtilPct = pct;
    else if (name == "vcs" || name == "video") t.videoActivityPct = pct;
    else if (name == "vecs" || name == "video-enhance") t.mediaEnhancementUtilPct = pct;
    else continue;
    t.engineUtilPct["client_" + name] = pct;
    if (!t.clientBusyPct || pct > *t.clientBusyPct) t.clientBusyPct = pct;
  }
}

}  // namespace aiz
