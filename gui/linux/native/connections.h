// SPDX-License-Identifier: MIT
#pragma once

#include "model.h"
#include "metrics/inference.h"
#include <future>

namespace aiz::desktop {

// The dashboard worker owns the active setting and saved addresses. The
// asynchronous probe gets a copy and never touches the live monitor.
class Connections {
public:
  using Probe = decltype(&inference::testEndpoint);
  explicit Connections(bool demo, Probe test = inference::testEndpoint);
  ~Connections();
  bool ready() const;
  void command(std::string_view action, std::string_view arg, TuiState& state, Config& cfg);
  void finish(TuiState& state, Config& cfg);
  Json model(const Config& cfg);

private:
  using Profiles = std::map<std::string, std::string>;
  const bool demo;
  const Probe test;
  Profiles profiles;
  std::future<inference::EndpointTest> probe;
  std::stop_source stop;
  std::string name, endpoint, previous;
  bool connect = false;
  Json reply;
  void result(std::string status, std::string message = {});
  bool saveProfiles(Profiles next);
  void activate(const std::string& url, Profiles next, TuiState& state, Config& cfg);
};

}  // namespace aiz::desktop
