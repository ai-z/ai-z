#include "../../metrics/inference.h"

#include <aiz/platform/dynlib.h>

#include <algorithm>
#include <charconv>
#include <fstream>
#include <set>
#include <sstream>
#include <unistd.h>

namespace aiz::inference {
namespace {
namespace fs = std::filesystem;

std::string firstLine(const fs::path& path) {
  std::ifstream in(path);
  std::string line;
  std::getline(in, line);
  return line;
}

std::uint64_t startTicks(const fs::path& proc) {
  const auto line = firstLine(proc / "stat");
  const auto end = line.rfind(')');
  if (end == line.npos) return 0;
  std::istringstream fields(line.substr(end + 1));
  std::string skip;
  for (int i = 3; i < 22; ++i) fields >> skip;
  std::uint64_t ticks = 0;
  fields >> ticks;
  return ticks;
}

// Only loopback or wildcard listeners owned by the candidate process in our
// network namespace qualify. A port number on a command line alone is insufficient.
std::map<int, std::string> listeners(const fs::path& proc, int requested) {
  std::set<std::string> sockets;
  std::error_code ec;
  for (fs::directory_iterator it(proc / "fd", ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code ignored;
    auto link = fs::read_symlink(it->path(), ignored).string();
    if (link.starts_with("socket:[") && link.ends_with(']')) sockets.insert(link.substr(8, link.size() - 9));
  }
  std::map<int, std::string> result;
  if (sockets.empty()) return result;
  for (auto table : {"tcp", "tcp6"}) {
    std::ifstream in(proc.parent_path() / "self/net" / table);
    std::string line;
    while (std::getline(in, line)) {
      std::istringstream fields(line);
      std::string skip, address, state, inode;
      if (!(fields >> skip >> address >> skip >> state >> skip >> skip >> skip >> skip >> skip >> inode) ||
          state != "0A" || !sockets.contains(inode)) continue;
      auto colon = address.find(':');
      if (colon == address.npos) continue;
      auto host = address.substr(0, colon);
      const bool ipv6 = host.size() == 32;
      if (host != "0100007F" && host != "00000000" && host != "00000000000000000000000001000000" &&
          host != "00000000000000000000000000000000") continue;
      int port = 0;
      std::from_chars(address.data() + colon + 1, address.data() + address.size(), port, 16);
      if (port > 0 && (!requested || requested == port))
        result.emplace(port, (ipv6 ? "http://[::1]:" : "http://127.0.0.1:") + std::to_string(port));
    }
  }
  return result;
}

void findLogs(const fs::path& proc, const std::string& logFile, Target& target) {
  std::error_code ec;
  // A command-line path is a hint. Require the process to actually hold the
  // file open, then follow its descriptor. Never consume a pipe or terminal.
  if (!logFile.empty()) {
    fs::path file(logFile);
    if (file.is_relative()) file = proc / "cwd" / file;
    for (fs::directory_iterator it(proc / "fd", ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code ignored;
      if (fs::is_regular_file(it->path(), ignored) && fs::equivalent(file, it->path(), ignored)) {
        target.file = it->path();
        return;
      }
    }
  }
  for (auto fd : {"2", "1"}) {
    auto path = proc / "fd" / fd;
    if (fs::is_regular_file(path, ec)) {
      target.file = path;
      return;
    }
  }
  target.journal = firstLine(proc / "cgroup").find(".service") != std::string::npos;
}

struct sd_journal;
struct Systemd {
  std::unique_ptr<platform::DynamicLibrary> lib = platform::loadLibrary({"libsystemd.so.0"});
  int (*open)(sd_journal**, int) = nullptr;
  void (*close)(sd_journal*) = nullptr;
  int (*match)(sd_journal*, const void*, std::size_t) = nullptr;
  int (*tail)(sd_journal*) = nullptr;
  int (*back)(sd_journal*, std::uint64_t) = nullptr;
  int (*next)(sd_journal*) = nullptr;
  int (*wait)(sd_journal*, std::uint64_t) = nullptr;
  int (*get)(sd_journal*, const char*, const void**, std::size_t*) = nullptr;
  int (*time)(sd_journal*, std::uint64_t*, void*) = nullptr;
  bool ready = lib && lib->loadSymbol("sd_journal_open", open) && lib->loadSymbol("sd_journal_close", close)
      && lib->loadSymbol("sd_journal_add_match", match) && lib->loadSymbol("sd_journal_seek_tail", tail)
      && lib->loadSymbol("sd_journal_previous_skip", back) && lib->loadSymbol("sd_journal_next", next)
      && lib->loadSymbol("sd_journal_wait", wait) && lib->loadSymbol("sd_journal_get_data", get)
      && lib->loadSymbol("sd_journal_get_monotonic_usec", time);
};

class ServiceJournal final : public Journal {
public:
  explicit ServiceJournal(const Systemd& api) : api_(api) {}
  ~ServiceJournal() override { if (handle_) api_.close(handle_); }

  bool init(const Target& target) {
    auto boot = firstLine("/proc/sys/kernel/random/boot_id");
    std::erase(boot, '-');
    const auto hz = sysconf(_SC_CLK_TCK);
    if (boot.size() != 32 || hz <= 0) return false;
    startUs_ = target.start * 1000000 / hz;
    if (api_.open(&handle_, 1 /* SD_JOURNAL_LOCAL_ONLY */) < 0 ||
        api_.match(handle_, ("_PID=" + std::to_string(target.pid)).c_str(), 0) < 0 ||
        api_.match(handle_, ("_BOOT_ID=" + boot).c_str(), 0) < 0 ||
        api_.tail(handle_) < 0) return false;
    // Bound the initial search and then keep the cursor between samples.
    const auto moved = api_.back(handle_, 512);
    positioned_ = moved > 0;
    return moved >= 0;
  }

  bool poll(LogReadings& readings) override {
    // Zero timeout also arms the file watches needed to follow journal rotation.
    if (api_.wait(handle_, 0) < 0) return false;
    for (int i = 0; i < 512; ++i) {
      if (!positioned_ && api_.next(handle_) <= 0) break;
      positioned_ = false;
      std::uint64_t time = 0;
      const void* data = nullptr;
      std::size_t size = 0;
      if (api_.time(handle_, &time, nullptr) >= 0 && time >= startUs_ &&
          api_.get(handle_, "MESSAGE", &data, &size) >= 0 && size > 8 && size <= 1032)
        readings.parse(std::string_view(static_cast<const char*>(data) + 8, size - 8));
    }
    return readings.generation || readings.prompt || !readings.memory.empty();
  }
private:
  const Systemd& api_;
  sd_journal* handle_ = nullptr;
  std::uint64_t startUs_ = 0;
  bool positioned_ = false;
};
}  // namespace

std::unique_ptr<Journal> openJournal(const Target& target) {
  static const Systemd api;
  if (!api.ready) return {};
  auto journal = std::make_unique<ServiceJournal>(api);
  if (!journal->init(target)) return {};
  return journal;
}

bool stillRunning(const Target& target) {
  return startTicks(fs::path("/proc") / std::to_string(target.pid)) == target.start;
}

std::vector<Target> discover(const std::vector<platform::ProcessInfo>& processes,
                             const fs::path& procRoot, bool logs) {
  std::vector<Target> found;
  for (const auto& process : processes) {
    const bool llama = process.name == "llama-server";
    const bool ollama = process.name == "ollama";
    const bool apiServer = process.name.starts_with("VLLM::APIServer") ||
                           process.name.starts_with("vLLM::APIServer");
    const bool loader = process.name.starts_with("ld-linux");
    if (!llama && !ollama && !apiServer && !loader && process.name != "radiance" &&
        process.name != "vllm" && !process.name.starts_with("python")) continue;
    const auto proc = procRoot / std::to_string(process.pid);
    std::ifstream cmd(proc / "cmdline");
    std::vector<std::string> args;
    std::string arg;
    while (std::getline(cmd, arg, '\0')) args.push_back(arg);
    if (args.empty()) continue;
    if (ollama && (args.size() < 2 || args[1] != "serve")) continue;
    // Packaged Radiance can run via its own dynamic loader. Check the
    // executable position, never an arbitrary argument or a port alone.
    std::size_t executable = 0;
    if (loader) executable = args.size() > 1 && args[1] == "--library-path" ? 3 : 1;
    const bool radiance = (loader || process.name == "radiance") && executable < args.size() &&
                          fs::path(args[executable]).filename() == "radiance";
    if ((loader || process.name == "radiance") && !radiance) continue;
    if (!llama && !ollama && !apiServer && !radiance) {
      const bool cli = (args.size() > 1 && fs::path(args[0]).filename() == "vllm" && args[1] == "serve") ||
          (args.size() > 2 && fs::path(args[1]).filename() == "vllm" && args[2] == "serve");
      const bool module = args.size() > 2 && args[1] == "-m" && args[2] == "vllm.entrypoints.openai.api_server";
      if (!cli && !module) continue;
    }
    Target t;
    t.engine = llama ? "llama.cpp" : ollama ? "Ollama" : radiance ? "Radiance" : "vLLM";
    t.pid = static_cast<int>(process.pid);
    t.start = startTicks(proc);
    if (!t.start) continue;
    int port = 0;
    std::string logFile;
    t.metrics = !llama && !ollama;
    t.slots = llama;
    for (std::size_t i = 1; i < args.size(); ++i) {
      const auto& option = args[i];
      if (option == "--metrics") t.metrics = true;
      if (option == "--no-slots") t.slots = false;
      if (option == "--log-file" && i + 1 < args.size()) logFile = args[++i];
      if (option.starts_with("--log-file=")) logFile = option.substr(11);
      if ((option == "--port" && i + 1 < args.size()) || option.starts_with("--port=")) {
        const auto value = option == "--port" ? args[++i] : option.substr(7);
        std::from_chars(value.data(), value.data() + value.size(), port);
      }
    }
    if (!ollama && !radiance && logs) findLogs(proc, logFile, t);
    auto ports = listeners(proc, port);
    const int preferred = llama ? 8080 : ollama ? 11434 : 8000;
    if (ports.size() == 1) t.endpoint = ports.begin()->second;
    else if (ports.contains(preferred)) t.endpoint = ports.at(preferred);
    if (!t.endpoint.empty() || !t.file.empty() || t.journal) found.push_back(std::move(t));
  }
  // Multiple API workers can share the same listener. Scrape it once.
  std::sort(found.begin(), found.end(), [](const Target& a, const Target& b) { return a.pid < b.pid; });
  std::set<std::string> endpoints;
  std::erase_if(found, [&](const auto& t) {
    return !t.endpoint.empty() && !endpoints.insert(t.endpoint).second;
  });
  return found;
}

}  // namespace aiz::inference
