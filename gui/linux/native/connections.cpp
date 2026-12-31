// SPDX-License-Identifier: MIT
#include "connections.h"
#include "platform/atomic_file.h"
#include <aiz/platform/config_paths.h>
#include <fstream>

namespace aiz::desktop {
namespace {
auto profilePath() { return platform::configDirectory() / "gui-servers.json"; }

bool validProfile(const std::string& url, const std::string& name) {
  return !url.empty() && url.size() <= 2048 && inference::validEndpoint(url) &&
         name.size() <= 256 && name.find_first_of("\r\n\0", 0, 3) == name.npos;
}
}  // namespace

Connections::Connections(bool demo, Probe test) : demo(demo), test(test) {
  if (demo) return;
  std::ifstream file(profilePath());
  if (!file) return;
  auto saved = Json::parse(file, nullptr, false);
  if (!saved.is_object()) return;
  for (const auto& [url, label] : saved.items()) {
    if (label.is_string() && validProfile(url, label.get_ref<const std::string&>()))
      profiles[inference::baseEndpoint(url)] = label;
  }
}

Connections::~Connections() { stop.request_stop(); }

void Connections::result(std::string status, std::string message) {
  reply = {{"status", status}, {"message", message}};
}

bool Connections::saveProfiles(Profiles next) {
  if (next == profiles) return true;
  auto path = profilePath();
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  if (ec || !platform::writeFileAtomically(path, Json(next).dump(2) + "\n")) {
    result("error", "Could not save the server list. Check the AI-Z config directory.");
    return false;
  }
  profiles = std::move(next);
  return true;
}

void Connections::activate(const std::string& url, Profiles updated, TuiState& state, Config& cfg) {
  auto original = profiles;
  if (!saveProfiles(std::move(updated))) return;
  auto next = cfg;
  next.inference.endpoint = url;
  if (!url.empty()) next.inference.enabled = true;
  if (cfg.inference != next.inference) {
    if (!next.save()) {
      if (saveProfiles(std::move(original)))
        result("error", "Could not save the active endpoint. Check the AI-Z config directory.");
      return;
    }
    resetInference(state);
    cfg = std::move(next);
  }
  state.llmFrozen.reset();
  state.llmServer.clear();
  result("done");
}

void Connections::command(std::string_view action, std::string_view arg, TuiState& state, Config& cfg) {
  if (action == "select") {
    const auto& rows = (state.llmFrozen ? state.llmFrozen->latest : state.latest).inference;
    for (const auto& row : rows) {
      if (row.id == arg) state.llmServer = row.id;
    }
    return;
  }
  if (action == "cancel") {
    stop.request_stop();
    return;
  }
  if (demo) return result("error", "Run AI-Z without --debug to connect to a real server.");
  if (probe.valid()) return result("error", "The previous test is still finishing. Try again shortly.");
  if (action == "disconnect") return activate({}, profiles, state, cfg);
  if (action == "forget") {
    auto next = profiles;
    next.erase(std::string(arg));
    if (inference::baseEndpoint(cfg.inference.endpoint) == arg) return activate({}, std::move(next), state, cfg);
    if (saveProfiles(std::move(next))) result("done");
    return;
  }
  if (action != "test" && action != "connect") return;
  auto profile = Json::parse(arg, nullptr, false);
  if (!profile.is_object() || !profile["name"].is_string() || !profile["url"].is_string() ||
      !profile["previous"].is_string()) return result("error", "Invalid server details.");
  name = profile["name"];
  endpoint = profile["url"];
  previous = profile["previous"];
  if (!validProfile(endpoint, name))
    return result("error", "Enter an HTTP or HTTPS base URL without credentials, query or fragment.");
  endpoint = inference::baseEndpoint(endpoint);
  connect = action == "connect";
  auto settings = cfg.inference;
  settings.endpoint = endpoint;
  stop = std::stop_source{};
  try {
    probe = std::async(std::launch::async, test, settings, stop.get_token());
  } catch (const std::system_error&) {
    result("error", "Could not start the server test.");
  }
}

bool Connections::ready() const {
  return probe.valid() && probe.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

void Connections::finish(TuiState& state, Config& cfg) {
  if (!ready()) return;
  inference::EndpointTest outcome;
  try {
    outcome = probe.get();
  } catch (const std::exception&) {
    outcome = {false, "Could not read the server's telemetry."};
  }
  if (stop.stop_requested() || !isInferenceDashboard(state.screen)) return;
  if (!outcome.ok || !connect) return result(outcome.ok ? "tested" : "error", outcome.message);
  auto next = profiles;
  next.erase(previous);
  next[endpoint] = name;
  activate(endpoint, std::move(next), state, cfg);
}

Json Connections::model(const Config& cfg) {
  auto active = demo ? "" : inference::baseEndpoint(cfg.inference.endpoint);
  if (!inference::validEndpoint(active)) active.clear();
  return {{"active", active}, {"profiles", profiles}, {"demo", demo},
          {"reply", std::exchange(reply, Json{})}};
}
}  // namespace aiz::desktop
