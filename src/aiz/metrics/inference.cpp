#include "inference.h"
#include "../curl_runtime.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <set>

#if defined(AI_Z_PLATFORM_LINUX)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace aiz::inference {
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::size_t maxResponse = 2 * 1024 * 1024;

std::size_t receive(char* data, std::size_t size, std::size_t count, void* user) {
  auto& body = *static_cast<std::string*>(user);
  if (size && count > (maxResponse - body.size()) / size) return 0;
  body.append(data, size * count);
  return size * count;
}

struct Response {
  CURLcode result = CURLE_FAILED_INIT;
  long status = 0;
};

std::string get(const std::string& url, std::stop_token stop, Response& response) {
  if (stop.stop_requested() || kCurlRuntime.status != CURLE_OK) return {};
  std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
  auto* h = handle.get();
  if (!h) return {};
  std::string body;
  curl_easy_setopt(h, CURLOPT_URL, url.c_str());
  curl_easy_setopt(h, CURLOPT_PROXY, "");
  curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(h, CURLOPT_DISALLOW_USERNAME_IN_URL, 1L);
  curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, 300L);
  curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, 650L);
  curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, &receive);
  curl_easy_setopt(h, CURLOPT_WRITEDATA, &body);
  response.result = curl_easy_perform(h);
  if (response.result != CURLE_OK) return {};
  curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &response.status);
  if (response.status != 200) return {};
  return body;
}

struct FileTail {
  std::uint64_t offset = 0;
#if defined(AI_Z_PLATFORM_LINUX)
  ino_t inode = 0;
  dev_t device = 0;
#endif
  bool poll(const std::filesystem::path& path, LogReadings& readings) {
    constexpr std::uint64_t limit = 128 * 1024;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;
#if defined(AI_Z_PLATFORM_LINUX)
    // A redirected descriptor can be replaced between discovery and sampling.
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return false;
    struct stat info{};
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
      close(fd);
      return false;
    }
    if (info.st_dev != device || info.st_ino != inode) {
      offset = 0;
      readings = {};
    }
    device = info.st_dev;
    inode = info.st_ino;
    const auto size = static_cast<std::uint64_t>(info.st_size);
#else
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return false;
#endif
    if (size < offset) {
      offset = 0;
      readings = {};
    }
    const bool truncated = size - offset > limit;
    if (truncated) {
      // A skipped region may contain a reload or unload.
      readings.memory = {};
      offset = size - limit;
    }
    std::string data(size - offset, '\0');
#if defined(AI_Z_PLATFORM_LINUX)
    auto n = pread(fd, data.data(), data.size(), static_cast<off_t>(offset));
    close(fd);
    if (n < 0) return false;
    data.resize(static_cast<std::size_t>(n));
#else
    std::ifstream file(path, std::ios::binary);
    file.seekg(static_cast<std::streamoff>(offset));
    if (!file.read(data.data(), static_cast<std::streamsize>(data.size()))) return false;
#endif
    // Leave an incomplete line on disk for the next read.
    std::string_view remaining(data);
    while (!remaining.empty()) {
      const auto end = remaining.find('\n');
      if (end == remaining.npos) break;
      if (!truncated || remaining.size() < data.size()) readings.parse(remaining.substr(0, end));
      remaining.remove_prefix(end + 1);
      offset += end + 1;
    }
    return true;
  }
};

struct Server {
  Samples metrics;
  SlotHistory slots;
  FileTail file;
  std::unique_ptr<Journal> journal;
  LogReadings last;
  std::string model;
  std::optional<double> modelLimit;
  std::string detected;
  Clock::time_point refreshModel{}, retryMetrics{}, retrySlots{};

  InferenceTelemetry poll(const Target& t, const InferenceConfig& cfg, std::stop_token stop, const Monitor::Fetch& fetch) {
    InferenceTelemetry row;
    row.engine = t.engine.empty() ? detected : t.engine;
    row.pid = t.pid;
    row.startTicks = t.start;
    row.address = t.endpoint;
    if (t.pid && !t.endpoint.empty()) row.address = t.endpoint.substr(t.endpoint.rfind(':'));
    const auto now = [] { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); };
    if (!t.endpoint.empty()) {
      const auto request = [&](const char* path) { return fetch(t.endpoint + path, stop); };
      if (t.metrics && row.engine != "Ollama" && Clock::now() >= retryMetrics) {
        auto body = request("/metrics");
        const bool recognized = readMetrics(body, now(), metrics, row, cfg);
        if (slots.observeStart(metrics.start)) {
          model.clear();
          modelLimit.reset();
          last = {};
          refreshModel = retryMetrics = retrySlots = {};
        }
        if (recognized) row.source = "metrics";
        else if (row.engine == "llama.cpp") retryMetrics = Clock::now() + std::chrono::seconds(30);
      }
      if (t.slots && (row.engine.empty() || row.engine == "llama.cpp") && Clock::now() >= retrySlots) {
        auto body = request("/slots");
        if (readSlots(body, now(), slots.samples, row))
          row.source = row.source.empty() ? "slots" : "slots + metrics";
        else if (!row.source.empty()) retrySlots = Clock::now() + std::chrono::seconds(10);
      }
      if ((row.engine.empty() || row.engine == "Ollama") && !stop.stop_requested()) {
        auto body = request("/api/ps");
        model = modelName(body, true);
        if (!model.empty()) {
          row.engine = "Ollama";
          row.source = "models";
        }
      } else if (!row.source.empty() && row.engine != "Prometheus" && Clock::now() >= refreshModel) {
        model = modelName(request("/v1/models"), false, &modelLimit);
        refreshModel = Clock::now() + std::chrono::seconds(30);
      }
      if (!row.source.empty()) {
        row.model = model;
        if (row.engine != "Ollama") row.modelLimit = modelLimit;
      }
      if (t.engine.empty()) detected = row.source.empty() ? "" : row.engine;
    }
    std::string log;
    if (!t.file.empty() && file.poll(t.file, last)) log = "file";
    if (journal && journal->poll(last)) log = "journal";
    if (!log.empty()) {
      if (!row.source.empty()) row.source += " + ";
      row.source += log;
      if (last.vllm && row.engine.empty()) row.engine = "vLLM";
      if (last.generation) row.lastGeneration = last.generation;
      if (last.prompt) row.lastPrompt = last.prompt;
      if (row.engine.empty() || row.engine == "llama.cpp") row.memory = last.memory;
    }
    if (row.engine.empty()) row.engine = t.endpoint.empty() ? "llama.cpp" : "LLM";
    if (row.source.empty()) row.source = "unavailable";
    return row;
  }
};
}  // namespace

bool validEndpoint(const std::string& url) {
  if (url.empty()) return true;
  if (kCurlRuntime.status != CURLE_OK || (!url.starts_with("http://") && !url.starts_with("https://")) ||
      url.find_first_of("?#\r\n\t ") != url.npos || url.find('\0') != url.npos) return false;
  std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> parts(curl_url(), curl_url_cleanup);
  return parts && curl_url_set(parts.get(), CURLUPART_URL, url.c_str(), CURLU_DISALLOW_USER) == CURLUE_OK;
}

std::string baseEndpoint(std::string url) {
  while (url.ends_with('/')) url.pop_back();
  const auto scheme = url.find("://");
  if (scheme != url.npos && url.ends_with("/metrics") && url.find('/', scheme + 3) != url.npos)
    url.resize(url.size() - 8);
  return url;
}

EndpointTest testEndpoint(InferenceConfig cfg, std::stop_token stop) {
  if (cfg.endpoint.empty() || !validEndpoint(cfg.endpoint))
    return {false, "Enter an HTTP or HTTPS base URL without credentials, query or fragment."};
  cfg.enabled = true;
  cfg.discover = cfg.logs = false;
  Response failure;
  Monitor monitor([&](const std::string& url, std::stop_token token) {
    Response response;
    auto body = get(url, token, response);
    // Preserve a meaningful error from /metrics when fallback routes are missing.
    if (!failure.status || failure.status == 404 || response.status == 401 || response.status == 403)
      failure = response;
    return body;
  });
  const auto rows = monitor.sample(cfg, stop);
  if (!rows.empty() && rows.front().source != "unavailable") {
    const auto& row = rows.front();
    return {true, row.engine + " · " + (row.source == "models" ? "Model list only" : row.source) +
                  (row.model.empty() ? "" : " · " + row.model)};
  }
  if (failure.result == CURLE_COULDNT_CONNECT) return {false, "Connection failed. Check the host and port."};
  if (failure.result == CURLE_OPERATION_TIMEDOUT) return {false, "The server timed out. Check the address and network."};
  if (failure.result == CURLE_WRITE_ERROR) return {false, "The response exceeded the 2 MiB monitoring limit."};
  if (failure.result != CURLE_OK) return {false, curl_easy_strerror(failure.result)};
  const auto code = "HTTP " + std::to_string(failure.status);
  if (failure.status == 401 || failure.status == 403)
    return {false, code + " · Access denied. AI-Z does not send credentials."};
  if (failure.status != 200 && failure.status != 404) return {false, code + " · Check the server's monitoring URL."};
  return {false, (failure.status == 404 ? code + " · " : "") +
                 "No supported telemetry. Check /metrics, /slots or /api/ps on the server."};
}

struct Monitor::Impl {
  InferenceConfig settings;
  Clock::time_point rescan{};
  std::vector<Target> targets;
  std::map<std::string, Server> servers;

  void scan() {
    targets.clear();
#if defined(AI_Z_PLATFORM_LINUX)
    if (settings.discover) targets = discover(platform::enumerateUserProcesses(), "/proc", settings.logs);
#endif
    Target manual;
    manual.endpoint = baseEndpoint(settings.endpoint);
    if (settings.logs && !settings.logFile.empty()) {
      try {
        manual.file = std::u8string(settings.logFile.begin(), settings.logFile.end());
      } catch (const std::filesystem::filesystem_error&) {
        // A malformed manual path should not disable local server discovery.
      }
    }
    if ((!manual.endpoint.empty() || !manual.file.empty()) && validEndpoint(manual.endpoint)) {
      auto existing = std::find_if(targets.begin(), targets.end(), [&](const Target& t) {
        if (!manual.endpoint.empty()) return t.endpoint == manual.endpoint;
        std::error_code ec;
        return !t.file.empty() && std::filesystem::equivalent(t.file, manual.file, ec);
      });
      if (existing == targets.end()) targets.insert(targets.begin(), std::move(manual));
      else {
        if (!manual.file.empty()) {
          existing->file = manual.file;
          existing->journal = false;
        }
        // The configured URL stays first even when discovery supplies its PID.
        if (!manual.endpoint.empty()) std::rotate(targets.begin(), existing, existing + 1);
      }
    }
    rescan = Clock::now() + std::chrono::seconds(5);
  }
};

Monitor::Monitor(Fetch fetch) : fetch_(std::move(fetch)), impl_(std::make_unique<Impl>()) {
  if (!fetch_) fetch_ = [](const std::string& url, std::stop_token stop) {
    Response response;
    return get(url, stop, response);
  };
}
Monitor::~Monitor() = default;

std::vector<InferenceTelemetry> Monitor::sample(const InferenceConfig& cfg, std::stop_token stop) {
  if (cfg != impl_->settings) {
    impl_ = std::make_unique<Impl>();
    impl_->settings = cfg;
  }
  if (!cfg.enabled) return {};
  if (Clock::now() >= impl_->rescan) impl_->scan();
  std::vector<InferenceTelemetry> result;
  std::set<std::string> seen;
  for (const auto& target : impl_->targets) {
    if (stop.stop_requested()) break;
#if defined(AI_Z_PLATFORM_LINUX)
    if (target.pid && !stillRunning(target)) {
      impl_->rescan = {};
      continue;
    }
#endif
    const auto path = target.file.u8string();
    const auto key = std::to_string(target.pid) + "/" + std::to_string(target.start) + "/" +
                     target.endpoint + "/" + std::string(path.begin(), path.end());
    if (!seen.insert(key).second) continue;
    auto [it, added] = impl_->servers.try_emplace(key);
#if defined(AI_Z_PLATFORM_LINUX)
    if (added && target.journal) it->second.journal = openJournal(target);
#endif
    auto row = it->second.poll(target, target.pid ? InferenceConfig{} : cfg, stop, fetch_);
    row.id = key;
    result.push_back(std::move(row));
  }
  std::erase_if(impl_->servers, [&](const auto& item) { return !seen.contains(item.first); });
  return result;
}

}  // namespace aiz::inference
