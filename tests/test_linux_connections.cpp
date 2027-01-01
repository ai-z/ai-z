// SPDX-License-Identifier: MIT
#include "test_framework.h"
#include "connections.h"
#include "winbridge/dashboard.h"
#include <cstdlib>
#include <thread>

namespace {
using namespace aiz;
using desktop::Connections;
using desktop::Json;

struct TempConfig {
  std::filesystem::path path;
  TempConfig() {
    auto pattern = (std::filesystem::temp_directory_path() / "ai-z-connections-XXXXXX").string();
    REQUIRE(mkdtemp(pattern.data()) != nullptr);
    path = pattern;
    REQUIRE(setenv("XDG_CONFIG_HOME", path.c_str(), 1) == 0);
  }
  ~TempConfig() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

inference::EndpointTest fixture(InferenceConfig settings, std::stop_token) {
  if (settings.endpoint == "http://example.test/a" || settings.endpoint == "https://example.test/b")
    return {true, "vLLM"};
  return {false, "No metrics"};
}

TEST_CASE("Linux server testing, switching and forgetting preserve shared settings") {
  TempConfig home;
  Config cfg;
  cfg.inference.enabled = cfg.inference.discover = false;
  cfg.inference.generationCounter = "custom_rate";
  TuiState state;
  state.screen = Screen::Llm;
  Connections servers(false, fixture);
  const auto request = [&](std::string_view command, std::string url, std::string name) {
    Json profile{{"name", name}, {"url", url}, {"previous", ""}};
    servers.command(command, profile.dump(), state, cfg);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!servers.ready() && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    REQUIRE(servers.ready());
    servers.finish(state, cfg);
    return servers.model(cfg);
  };

  const std::string a = "http://example.test/a", b = "https://example.test/b";
  REQUIRE(request("test", a, "")["reply"]["status"] == "tested");
  REQUIRE(!cfg.inference.enabled);
  REQUIRE(!std::filesystem::exists(home.path / "ai-z"));

  // A failed shared settings write must not replace a saved profile.
  const auto blocked = home.path / "ai-z" / "config.ini";
  std::filesystem::create_directories(blocked);
  REQUIRE(request("connect", a, "Blocked")["reply"]["status"] == "error");
  REQUIRE(Connections(false, fixture).model(cfg)["profiles"].empty());
  REQUIRE(!cfg.inference.enabled);
  std::filesystem::remove(blocked);

  state.llmFrozen.emplace();
  state.latest.inference.emplace_back();
  REQUIRE(request("connect", a + "/metrics/", "Server A")["reply"]["status"] == "done");
  REQUIRE(cfg.inference.enabled);
  REQUIRE(cfg.inference.endpoint == a);
  REQUIRE(!state.llmFrozen);
  REQUIRE(state.latest.inference.empty());
  REQUIRE(request("connect", "https://example.test/missing", "Bad")["reply"]["message"] == "No metrics");
  REQUIRE(Config::load().inference.endpoint == a);
  REQUIRE(request("connect", b, "Server B")["profiles"].size() == 2);

  Connections restored(false, fixture);
  auto saved = Config::load();
  REQUIRE(saved.inference.endpoint == b);
  REQUIRE(!saved.inference.discover);
  REQUIRE(saved.inference.generationCounter == "custom_rate");
  REQUIRE(restored.model(saved)["profiles"][a] == "Server A");
  restored.command("disconnect", "", state, saved);
  REQUIRE(Config::load().inference.endpoint.empty());
  REQUIRE(restored.model(saved)["profiles"].size() == 2);
  restored.command("forget", a, state, saved);
  REQUIRE(Connections(false, fixture).model(saved)["profiles"].size() == 1);
}

TEST_CASE("Invalid, cancelled and simulated server requests never activate a connection") {
  TempConfig home;
  Config cfg;
  TuiState state;
  state.screen = Screen::MemoryMap;
  Connections servers(false, fixture);
  const std::string valid = R"({"name":"A","url":"http://example.test/a","previous":""})";
  servers.command("connect", R"({"name":"A","url":"https://user:p@example.test","previous":""})", state, cfg);
  REQUIRE(servers.model(cfg)["reply"]["status"] == "error");
  servers.command("connect", valid, state, cfg);
  servers.command("cancel", "", state, cfg);
  for (int i = 0; i < 2000 && !servers.ready(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  REQUIRE(servers.ready());
  servers.finish(state, cfg);
  REQUIRE(servers.model(cfg)["profiles"].empty());
  Connections demo(true, fixture);
  demo.command("connect", valid, state, cfg);
  REQUIRE(demo.model(cfg)["reply"]["status"] == "error");
  REQUIRE(cfg.inference.endpoint.empty());
  REQUIRE(!std::filesystem::exists(home.path / "ai-z"));
}
}  // namespace

TEST_CASE("Windows dashboards follow adapter identity, snapshots and view commands") {
  TempConfig home;
  desktop::WindowsDashboard dashboard;
  TelemetrySnapshot sample;
  sample.cpu = Sample{37.5, "%", "CPU"};
  sample.gpus.resize(2);
  sample.gpus[0].utilPct = 80;
  dashboard.publish(sample, {"a", "b"}, {"First", "Second"}, 500);
  auto overview = dashboard.read("Overview", 1120, "");
  REQUIRE(overview["tick"] == 1);
  REQUIRE(overview["gpus"].size() == 2);
  REQUIRE(overview.dump().find("37.5") != std::string::npos);
  REQUIRE(dashboard.read("Overview", 450, "device 2")["gpu"] == 2);
  dashboard.publish(sample, {"b", "a"}, {"Second", "First"}, 500);
  REQUIRE(dashboard.read("Overview", 450, "")["gpu"] == 0);
  auto memory = dashboard.read("MemoryMap", 1120, "space");
  REQUIRE(memory["tools"][0][0] == "Resume");
  REQUIRE(dashboard.read("MemoryMap", 1120, "space")["tools"][0][0] == "Pause");
  REQUIRE(dashboard.read("Inference", 600, "")["connection"]["active"] == "");
  auto picker = dashboard.read("Custom", 900, "");
  REQUIRE(picker["picker"] == true);
  REQUIRE(!picker["root"]["children"].empty());
  REQUIRE(!dashboard.read("Custom", 900, "choose 0").contains("picker"));
  REQUIRE(dashboard.read("Custom", 900, "menu")["picker"] == true);
}
