// SPDX-License-Identifier: MIT
#pragma once

#include "connections.h"
#include <aiz/platform/config_paths.h>

namespace aiz::desktop {

// The Windows collector publishes one sample for both the detail views and
// the dashboard. Reading or resizing a page never advances its history.
class WindowsDashboard {
public:
  WindowsDashboard();
  ~WindowsDashboard();
  void publish(TelemetrySnapshot sample, std::vector<std::string> ids,
               std::vector<std::string> names, unsigned interval);
  void processes(std::vector<ProcessEntry> rows);
  Json read(std::string_view screen, int width, std::string_view command);

private:
  void monitorServers();
  void configure(std::string_view settings);
  std::mutex mutex;
  const std::filesystem::path directory = platform::configDirectory() / "views";
  Config cfg = Config::load();
  unsigned refreshMs = cfg.refreshMs;
  Connections connections{false};
  TuiState state;
  std::vector<std::string> adapters;
  std::string message;
  std::atomic<bool> cancel{false};
  std::future<ViewImportResult> importing;
  inference::Monitor monitor;
  InferenceConfig requested;
  SampleClock::time_point nextRequest{};
  std::stop_source stop;
  std::future<std::vector<InferenceTelemetry>> pending;
};

}  // namespace aiz::desktop
