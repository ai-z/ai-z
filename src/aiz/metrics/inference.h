#pragma once

#include <aiz/config/config.h>
#include <aiz/platform/process.h>
#include <aiz/metrics/telemetry.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <stop_token>
#include <string_view>

namespace aiz::inference {

struct Target {
  std::string engine;
  std::string endpoint;
  std::filesystem::path file;
  int pid = 0;
  std::uint64_t start = 0;
  bool journal = false;
  bool metrics = true;
  bool slots = true;
};

struct LogReadings {
  std::optional<double> generation;
  std::optional<double> prompt;
  bool vllm = false;
  ModelMemory memory;
  void parse(std::string_view line);
};

using Counters = std::map<std::string, double>;
struct Samples {
  double time = 0;
  Counters generation, prompt, firstSeconds, firstCount;
  Counters decode, prefill;  // Radiance counts tokens at step commit.
  std::optional<double> start;
};

// A restarted server can reuse the same slot and task numbers. Keep its last
// known identity across a missing metrics scrape, even with /slots still live.
struct SlotHistory {
  Samples samples;
  std::optional<double> start;

  bool observeStart(std::optional<double> current) {
    if (!current) return false;
    const bool restarted = start && current != start;
    start = current;
    if (restarted) samples = {};
    return restarted;
  }
};

bool readSlots(std::string_view body, double now, Samples& previous, InferenceTelemetry& out);
bool readMetrics(std::string_view body, double now, Samples& previous, InferenceTelemetry& out,
                 const InferenceConfig& cfg = {});
std::string modelName(std::string_view body, bool ollama, std::optional<double>* limit = nullptr);
bool validEndpoint(const std::string& url);
std::string baseEndpoint(std::string url);

struct EndpointTest {
  bool ok;
  std::string message;
};
// Only probe the HTTP endpoint. Local logs and discovery cannot satisfy a test.
EndpointTest testEndpoint(InferenceConfig cfg, std::stop_token stop = {});

class Journal {
public:
  virtual ~Journal() = default;
  virtual bool poll(LogReadings& readings) = 0;
};

#if defined(AI_Z_PLATFORM_LINUX)
std::vector<Target> discover(const std::vector<platform::ProcessInfo>& processes,
                             const std::filesystem::path& procRoot, bool logs);
bool stillRunning(const Target& target);
std::unique_ptr<Journal> openJournal(const Target& target);
#endif

// A single worker owns the sources, offsets, journal cursors and counter baselines.
class Monitor {
public:
  using Fetch = std::function<std::string(const std::string&, std::stop_token)>;
  explicit Monitor(Fetch fetch = {});
  ~Monitor();
  std::vector<InferenceTelemetry> sample(const InferenceConfig& cfg, std::stop_token stop = {});
private:
  Fetch fetch_;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace aiz::inference
