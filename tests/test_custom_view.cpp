#include <aiz/bench/bench.h>
#include <aiz/tui/tui_core.h>

#include "test_framework.h"

#include <chrono>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>

namespace {

std::wstring rowText(const aiz::Frame& frame, int y) {
  std::wstring row;
  for (int x = 0; x < frame.width; ++x) row += frame.at(x, y).ch;
  return row;
}

bool shows(const aiz::Frame& frame, std::wstring_view text) {
  for (int y = 0; y < frame.height; ++y) {
    if (rowText(frame, y).find(text) != std::wstring::npos) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("Custom JSON rejects invalid widget bindings and structural errors") {
  std::string error;
  const auto invalid = [&](std::string_view text, std::string_view detail) {
    REQUIRE(!aiz::parseCustomView(text, error));
    REQUIRE(error.find(detail) != std::string::npos);
  };
  invalid(R"({"version":2,"title":"Test","layout":{"type":"text","text":"Hello"}})", "$.version");
  invalid(R"({"version":1,"title":"Test","layout":{"type":"bar","metric":"gpu.power","label":"Power"}})",
          "$.layout.metric");
  invalid(R"({"version":1,"title":"Test","layout":{"type":"bar","metric":"gpu.pcie.rx","label":"PCIe RX"}})",
          "$.layout.metric");
  invalid(R"({"version":1,"title":"Test","layout":{"type":"value","metric":"cpu.core.id","label":"Core"}})",
          "matching repeat");
  invalid(R"({"version":1,"version":2,"title":"Test","layout":{"type":"text","text":"Hello"}})", "duplicate");
  invalid(R"({"version":1,"title":"Test","layout":{"type":"text","text":"unsafe\u001b"}})", "$.layout.text");
}

TEST_CASE("Import validates local JSON and keeps a separate copy without overwriting existing views") {
  namespace fs = std::filesystem;
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto temp = fs::temp_directory_path() / ("ai-z-import-tests-" + std::to_string(id));
  const auto library = temp / "views";
  fs::create_directory(temp);
  const auto source = temp / "generated dashboard.json";
  const std::string json = R"({"version":1,"title":"Generated Dashboard","layout":{"type":"text","text":"Local"}})";
  std::ofstream(source) << json;
  const std::atomic<bool> cancel{false};

  const auto unsupported = aiz::importCustomView("http://example.test/view.json", library, cancel);
  REQUIRE(!unsupported.entry);
  REQUIRE(unsupported.error.find("HTTPS") != std::string::npos);
  REQUIRE(!fs::exists(library));
  const auto credentials = aiz::importCustomView("https://user:password@example.test/view.json", library, cancel);
  REQUIRE(!credentials.entry);
  REQUIRE(credentials.error.find("credentials") != std::string::npos);

  const auto localName = source.u8string();
  const std::string path(localName.begin(), localName.end());
  const auto first = aiz::importCustomView(" \"" + path + "\" ", library, cancel);
  REQUIRE(first.entry.has_value());
  REQUIRE(first.entry->id == "user:imported-generated-dashboard.json");
  const auto second = aiz::importCustomView(path, library, cancel);
  REQUIRE(second.entry.has_value());
  REQUIRE(second.entry->id == "user:imported-generated-dashboard-2.json");

  std::ofstream(source) << "{}";
  const auto invalid = aiz::importCustomView(path, library, cancel);
  REQUIRE(!invalid.entry);
  REQUIRE(invalid.error.find("$.version") != std::string::npos);
  fs::remove(source);
  REQUIRE(aiz::loadCustomViews(library).size() == 6);
  for (const auto& imported : {first.entry->id, second.entry->id}) {
    const auto copy = library / imported.substr(5);
    {
      std::ifstream in(copy);
      const std::string saved{std::istreambuf_iterator<char>(in), {}};
      REQUIRE(saved == json);
    }
    fs::remove(copy);
  }
  fs::remove(library);
  fs::remove(temp);
}

TEST_CASE("Config lists bundled dashboards and the fourth view uses the selected preset") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  REQUIRE(state.customViews.size() == 4);
  for (const auto& entry : state.customViews) REQUIRE(entry.definition.has_value());

  aiz::Frame frame;
  const aiz::Viewport size{80, 20};
  aiz::applyCommand(state, cfg, aiz::Command::NavConfig, size);
  aiz::applyCommand(state, cfg, aiz::Command::NextConfigColumn, size);
  aiz::applyCommand(state, cfg, aiz::Command::NextConfigColumn, size);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"[*]    Compute Grid"));
  REQUIRE(shows(frame, L"GPU Fleet"));
  REQUIRE(shows(frame, L"System Overview"));
  REQUIRE(shows(frame, L"Compact Meters"));

  aiz::applyCommand(state, cfg, aiz::Command::Down, size);
  aiz::applyCommand(state, cfg, aiz::Command::Activate, size);
  aiz::applyCommand(state, cfg, aiz::Command::Back, size);
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom, size);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(cfg.customView == "builtin:gpu-fleet");
  REQUIRE(shows(frame, L"Custom | GPU Fleet"));
  REQUIRE(shows(frame, L"No GPUs detected"));
  REQUIRE(shows(frame, L"4Custom"));

  cfg.customView = "user:deleted.json";
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"Custom | Compute Grid"));
  REQUIRE(shows(frame, L"Saved view unavailable"));
}

TEST_CASE("The custom preview browser flips through valid views without selecting them") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.customViews.insert(state.customViews.begin() + 2, {"user:bad.json", "bad.json", {}, "Invalid JSON", false});
  const aiz::Viewport size{80, 20};
  aiz::Frame frame;
  const auto key = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd, size); };
  key(aiz::Command::NavConfig);
  key(aiz::Command::NextConfigColumn);
  key(aiz::Command::NextConfigColumn);
  key(aiz::Command::Down);
  key(aiz::Command::ViewCustom);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(state.screen == aiz::Screen::CustomPreview);
  REQUIRE(shows(frame, L"Preview 2/4 | GPU Fleet"));
  REQUIRE(cfg.customView == "builtin:compute-grid");

  key(aiz::Command::CycleCustomViews);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"Preview 3/4 | System Overview"));
  key(aiz::Command::Back);
  REQUIRE(state.screen == aiz::Screen::Config);
  REQUIRE(state.customViews[state.customViewSel].title == "System Overview");
  REQUIRE(cfg.customView == "builtin:compute-grid");

  key(aiz::Command::ViewCustom);
  key(aiz::Command::Activate);
  REQUIRE(state.screen == aiz::Screen::Config);
  REQUIRE(cfg.customView == "builtin:system-overview");
}

TEST_CASE("The cycle shortcut wraps through valid dashboards and leaves the chosen view unchanged") {
  aiz::Config cfg;
  cfg.customView = "builtin:system-overview";
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.customViews.insert(state.customViews.begin() + 3, {"user:bad.json", "bad.json", {}, "Invalid JSON", false});
  const aiz::Viewport size{80, 20};
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd, std::wstring_view title) {
    aiz::applyCommand(state, cfg, cmd, size);
    aiz::renderFrame(frame, size, state, cfg, true);
    REQUIRE(shows(frame, title));
  };
  press(aiz::Command::CycleCustomViews, L"Custom | System Overview");
  REQUIRE(shows(frame, L"5Cycle"));
  state.customScroll = 10;
  press(aiz::Command::CycleCustomViews, L"Custom | Compact Meters");
  REQUIRE(state.customScroll == 0);
  press(aiz::Command::CycleCustomViews, L"Custom | Compute Grid");
  press(aiz::Command::ViewCustom, L"Custom | System Overview");
  REQUIRE(cfg.customView == "builtin:system-overview");
}

TEST_CASE("A custom dashboard reflows and distinguishes zero from absent history samples") {
  aiz::Config cfg;
  cfg.timelineSamples = 3;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.latest.cpu = aiz::Sample{75.0, "%", ""};
  state.latest.cpuMax = aiz::Sample{96.0, "%", ""};
  state.customHistory.cpu.push(0.0);
  state.customHistory.cpu.push(std::numeric_limits<double>::quiet_NaN());
  state.customHistory.cpu.push(75.0);
  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {80, 24}, state, cfg, true);
  REQUIRE(rowText(frame, 1).find(L"CPU: 75.0%") != std::wstring::npos);
  REQUIRE(rowText(frame, 1).find(L"Hottest core: 96.0%") != std::wstring::npos);
  REQUIRE(frame.at(36, 6).ch == L'\u00B7');
  REQUIRE(frame.at(37, 6).ch == L' ');
  REQUIRE(frame.at(38, 6).ch == L'\u2593');

  const aiz::Viewport narrow{44, 13};
  aiz::renderFrame(frame, narrow, state, cfg, true);
  REQUIRE(rowText(frame, 7).find(L"Hottest core: 96.0%") != std::wstring::npos);
  REQUIRE(!shows(frame, L"Power and thermals"));
  for (int i = 0; i < 5; ++i) aiz::applyCommand(state, cfg, aiz::Command::CustomPageDown, narrow);
  aiz::renderFrame(frame, narrow, state, cfg, true);
  REQUIRE(shows(frame, L"Power and thermals"));
  REQUIRE(shows(frame, L"GPU temperature: N/A"));
}

TEST_CASE("Custom GPU metrics show per-adapter readings and PCIe history") {
  aiz::Config cfg;
  aiz::TuiState state;
  std::string error;
  state.overrideView = aiz::parseCustomView(R"({
    "version": 1, "title": "GPU metrics",
    "layout": {"type": "repeat", "source": "gpus", "maxColumns": 2, "minItemWidth": 35,
      "item": {"type": "column", "children": [
        {"type": "bar", "label": "Memory activity", "metric": "gpu.memory.activity"},
        {"type": "bar", "label": "Encoder", "metric": "gpu.encoder.usage"},
        {"type": "bar", "label": "Decoder", "metric": "gpu.decoder.usage"},
        {"type": "value", "label": "Memory clock", "metric": "gpu.memory.clock"},
        {"type": "timeline", "label": "PCIe RX", "metric": "gpu.pcie.rx", "height": 2},
        {"type": "value", "label": "PCIe TX", "metric": "gpu.pcie.tx"}
      ]}
    }
  })", error);
  REQUIRE(state.overrideView.has_value());

  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  auto& first = state.latest.gpus[0];
  first.memActivityPct = 12.0;
  first.encoderUtilPct = 26.0;
  first.decoderUtilPct = 0.0;
  first.memClockMHz = 8751;
  first.pcieRxMBps = 0.0;
  first.pcieTxMBps = 73.5;
  auto& second = state.latest.gpus[1];
  second.memUtilPct = 72.0;  // A backend with only VRAM occupancy.
  second.pcieTxMBps = 21.0;
  state.customHistory.gpus.resize(2);
  state.customHistory.gpus[0].pcieRx.push(154.5);
  state.customHistory.gpus[0].pcieRx.push(0.0);

  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {100, 24}, state, cfg, true);
  REQUIRE(shows(frame, L"Memory activity: 12.0%"));
  REQUIRE(shows(frame, L"Memory activity: N/A"));
  REQUIRE(shows(frame, L"Encoder: 26.0%"));
  REQUIRE(shows(frame, L"Decoder: 0.0%"));
  REQUIRE(shows(frame, L"Memory clock: 8751.0 MHz"));
  REQUIRE(shows(frame, L"PCIe RX: 0.0 MB/s / 154.5 MB/s"));
  REQUIRE(shows(frame, L"PCIe RX: N/A"));
  REQUIRE(shows(frame, L"PCIe TX: 73.5 MB/s"));
  REQUIRE(shows(frame, L"PCIe TX: 21.0 MB/s"));
}
