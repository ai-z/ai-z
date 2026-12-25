#include <aiz/bench/bench.h>
#include <aiz/tui/tui_core.h>
#include <nlohmann/json.hpp>

#include "../src/aiz/agent.h"
#include "test_framework.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>

namespace {

std::wstring rowText(const aiz::Frame& frame, int y) {
  std::wstring row;
  for (int x = 0; x < frame.width; ++x) row += frame.at(x, y).ch;
  return row;
}

bool showsReading(const aiz::Frame& frame, std::wstring_view name, std::wstring_view value) {
  for (int y = 0; y < frame.height; ++y) {
    const auto row = rowText(frame, y);
    if (row.find(name) != std::wstring::npos && row.find(value) != std::wstring::npos) return true;
  }
  return false;
}

bool shows(const aiz::Frame& frame, std::wstring_view text) {
  for (int y = 0; y < frame.height; ++y) {
    if (rowText(frame, y).find(text) != std::wstring::npos) return true;
  }
  return false;
}

// Picker confirmation and S both persist settings. Never touch the user's config.
struct TemporaryConfig {
  std::filesystem::path dir = std::filesystem::temp_directory_path() /
      ("ai-z-view-options-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::string old = std::getenv("XDG_CONFIG_HOME") ? std::getenv("XDG_CONFIG_HOME") : "";
  static void set(const std::string& path) {
#if defined(_WIN32)
    _putenv_s("XDG_CONFIG_HOME", path.c_str());
#else
    if (path.empty()) unsetenv("XDG_CONFIG_HOME");
    else setenv("XDG_CONFIG_HOME", path.c_str(), 1);
#endif
  }
  TemporaryConfig() { set(dir.string()); }
  ~TemporaryConfig() {
    set(old);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
  }
};

}  // namespace

TEST_CASE("Assistant resources work without a checkout or saved config and keep personal settings private") {
  TemporaryConfig temp;
  const auto resource = [](std::string_view name) {
    std::ostringstream out;
    REQUIRE(aiz::printAgentResource(name, out));
    return out.str();
  };
  const auto paths = nlohmann::json::parse(resource("paths"));
  REQUIRE(std::filesystem::path(paths.at("config").get<std::string>()) == aiz::Config::path());
  REQUIRE(std::filesystem::path(paths.at("views").get<std::string>()) == temp.dir / "ai-z" / "views");
  const auto schema = nlohmann::json::parse(resource("schema"));
  REQUIRE(schema.at("properties").at("version").at("const") == 1);
  const auto guide = resource("guide");
  const auto start = guide.find("```json\n");
  REQUIRE(start != std::string::npos);
  const auto end = guide.find("\n```", start);
  REQUIRE(end != std::string::npos);
  std::string error;
  REQUIRE(aiz::parseCustomView(guide.substr(start + 8, end - start - 8), error).has_value());
  REQUIRE(!std::filesystem::exists(temp.dir));

  aiz::Config cfg;
  cfg.inference.endpoint = "http://private.example";
  cfg.colorTheme = aiz::ColorTheme::Colorful;
  REQUIRE(cfg.save());
  REQUIRE(resource("prompt") == aiz::agentPrompt() + "\n");
  REQUIRE(aiz::agentPrompt().find("--agent guide") != std::string::npos);
  REQUIRE(aiz::agentPrompt().find("private.example") == std::string::npos);
  const auto defaults = resource("defaults");
  REQUIRE(defaults.find("private.example") == std::string::npos);
  REQUIRE(defaults.find("colorTheme=classic") != std::string::npos);
  REQUIRE(aiz::Config::load().colorTheme == aiz::ColorTheme::Colorful);
}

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
  REQUIRE(aiz::loadCustomViews(library).size() == 5);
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

TEST_CASE("The Custom picker saves a preset independently of the System Overview home screen") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  REQUIRE(state.customViews.size() == 3);
  for (const auto& entry : state.customViews) REQUIRE(entry.definition.has_value());

  aiz::Frame frame;
  const aiz::Viewport size{80, 20};
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"System Overview"));
  REQUIRE(shows(frame, L"CPU history"));
  REQUIRE(shows(frame, L"V Configure this view"));
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom, size);
  aiz::applyCommand(state, cfg, aiz::Command::ChooseCustomView, size);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"[*]    Compute Grid"));
  REQUIRE(shows(frame, L"GPU Fleet"));
  REQUIRE(!shows(frame, L"System Overview"));
  REQUIRE(shows(frame, L"Compact Meters"));

  aiz::applyCommand(state, cfg, aiz::Command::Down, size);
  aiz::applyCommand(state, cfg, aiz::Command::Activate, size);
  aiz::applyCommand(state, cfg, aiz::Command::Back, size);
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom, size);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(cfg.customView == "builtin:gpu-fleet");
  REQUIRE(aiz::Config::load().customView == cfg.customView);
  REQUIRE(shows(frame, L"Custom | GPU Fleet"));
  REQUIRE(shows(frame, L"No GPUs detected"));
  REQUIRE(shows(frame, L"4Custom"));

  cfg.customView = "user:deleted.json";
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"Custom | Compute Grid"));
  REQUIRE(shows(frame, L"Saved view unavailable"));
}

TEST_CASE("The custom preview browser flips through valid views without selecting them") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.customViews.insert(state.customViews.begin() + 2, {"user:bad.json", "bad.json", {}, "Invalid JSON", false});
  const aiz::Viewport size{80, 20};
  aiz::Frame frame;
  const auto key = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd, size); };
  key(aiz::Command::ViewCustom);
  key(aiz::Command::ChooseCustomView);
  key(aiz::Command::Down);
  key(aiz::Command::ViewCustom);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(state.screen == aiz::Screen::CustomPreview);
  REQUIRE(shows(frame, L"Preview 2/3 | GPU Fleet"));
  REQUIRE(!shows(frame, L"Cycle"));
  REQUIRE(cfg.customView == "builtin:compute-grid");

  key(aiz::Command::CycleCustomViews);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"Preview 3/3 | Compact Meters"));
  key(aiz::Command::Back);
  REQUIRE(state.screen == aiz::Screen::CustomPicker);
  REQUIRE(state.customViews[state.customViewSel].title == "Compact Meters");
  REQUIRE(cfg.customView == "builtin:compute-grid");

  key(aiz::Command::ViewCustom);
  key(aiz::Command::Activate);
  REQUIRE(state.screen == aiz::Screen::Custom);
  REQUIRE(cfg.customView == "builtin:compact-meters");
}

TEST_CASE("Cycling remembers the last dashboard for key 4 without overwriting the saved choice") {
  aiz::Config cfg;
  cfg.customView = "builtin:gpu-fleet";
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.customViews.insert(state.customViews.begin() + 2, {"user:bad.json", "bad.json", {}, "Invalid JSON", false});
  const aiz::Viewport size{80, 20};
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd, std::wstring_view title) {
    aiz::applyCommand(state, cfg, cmd, size);
    aiz::renderFrame(frame, size, state, cfg, true);
    REQUIRE(shows(frame, title));
  };
  press(aiz::Command::CycleCustomViews, L"Custom | GPU Fleet");
  REQUIRE(rowText(frame, 0).ends_with(L"5 Cycle views   V Configure this view "));
  REQUIRE(rowText(frame, frame.height - 2).find(L"Cycle") == std::wstring::npos);
  REQUIRE(rowText(frame, frame.height - 1).find(L"Cycle") == std::wstring::npos);
  state.customScroll = 10;
  press(aiz::Command::CycleCustomViews, L"Custom | Compact Meters");
  REQUIRE(state.customScroll == 0);
  press(aiz::Command::CycleCustomViews, L"Custom | Compute Grid");
  press(aiz::Command::ViewOverview, L"CPU history");
  REQUIRE(!shows(frame, L"Cycle"));
  press(aiz::Command::ViewCustom, L"Custom | Compute Grid");
  REQUIRE(cfg.customView == "builtin:gpu-fleet");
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
  REQUIRE(rowText(frame, 0).ends_with(L"5 Cycle   V Edit "));
  REQUIRE(rowText(frame, frame.height - 2).find(L"Cycle") == std::wstring::npos);
  REQUIRE(shows(frame, L"PgUp/PgDn Scroll"));
  REQUIRE(rowText(frame, 7).find(L"Hottest core: 96.0%") != std::wstring::npos);
  REQUIRE(!shows(frame, L"Power and thermals"));
  for (int i = 0; i < 5; ++i) aiz::applyCommand(state, cfg, aiz::Command::CustomPageDown, narrow);
  aiz::renderFrame(frame, narrow, state, cfg, true);
  REQUIRE(shows(frame, L"Power and thermals"));
  REQUIRE(shows(frame, L"GPU temperature: N/A"));

  aiz::renderFrame(frame, {32, 13}, state, cfg, true);
  REQUIRE(rowText(frame, 0).starts_with(L"Compute Grid"));
  REQUIRE(rowText(frame, 0).ends_with(L"5 Cycle   V Edit "));
  REQUIRE(rowText(frame, frame.height - 2).starts_with(L"4 Choose view   I Import   ↑↓"));
  REQUIRE(rowText(frame, frame.height - 1).starts_with(L"ESC 1 2 3 4 F4"));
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
  second.videoActivityPct = 24;  // Explicit split metrics must still be unavailable.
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
  REQUIRE(shows(frame, L"Encoder: N/A"));
  REQUIRE(shows(frame, L"Decoder: N/A"));
  REQUIRE(shows(frame, L"Memory clock: 8751.0 MHz"));
  REQUIRE(shows(frame, L"PCIe RX: 0.0 MB/s / 154.5 MB/s"));
  REQUIRE(shows(frame, L"PCIe RX: N/A"));
  REQUIRE(shows(frame, L"PCIe TX: 73.5 MB/s"));
  REQUIRE(shows(frame, L"PCIe TX: 21.0 MB/s"));
}

TEST_CASE("PCIe views distinguish per-direction capacity, combined traffic and unavailable counters") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  auto& radeon = state.latest.gpus[0];
  radeon.pcieLinkGen = 4;
  radeon.pcieLinkWidth = 16;
  radeon.pcieTrafficNote = "No traffic counters";
  auto& instinct = state.latest.gpus[1];
  instinct.pcieLinkGen = 5;
  instinct.pcieLinkWidth = 16;
  instinct.pcieCombinedGBps = 0.0;
  state.customHistory.gpus.resize(2);
  state.customHistory.gpus[1].pcieTotal.push(12);
  state.customHistory.gpus[1].pcieTotal.push(0);
  std::string error;
  state.overrideView = aiz::parseCustomView(R"({
    "version":1,"title":"PCIe","layout":{"type":"repeat","source":"gpus","maxColumns":2,
      "item":{"type":"column","children":[
        {"type":"value","label":"Link","metric":"gpu.pcie.link"},
        {"type":"value","label":"Capacity","metric":"gpu.pcie.capacity"},
        {"type":"value","label":"Status","metric":"gpu.pcie.status"},
        {"type":"timeline","label":"Total","metric":"gpu.pcie.total","height":2},
        {"type":"value","label":"RX","metric":"gpu.pcie.rx"}
      ]}}
  })", error);
  REQUIRE(state.overrideView);
  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {100, 24}, state, cfg, false);
  REQUIRE(shows(frame, L"Link: Gen4 x16"));
  REQUIRE(shows(frame, L"Capacity: 31.5 GB/s"));
  REQUIRE(shows(frame, L"Capacity: 63.0 GB/s"));
  REQUIRE(shows(frame, L"Status: No traffic counters"));
  REQUIRE(shows(frame, L"Status: Combined only"));
  REQUIRE(shows(frame, L"Total: N/A"));
  REQUIRE(shows(frame, L"Total: 0.0 GB/s / 12.0 GB/s"));
  REQUIRE(!shows(frame, L"RX: 0.0"));

  aiz::applyCommand(state, cfg, aiz::Command::ViewTimelines);
  aiz::applyCommand(state, cfg, aiz::Command::CyclePreset);
  aiz::renderFrame(frame, {120, 52}, state, cfg, false);
  REQUIRE(shows(frame, L"▾ GPU 0"));
  REQUIRE(showsReading(frame, L"PCIe RX/TX", L"N/A"));
  REQUIRE(shows(frame, L"No traffic counters"));
  REQUIRE(shows(frame, L"Gen4 x16 31.5 GB/s each way"));
  REQUIRE(shows(frame, L"▾ GPU 1"));
  REQUIRE(showsReading(frame, L"PCIe RX+TX", L"0.0 GB/s"));
  REQUIRE(!shows(frame, L"Total PCIe RX"));

  radeon.pcieTrafficNote.clear();
  radeon.pcieEstimated = true;
  radeon.pcieRxMBps = 0.0;
  radeon.pcieTxMBps = 1024.0;
  REQUIRE(radeon.pcieTotalGBps() == 1.073741824);
  state.latest.pcieRx = aiz::Sample{0.0, "MB/s", "pcie_bw"};
  aiz::applyCommand(state, cfg, aiz::Command::ViewBars);
  aiz::renderFrame(frame, {100, 40}, state, cfg, false);
  REQUIRE(showsReading(frame, L"Total PCIe est. RX", L"0.0 MB/s"));
  REQUIRE(shows(frame, L"▾ GPU 1"));
  REQUIRE(showsReading(frame, L"PCIe RX+TX", L"0.0 GB/s"));
}

TEST_CASE("GPU Fleet renders board sensors independently for two adapters") {
  aiz::Config cfg;
  cfg.customView = "builtin:gpu-fleet";
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  auto& gpu = state.latest.gpus[0];
  gpu.hotspotC = 65;
  gpu.memoryTempC = 52;
  gpu.powerLimitWatts = 300;
  gpu.voltageMv = 940;
  gpu.fanRpm = 0;
  gpu.fanPct = 0;
  gpu.gttUsedGiB = 1.5;
  gpu.gttTotalGiB = 23;
  gpu.videoActivityPct = 0;
  gpu.throttled = false;
  gpu.eccCorrectable = 4294967300ULL;
  gpu.eccUncorrectable = 0;
  gpu.eccDeferred = 1;
  state.latest.gpus[1].fanRpm = 1324;
  state.latest.gpus[1].encoderUtilPct = 26;
  state.latest.gpus[1].decoderUtilPct = 0;
  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {208, 56}, state, cfg, false);
  REQUIRE(shows(frame, L"Hotspot: 65.0"));
  REQUIRE(shows(frame, L"Hotspot: N/A"));
  REQUIRE(shows(frame, L"VRAM temp: 52.0"));
  REQUIRE(shows(frame, L"Power limit: 300.0 W"));
  REQUIRE(shows(frame, L"Core voltage: 940.0 mV"));
  REQUIRE(shows(frame, L"Fan: 0.0 RPM"));
  REQUIRE(shows(frame, L"Fan: 1324.0 RPM"));
  REQUIRE(shows(frame, L"Fan duty: 0.0%"));
  REQUIRE(shows(frame, L"GTT used: 1.5 GiB"));
  REQUIRE(shows(frame, L"GTT total: 23.0 GiB"));
  REQUIRE(shows(frame, L"Video (VCN): 0.0%"));
  REQUIRE(!shows(frame, L"Video activity:"));
  REQUIRE(shows(frame, L"Encoder: 26.0%"));
  REQUIRE(shows(frame, L"Decoder: 0.0%"));
  REQUIRE(!shows(frame, L"Encoder: N/A"));
  REQUIRE(!shows(frame, L"Decoder: N/A"));
  REQUIRE(shows(frame, L"Throttle flag: No"));
  REQUIRE(shows(frame, L"Throttle flag: N/A"));
  REQUIRE(shows(frame, L"ECC correctable: 4294967300"));
  REQUIRE(shows(frame, L"ECC uncorrectable: 0"));
  REQUIRE(shows(frame, L"ECC deferred: 1"));
}

TEST_CASE("Sensor timelines keep separate histories and reject invalid widget types") {
  std::string error;
  REQUIRE(!aiz::parseCustomView(R"({"version":1,"title":"Test","layout":{
    "type":"bar","metric":"gpu.fan.rpm","label":"Fan"}})", error));
  REQUIRE(!aiz::parseCustomView(R"({"version":1,"title":"Test","layout":{
    "type":"timeline","metric":"gpu.ecc.correctable","label":"Errors"}})", error));
  aiz::Config cfg;
  aiz::TuiState state;
  state.overrideView = aiz::parseCustomView(R"({
    "version":1,"title":"Test","layout":{"type":"repeat","source":"gpus","maxColumns":2,
      "item":{"type":"column","children":[
        {"type":"timeline","label":"Video","metric":"gpu.video.activity","height":2},
        {"type":"bar","label":"Fan duty","metric":"gpu.fan.usage"},
        {"type":"timeline","label":"GTT","metric":"gpu.gtt.used","height":2}
      ]}}
  })", error);
  REQUIRE(state.overrideView);
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  state.latest.gpus[0].videoActivityPct = 0;
  state.latest.gpus[1].gttUsedGiB = 1.5;
  state.customHistory.gpus.resize(2);
  state.customHistory.gpus[0].videoActivityPct.push(50);
  state.customHistory.gpus[0].videoActivityPct.push(0);
  state.customHistory.gpus[1].gttUsedGiB.push(2);
  state.customHistory.gpus[1].gttUsedGiB.push(1.5);
  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {112, 24}, state, cfg, false);
  REQUIRE(shows(frame, L"Video: 0.0%"));
  REQUIRE(shows(frame, L"Video: N/A"));
  REQUIRE(shows(frame, L"GTT: 1.5 GiB / 2.0 GiB"));
  REQUIRE(shows(frame, L"GTT: N/A"));
}

TEST_CASE("Adaptive video bars preserve split counters and keep mixed GPU rows visible") {
  aiz::Config cfg;
  aiz::TuiState state;
  std::string error;
  state.overrideView = aiz::parseCustomView(R"({
    "version":1,"title":"Video","layout":{"type":"repeat","source":"gpus","maxColumns":1,
      "item":{"type":"gpuVideoBars"}}
  })", error);
  REQUIRE(state.overrideView);
  state.customGpuCount = 3;
  state.latest.gpus.resize(3);
  state.latest.gpus[0].videoActivityPct = 43;
  state.latest.gpus[1].videoActivityPct = 82;
  state.latest.gpus[1].encoderUtilPct = 0;
  state.latest.gpus[1].decoderUtilPct = 16;
  state.latest.gpus[2].videoActivityPct = 0;
  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {64, 18}, state, cfg, false);
  REQUIRE(shows(frame, L"Video (VCN): 43.0%"));
  REQUIRE(shows(frame, L"Video (VCN): 0.0%"));
  REQUIRE(!shows(frame, L"Video (VCN): 82.0%"));
  REQUIRE(shows(frame, L"Encoder: 0.0%"));
  REQUIRE(shows(frame, L"Decoder: 16.0%"));
  REQUIRE(!shows(frame, L"N/A"));

  state.latest.gpus[0].videoActivityPct.reset();
  aiz::renderFrame(frame, {64, 18}, state, cfg, false);
  REQUIRE(shows(frame, L"Encoder: N/A"));
  REQUIRE(shows(frame, L"Decoder: N/A"));
  REQUIRE(!shows(frame, L"Video (VCN): 43.0%"));
}

TEST_CASE("Combined-only video replaces the split panels in bars and timelines") {
  aiz::Config cfg;
  cfg.showGpuEnc = true;
  cfg.showGpuDec = false;
  cfg.showGpuEncBars = false;
  cfg.showGpuDecBars = true;
  aiz::TuiState state;
  state.latest.gpus.resize(1);
  state.latest.gpus[0].videoActivityPct = 31;
  state.customHistory.gpus.resize(1);
  state.customHistory.gpus[0].videoActivityPct.push(31);
  aiz::Frame frame;
  for (const auto cmd : {aiz::Command::ViewBars, aiz::Command::ViewTimelines}) {
    aiz::applyCommand(state, cfg, cmd);
    if (cmd == aiz::Command::ViewBars) aiz::applyCommand(state, cfg, aiz::Command::CyclePreset);
    aiz::renderFrame(frame, {120, 90}, state, cfg, false);
    REQUIRE(showsReading(frame, L"Video (VCN)", L"31.0 %"));
    REQUIRE(!shows(frame, L" Enc"));
    REQUIRE(!shows(frame, L" Dec"));
  }
  cfg.showGpuEnc = false;
  aiz::renderFrame(frame, {120, 90}, state, cfg, false);
  REQUIRE(!shows(frame, L"Video (VCN)"));
}

TEST_CASE("Inference auto-hides, preserves per-server rates and renders the same summary on Timelines") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  aiz::Frame frame;
  const auto draw = [&] { aiz::renderFrame(frame, {100, 40}, state, cfg, false); };
  draw();
  REQUIRE(!shows(frame, L"LLM  "));
  REQUIRE(rowText(frame, 1).find(L"CPU history") == 0);
  aiz::InferenceTelemetry a;
  a.id = "one";
  a.engine = "llama.cpp";
  a.source = "slots + journal";
  a.generation = 0;
  a.lastGeneration = 54.2;
  a.active = 0;
  aiz::InferenceTelemetry b;
  b.id = "two";
  b.engine = "vLLM";
  b.source = "metrics";
  b.generation = 15.2;
  b.prompt = 520;
  b.kvPct = 24;
  b.ttftMs = 50;
  state.latest.inference = {a, b};
  state.customHistory.inference[a.id].generation.push(33);
  state.customHistory.inference[b.id].generation.push(72);
  draw();
  REQUIRE(shows(frame, L"slots + journal"));
  REQUIRE(shows(frame, L"Generation  0.0 tok/s"));
  REQUIRE(shows(frame, L"Last  54.2 tok/s"));
  REQUIRE(shows(frame, L"Generation  15.2 tok/s"));
  REQUIRE(shows(frame, L"KV cache  24.0%"));
  REQUIRE(shows(frame, L"TTFT  50.0 ms"));
  aiz::applyCommand(state, cfg, aiz::Command::ViewTimelines);
  draw();
  REQUIRE(showsReading(frame, L"Generation", L"0.0 tok/s"));
  REQUIRE(shows(frame, L"LLM  vLLM"));
  std::string error;
  state.overrideView = aiz::parseCustomView(R"({"version":1,"title":"Servers","layout":{
    "type":"repeat","source":"llms","item":{"type":"column","children":[
      {"type":"value","label":"Engine","metric":"llm.engine"},
      {"type":"timeline","label":"Rate","metric":"llm.generation","height":2},
      {"type":"bar","label":"Cache","metric":"llm.kv.usage"}
    ]}}})", error);
  REQUIRE(state.overrideView.has_value());
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  draw();
  REQUIRE(shows(frame, L"Rate: 0.0 tok/s / 33.0 tok/s"));
  REQUIRE(shows(frame, L"Rate: 15.2 tok/s / 72.0 tok/s"));
  REQUIRE(shows(frame, L"Cache: N/A"));
  REQUIRE(shows(frame, L"Cache: 24.0%"));
  for (int w : {1, 9, 20, 50}) aiz::renderFrame(frame, {w, 5}, state, cfg, false);
}

TEST_CASE("Help keeps the description, supported GPUs, languages and links in the first column") {
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::NavHelp);
  const std::wstring_view docs = L"https://www.ai-z.org/docs/";
  const std::wstring_view github = L"https://github.com/ai-z/ai-z";
  const auto linkCells = [&] {
    return std::count_if(frame.cells.begin(), frame.cells.end(), [](const auto& cell) {
      return static_cast<aiz::Style>(cell.style) == aiz::Style::Link;
    });
  };
  for (int width : {32, 79, 80, 120, 160}) {
    aiz::renderFrame(frame, {width, 24}, state, cfg, false);
    const auto paramsX = rowText(frame, 0).find(L"Params:");
    if (width >= 80) REQUIRE(paramsX != std::wstring::npos);
    std::wstring first;
    for (int y = 0; y < frame.height - 1; ++y) {
      const auto line = rowText(frame, y);
      if (paramsX != line.npos) REQUIRE(line.substr(paramsX - 3, 3) == L"   ");
      first += line.substr(0, paramsX) + L"\n";
    }
    REQUIRE(first.find(L"Monitor CPU, GPU and NPU") != first.npos);
    REQUIRE(first.find(L"Run AI and memory benchmarks.") != first.npos);
    REQUIRE(first.find(L"NVIDIA, AMD and Intel") != first.npos);
    REQUIRE(first.find(L"English, Simplified Chinese") != first.npos);
    REQUIRE(first.find(docs) < first.find(github));
    REQUIRE(first.find(github) < first.find(L"Pages:"));
    REQUIRE(linkCells() == static_cast<int>(docs.size() + github.size()));
    const auto footer = rowText(frame, frame.height - 1);
    REQUIRE(footer.find(L"Esc: back") != footer.npos);
    REQUIRE(footer.find(L"Q Quit") != footer.npos);
    REQUIRE(first.find(L"Esc: back") == first.npos);
  }
  aiz::renderFrame(frame, {20, 12}, state, cfg, false);
  REQUIRE(linkCells() == 0);
}

TEST_CASE("Help places the full CLI parameter list beside the page shortcuts") {
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::NavHelp);
  for (int width : {80, 120}) {
    aiz::renderFrame(frame, {width, 24}, state, cfg, false);
    REQUIRE(showsReading(frame, L"AI-Z ", L"Params:"));
    REQUIRE(!shows(frame, L"Options:"));
    REQUIRE(shows(frame, L"Windows diagnostics:"));
    REQUIRE(shows(frame, L"Space Pause"));
    std::size_t column = std::wstring::npos;
    for (int y = 0; y < frame.height; ++y) {
      const auto line = rowText(frame, y);
      if (line.find(L"Params:") != line.npos) column = line.find(L"Params:");
      if (line.find(L"--") != line.npos) REQUIRE(line.find(L"--") == column);
    }
    for (const auto* syntax : {L"--debug", L"--view FILE", L"--check-view FILE", L"--lang TAG",
                               L"--agent guide|prompt|paths|schema|defaults", L"--help, -h", L"--version",
                               L"dmon [options]", L"--hardware", L"--benchmark", L"--bench-report", L"--snapshot", L"--format FMT",
                               L"--snapshot-loop [MS]", L"--diag-pcie", L"--diag-adlx", L"--diag-igcl",
                               L"--diag-igcl-full", L"--diag-d3dkmt", L"--diag-pdh-gpu"})
      REQUIRE(shows(frame, syntax));
    aiz::applyCommand(state, cfg, aiz::Command::HelpPageDown, {width, 24});
    aiz::renderFrame(frame, {width, 24}, state, cfg, false);
    REQUIRE(shows(frame, L"P Pin"));
    REQUIRE(shows(frame, L"F2 Hardware"));
    REQUIRE(shows(frame, L"Params:"));
    REQUIRE(shows(frame, L"--diag-pdh-gpu"));
    aiz::applyCommand(state, cfg, aiz::Command::HelpPageUp, {width, 24});
  }
}

TEST_CASE("Help keeps parameters reachable on narrow and short screens") {
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  aiz::Viewport size{42, 14};
  const auto press = [&](aiz::Command cmd) {
    aiz::applyCommand(state, cfg, cmd, size);
    aiz::renderFrame(frame, size, state, cfg, false);
  };
  press(aiz::Command::NavHelp);
  REQUIRE(shows(frame, L"Tab Params"));
  press(aiz::Command::NextSection);
  REQUIRE(shows(frame, L"Params:"));
  REQUIRE(shows(frame, L"--debug"));
  press(aiz::Command::HelpPageDown);
  REQUIRE(shows(frame, L"--snapshot-loop [MS]"));
  press(aiz::Command::HelpPageDown);
  REQUIRE(shows(frame, L"--diag-pdh-gpu"));
  REQUIRE(shows(frame, L"Esc: back"));
  press(aiz::Command::NextSection);
  REQUIRE(shows(frame, L"Pages:"));
  size = {80, 12};
  press(aiz::Command::Down);
  REQUIRE(showsReading(frame, L"Monitor CPU", L"--debug"));
  press(aiz::Command::HelpPageDown);
  press(aiz::Command::HelpPageDown);
  REQUIRE(shows(frame, L"--diag-pdh-gpu"));
  press(aiz::Command::HelpPageUp);
  REQUIRE(shows(frame, L"--snapshot-loop [MS]"));
  press(aiz::Command::HelpPageUp);
  press(aiz::Command::Up);
  REQUIRE(showsReading(frame, L"AI-Z ", L"Params:"));
  press(aiz::Command::Back);
  REQUIRE(state.screen == aiz::Screen::Overview);
}

TEST_CASE("Config places examples left of settings and stacks the assistant on narrow screens") {
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  const auto row = [&](std::wstring_view text) {
    for (int y = 0; y < frame.height; ++y)
      if (rowText(frame, y).find(text) != std::wstring::npos) return y;
    return -1;
  };
  press(aiz::Command::NavConfig);
  aiz::renderFrame(frame, {80, 24}, state, cfg, true);
  REQUIRE(row(L"Prompt counter") > 0);
  REQUIRE(row(L"╭") == 0);
  REQUIRE(row(L"Config") == 0);
  REQUIRE(rowText(frame, 0).find(L"╮") < rowText(frame, 0).find(L"Config"));
  REQUIRE(row(L"live telemetry") > row(L"╭"));
  REQUIRE(row(L"P Copy AI prompt") > row(L"live telemetry"));
  REQUIRE(row(L"Paste into") > row(L"P Copy AI prompt"));
  REQUIRE(row(L"Copilot") >= row(L"Paste into"));
  REQUIRE(row(L"Example prompts") > row(L"Copilot"));
  REQUIRE(row(L"bottleneck?") > row(L"Example prompts"));
  REQUIRE(row(L"custom view") > row(L"bottleneck?"));
  REQUIRE(row(L"7B FP16") > row(L"custom view"));
  REQUIRE(row(L"llama.cpp") > row(L"7B FP16"));
  REQUIRE(row(L"temperature limit?") > row(L"llama.cpp"));
  REQUIRE(row(L"╰") > row(L"temperature limit?"));
  REQUIRE(row(L"╰") < frame.height - 2);
  REQUIRE(row(L"Tab Section") == frame.height - 2);
  REQUIRE(row(L"S Save config") == frame.height - 1);
  REQUIRE(row(L"Esc Cancel") == frame.height - 1);

  state.latest.inference.push_back({.engine = "Test engine"});
  aiz::renderFrame(frame, {120, 36}, state, cfg, true);
  REQUIRE(row(L"Test engine") > row(L"Prompt counter"));
  REQUIRE(row(L"╭") == 0);
  REQUIRE(showsReading(frame, L"│", L"Sampling rate"));
  REQUIRE(row(L"╰") < frame.height - 3);
  state.promptNotice = aiz::i18n::MsgId::PromptCopied;
  aiz::renderFrame(frame, {120, 36}, state, cfg, true);
  REQUIRE(row(L"Prompt copied") > row(L"╭"));
  REQUIRE(row(L"Paste into") > row(L"Prompt copied"));
  REQUIRE(row(L"Prompt counter") > 0);

  aiz::renderFrame(frame, {80, 12}, state, cfg, true);
  REQUIRE(row(L"╰") > row(L"bottleneck?"));
  REQUIRE(row(L"╰") < frame.height - 2);
  REQUIRE(shows(frame, L"bottleneck?"));
  REQUIRE(!shows(frame, L"custom view"));
  REQUIRE(shows(frame, L"> Sampling rate"));

  for (int i = 0; i < 16; ++i) {
    press(aiz::Command::Down);
    aiz::renderFrame(frame, {32, 16}, state, cfg, true);
    REQUIRE(row(L"> ") > 0);
    REQUIRE(row(L"> ") < row(L"╭"));
    REQUIRE(shows(frame, L"P Copy AI prompt"));
    REQUIRE(shows(frame, L"Paste into"));
    REQUIRE(shows(frame, L"Copilot"));
    REQUIRE(row(L"╰") < frame.height - 2);
  }
  REQUIRE(shows(frame, L"Prompt counter"));
  press(aiz::Command::Back);
  press(aiz::Command::ConfigureView);
  aiz::renderFrame(frame, {120, 36}, state, cfg, true);
  REQUIRE(!shows(frame, L"Copy AI prompt"));
}

TEST_CASE("Config has independent inference controls and an optional endpoint editor") {
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  cfg.inference.endpoint = "http://localhost:1234";
  press(aiz::Command::NavConfig);
  press(aiz::Command::NextSection);
  press(aiz::Command::NextSection);
  aiz::renderFrame(frame, {88, 20}, state, cfg, false);
  REQUIRE(shows(frame, L"Inference"));
  REQUIRE(shows(frame, L"Local discovery"));
  press(aiz::Command::Down);
  press(aiz::Command::Toggle);
  REQUIRE(!state.draft.inference.discover);
  REQUIRE(cfg.inference.discover);
  REQUIRE(cfg.inference.enabled);
  press(aiz::Command::Down);
  press(aiz::Command::Toggle);
  REQUIRE(!state.draft.inference.logs);
  press(aiz::Command::Down);
  press(aiz::Command::Activate);
  REQUIRE(state.inferenceEditing);
  REQUIRE(state.inferenceInput == cfg.inference.endpoint);
  aiz::renderFrame(frame, {88, 20}, state, cfg, false);
  REQUIRE(!shows(frame, L"Copy AI prompt"));
}

TEST_CASE("Overview previews apply only to the draft and save an independent process layout") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  const auto draw = [&] { aiz::renderFrame(frame, {128, 32}, state, cfg, true); };
  REQUIRE(state.screen == aiz::Screen::Overview);
  state.customCpuProcesses = {{.pid = 1, .name = "cpu-first"}};
  state.customRamProcesses = {{.pid = 2, .name = "ram-first"}};
  draw();
  REQUIRE(shows(frame, L"cpu-first"));
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Down);
  press(aiz::Command::Toggle);
  draw();
  REQUIRE(shows(frame, L"CPU history"));
  REQUIRE(!shows(frame, L"CPU history:"));
  REQUIRE(cfg.viewOptions.empty());
  press(aiz::Command::Back);
  draw();
  REQUIRE(shows(frame, L"CPU history:"));
  REQUIRE(!std::filesystem::exists(aiz::Config::path()));

  press(aiz::Command::ConfigureView);
  press(aiz::Command::NextSection);
  press(aiz::Command::Right);
  draw();
  REQUIRE(shows(frame, L"ram-first"));
  REQUIRE(!shows(frame, L"cpu-first"));
  press(aiz::Command::Down);
  press(aiz::Command::Left);
  press(aiz::Command::Save);
  REQUIRE(state.screen == aiz::Screen::Overview);
  cfg = aiz::Config::load();
  REQUIRE(cfg.viewOptions.count(aiz::kSystemOverview) == 1);
  draw();
  REQUIRE(shows(frame, L"ram-first"));
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().viewOptions.empty());
  draw();
  REQUIRE(shows(frame, L"cpu-first"));
}

TEST_CASE("App settings, Timelines and H. Bars save or cancel independently") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  press(aiz::Command::ViewTimelines);
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Toggle);
  REQUIRE(cfg.showCpu);
  REQUIRE(!state.draft.showCpu);
  press(aiz::Command::Save);
  REQUIRE(!cfg.showCpu);
  REQUIRE(cfg.showCpuBars);
  press(aiz::Command::ViewBars);
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Toggle);
  press(aiz::Command::Back);
  REQUIRE(cfg.showCpuBars);
  press(aiz::Command::NavConfig);
  aiz::renderFrame(frame, {80, 24}, state, cfg, false);
  REQUIRE(shows(frame, L"Sampling"));
  REQUIRE(shows(frame, L"Appearance"));
  REQUIRE(shows(frame, L"Server URL"));
  REQUIRE(!shows(frame, L"CPU usage"));
  REQUIRE(!shows(frame, L"Custom View"));
  press(aiz::Command::Right);
  press(aiz::Command::NextSection);
  press(aiz::Command::Down);
  press(aiz::Command::Down);
  press(aiz::Command::Toggle);
  press(aiz::Command::Save);
  REQUIRE(state.screen == aiz::Screen::Timelines);
  REQUIRE(state.timelineView == aiz::TimelineView::Bars);
  REQUIRE(aiz::Config::load().refreshMs == 1000);
  REQUIRE(aiz::Config::load().fahrenheit);
  REQUIRE(!aiz::Config::load().showCpu);
  state.latest.cpuTempsC = {25.0};
  aiz::renderFrame(frame, {100, 20}, state, cfg, false);
  REQUIRE(shows(frame, L"77F"));
  press(aiz::Command::NavConfig);
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(!cfg.showCpu);
  REQUIRE(!cfg.fahrenheit);
}

TEST_CASE("Colorful is an app preference with preview, cancel, save and reset") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  const auto draw = [&] { aiz::renderFrame(frame, {100, 30}, state, cfg, true); };
  const auto edit = [&] {
    press(aiz::Command::NavConfig);
    press(aiz::Command::NextSection);
    press(aiz::Command::Toggle);
  };
  edit();
  draw();
  REQUIRE(shows(frame, L"> Color theme"));
  REQUIRE(shows(frame, L"Colorful"));
  REQUIRE(cfg.colorTheme == aiz::ColorTheme::Classic);
  press(aiz::Command::Back);
  REQUIRE(cfg.colorTheme == aiz::ColorTheme::Classic);
  REQUIRE(!std::filesystem::exists(aiz::Config::path()));

  edit();
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  REQUIRE(cfg.colorTheme == aiz::ColorTheme::Colorful);
  state.customViews = aiz::loadCustomViews({});
  state.latest.cpu = aiz::Sample{50, "%", ""};
  state.latest.cpuMax = aiz::Sample{75, "%", ""};
  press(aiz::Command::ViewCustom);
  draw();
  const auto cpu = rowText(frame, 1).find(L"50.0%");
  const auto hot = rowText(frame, 1).find(L"75.0%");
  REQUIRE(cpu != std::wstring::npos);
  REQUIRE(hot != std::wstring::npos);
  REQUIRE(frame.at(static_cast<int>(cpu), 1).style == static_cast<std::uint16_t>(aiz::Style::Cpu));
  REQUIRE(frame.at(static_cast<int>(hot), 1).style == static_cast<std::uint16_t>(aiz::Style::Thermal));
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().colorTheme == aiz::ColorTheme::Colorful);
  press(aiz::Command::NavConfig);
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().colorTheme == aiz::ColorTheme::Classic);
  draw();
  REQUIRE(frame.at(static_cast<int>(cpu), 1).style == static_cast<std::uint16_t>(aiz::Style::Section));
}

TEST_CASE("Cycle edits the displayed dashboard by ID even when titles are identical") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  std::string error;
  const auto view = aiz::parseCustomView(R"({"version":1,"title":"Same","layout":{
    "type":"row","children":[{"type":"text","text":"First"},{"type":"text","text":"Second"}]}})", error);
  REQUIRE(view);
  state.customViews = {{"user:a.json", "Same", view}, {"user:b = c.json", "Same", view}};
  cfg.customView = "user:a.json";
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  press(aiz::Command::ViewCustom);
  press(aiz::Command::CycleCustomViews);
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Toggle);
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  REQUIRE(cfg.viewOptions.count("user:b = c.json") == 1);
  REQUIRE(cfg.customView == "user:a.json");
  aiz::renderFrame(frame, {80, 12}, state, cfg, false);
  REQUIRE(!shows(frame, L"First"));
  REQUIRE(rowText(frame, 1).starts_with(L"Second"));
  press(aiz::Command::CycleCustomViews);
  aiz::renderFrame(frame, {80, 12}, state, cfg, false);
  REQUIRE(shows(frame, L"First"));
  REQUIRE(shows(frame, L"Second"));
}

TEST_CASE("Settings keep the cursor visible on short terminals and allow a failed save to be cancelled") {
  TemporaryConfig temp;
  std::filesystem::create_directories(temp.dir);
  std::ofstream(temp.dir / "ai-z") << "not a directory";
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  press(aiz::Command::ViewTimelines);
  press(aiz::Command::ConfigureView);
  for (int i = 0; i < 30; ++i) {
    press(aiz::Command::Down);
    for (const auto size : {aiz::Viewport{1, 1}, {18, 5}, {32, 8}, {96, 10}, {160, 24}}) {
      aiz::renderFrame(frame, size, state, cfg, false);
      if (size.height >= 5) REQUIRE(shows(frame, L"> "));
    }
  }
  press(aiz::Command::Toggle);
  press(aiz::Command::Save);
  REQUIRE(state.screen == aiz::Screen::ViewSettings);
  aiz::renderFrame(frame, {140, 20}, state, cfg, false);
  REQUIRE(shows(frame, L"Could not save config"));
  press(aiz::Command::Back);
  REQUIRE(cfg.peakWindowSec == 30);
}

TEST_CASE("GPU Fleet settings survive a restart without affecting other dashboards") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  state.latest.gpus.resize(1);
  state.latest.gpus[0].tempC = 30;
  state.customViews = aiz::loadCustomViews({});
  cfg.customView = "builtin:gpu-fleet";
  cfg.fahrenheit = true;
  state.customGpuCount = 1;
  press(aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {140, 40}, state, cfg, false);
  REQUIRE(shows(frame, L"Temperature: 86.0 °F"));
  REQUIRE(shows(frame, L"PCIe details"));
  press(aiz::Command::ConfigureView);
  press(aiz::Command::NextSection);
  press(aiz::Command::Up);
  press(aiz::Command::Toggle);
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  aiz::renderFrame(frame, {140, 40}, state, cfg, false);
  REQUIRE(cfg.showGpu);
  REQUIRE(cfg.showGpuBars);
  REQUIRE(!shows(frame, L"Board sensors"));
  REQUIRE(!shows(frame, L"Hotspot"));
  REQUIRE(shows(frame, L"PCIe details"));
}
