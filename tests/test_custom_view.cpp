#include <aiz/bench/bench.h>
#include <aiz/tui/tui_core.h>
#include <nlohmann/json.hpp>

#include "../src/aiz/agent.h"
#include "../src/aiz/dmon_columns.h"
#include "../src/aiz/tui/tui_widgets.h"
#include "test_framework.h"

#include <algorithm>
#include <cmath>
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

aiz::ViewEntry userView(std::string_view json, std::string id) {
  std::string error;
  auto view = aiz::parseCustomView(json, error);
  REQUIRE(view.has_value());
  return {std::move(id), view->title, std::move(view), {}, false};
}

std::vector<aiz::ViewEntry> mixedLibrary() {
  auto entries = aiz::loadCustomViews({});
  entries.push_back(userView(R"({"version":1,"title":"First","layout":{"type":"text","text":"A"}})", "user:first.json"));
  entries.push_back({"user:bad.json", "bad.json", {}, "Invalid JSON", false});
  entries.push_back(userView(R"({"version":1,"title":"Second","layout":{"type":"text","text":"B"}})", "user:second.json"));
  return entries;
}

aiz::ViewEntry cpuView() {
  return userView(R"({"version":1,"title":"Custom charts","layout":{"type":"column","children":[
    {"type":"row","children":[
      {"type":"timeline","label":"CPU","metric":"cpu.usage","style":"block"},
      {"type":"timeline","label":"Hottest core","metric":"cpu.hottestCore","style":"block"}
    ]},
    {"type":"timeline","label":"RAM","metric":"ram.usage"},
    {"type":"column","title":"Power and thermals","children":[
      {"type":"value","label":"GPU temperature","metric":"gpu.temperature"}
    ]}
  ]}})", "user:cpu.json");
}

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
  REQUIRE(defaults.find("colorTheme=tokyo-night") != std::string::npos);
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
  invalid(R"({"version":1,"title":"Test","layout":{"type":"dmon","groups":"pz"}})", "$.layout.groups");
  invalid(R"({"version":1,"title":"Test","layout":{"type":"dmon","groups":""}})", "$.layout.groups");
  invalid(R"({"version":1,"title":"Test","layout":{"type":"repeat","source":"gpus","item":{"type":"dmon"}}})",
          "already includes all GPUs");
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
  REQUIRE(aiz::loadCustomViews(library).size() == 3);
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

TEST_CASE("Custom opens a view menu with dashboard prompts without changing the default") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = mixedLibrary();
  aiz::Frame frame;
  aiz::Viewport size{80, 24};
  const auto draw = [&] { aiz::renderFrame(frame, size, state, cfg, true); };
  const auto press = [&](aiz::Command cmd) {
    aiz::applyCommand(state, cfg, cmd, size);
    draw();
  };
  REQUIRE(cfg.customView == "builtin:menu");
  press(aiz::Command::ViewCustom);
  REQUIRE(state.screen == aiz::Screen::CustomPicker);
  REQUIRE(rowText(frame, 0).starts_with(L"Custom views"));
  REQUIRE(shows(frame, L"CODING ASSISTANT"));
  REQUIRE(rowText(frame, 0).find(L"CODING ASSISTANT") > 40);
  REQUIRE(shows(frame, L"> H. Bars"));
  REQUIRE(shows(frame, L"First"));
  REQUIRE(shows(frame, L"Second"));
  REQUIRE(showsReading(frame, L"Default custom view", L"Menu"));
  REQUIRE(shows(frame, L"Enter Open"));
  REQUIRE(shows(frame, L"P Copy AI prompt"));
  REQUIRE(shows(frame, L"Example prompts"));
  REQUIRE(shows(frame, L"Chart PCIe RX and TX"));
  REQUIRE(!shows(frame, L"bottleneck?"));
  state.promptNotice = aiz::i18n::MsgId::PromptCopied;
  draw();
  REQUIRE(shows(frame, L"Prompt copied"));
  press(aiz::Command::Down);
  REQUIRE(shows(frame, L"> First"));
  REQUIRE(shows(frame, L"first.json"));
  press(aiz::Command::Activate);
  REQUIRE(shows(frame, L"Custom | First"));
  REQUIRE(cfg.customView == "builtin:menu");
  REQUIRE(!std::filesystem::exists(aiz::Config::path()));
  press(aiz::Command::Back);
  REQUIRE(state.screen == aiz::Screen::CustomPicker);
  REQUIRE(shows(frame, L"> First"));
  press(aiz::Command::Down);
  press(aiz::Command::Activate);
  REQUIRE(state.screen == aiz::Screen::CustomPicker);
  REQUIRE(shows(frame, L"Invalid JSON"));
  press(aiz::Command::ViewDmon);
  REQUIRE(state.screen == aiz::Screen::Dmon);
  press(aiz::Command::ViewCustom);
  REQUIRE(state.screen == aiz::Screen::CustomPicker);
  size = {52, 20};
  draw();
  REQUIRE(shows(frame, L"Example prompts"));
  REQUIRE(shows(frame, L"Copy AI prompt"));
  REQUIRE(shows(frame, L"> First"));
  REQUIRE(rowText(frame, 0).find(L"╭") == std::wstring::npos);
  press(aiz::Command::Back);
  REQUIRE(state.screen == aiz::Screen::Overview);
}

TEST_CASE("Config cycles valid custom views, cancels, saves, and resets to the menu") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = mixedLibrary();
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) {
    aiz::applyCommand(state, cfg, cmd, {80, 24});
    aiz::renderFrame(frame, {80, 24}, state, cfg, false);
  };
  const auto defaultsRow = [&] {
    press(aiz::Command::NavConfig);
    press(aiz::Command::NextSection);
    press(aiz::Command::NextSection);
    press(aiz::Command::Up);
    REQUIRE(shows(frame, L"> Default custom view"));
  };
  defaultsRow();
  press(aiz::Command::Right);
  REQUIRE(showsReading(frame, L"Default custom view", L"H. Bars"));
  press(aiz::Command::Back);
  REQUIRE(cfg.customView == "builtin:menu");
  defaultsRow();
  press(aiz::Command::Left);
  REQUIRE(state.draft.customView == "user:second.json");
  press(aiz::Command::Left);
  REQUIRE(state.draft.customView == "user:first.json");
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  REQUIRE(cfg.customView == "user:first.json");
  press(aiz::Command::ViewCustom);
  REQUIRE(shows(frame, L"Custom | First"));
  press(aiz::Command::ChooseCustomView);
  press(aiz::Command::Up);
  press(aiz::Command::Activate);
  REQUIRE(aiz::isBarsView(state, cfg));
  press(aiz::Command::ViewOverview);
  press(aiz::Command::ViewCustom);
  REQUIRE(shows(frame, L"Custom | First"));
  press(aiz::Command::ViewOverview);
  state.customViews = aiz::loadCustomViews({});
  press(aiz::Command::ViewCustom);
  REQUIRE(state.screen == aiz::Screen::CustomPicker);
  REQUIRE(shows(frame, L"Default view unavailable"));
  defaultsRow();
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().customView == "builtin:menu");
  REQUIRE(!shows(frame, L"Default view unavailable"));
}

TEST_CASE("DMON scrolls through every metric while pinning time and GPU index") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.customGpuCount = 1;
  state.gpuDeviceNames = {"Test Adapter"};
  auto& gpu = state.latest.gpus.emplace_back();
  gpu.source = "nvml";
  gpu.rasErrors["soc_internal_uncorrectable"] = 12345;
  gpu.pstate = "P2";
  gpu.energyMilliJoules = 987654321;
  gpu.powerCapNs = 103948119200ULL;
  gpu.jpegUtilPct = 0;
  gpu.videoClockMHz = 2115;
  gpu.pcieRxMBps = gpu.pcieTxMBps = 0;
  gpu.pcieLinkGen = 4;
  gpu.pcieLinkWidth = 8;
  aiz::applyCommand(state, cfg, aiz::Command::ViewDmon);
  aiz::Frame frame;
  aiz::updateDashboardHistory(state, cfg);
  // Simulate a complete set of earlier readings to exercise scrolling across the full catalog.
  for (const auto& column : aiz::dmon::dashboardColumns(aiz::dmon::groups, {}, false))
    state.dmon.reported[0].insert(column.name);
  const aiz::Viewport size{80, 24};
  aiz::renderFrame(frame, size, state, cfg, false);
  REQUIRE(shows(frame, L"GPU 0 = Test Adapter"));
  REQUIRE(rowText(frame, 2).find(L"/118 →") != std::wstring::npos);
  const auto stamp = rowText(frame, 5).substr(0, 16);
  REQUIRE(stamp.substr(12) == L"   0");
  std::wstring fields;
  bool cap = false, videoClock = false, pstate = false;
  for (int n = 0; n < 118; ++n) {
    REQUIRE(rowText(frame, 3).starts_with(L"        time gpu "));
    REQUIRE(rowText(frame, 4).starts_with(L"HH:MM:SS.mmm Idx "));
    REQUIRE(rowText(frame, 5).starts_with(stamp));
    std::wistringstream names(rowText(frame, 3).substr(17));
    const bool last = shows(frame, L"soc_unc");
    for (std::wstring name; names >> name;) {
      fields += name + L" ";
      if (!last) break;
    }
    cap |= shows(frame, L"103948119200");
    videoClock |= shows(frame, L"2115");
    pstate |= shows(frame, L"P2");
    if (last) break;
    aiz::applyCommand(state, cfg, aiz::Command::Right, size);
    aiz::renderFrame(frame, size, state, cfg, false);
  }
  REQUIRE(cap);
  REQUIRE(videoClock);
  REQUIRE(pstate);
  REQUIRE(shows(frame, L"12345"));
  REQUIRE(rowText(frame, 2).starts_with(L"← "));
  REQUIRE(rowText(frame, 2).find(L"→") == std::wstring::npos);
  REQUIRE(fields == L"pwr gtemp mtemp hot util mem enc dec vid sm clients mclk pclk used total vram rxpci txpci pcie est "
                    L"ecc_cor ecc_unc ecc_def throt fan rpm pstate limit avgpwr instpwr energy pwrcap thermal "
                    L"swtherm hwtherm hwbrake gen lanes replays bar1 bar1total jpeg ofa vclk samples prochot ppt "
                    L"socketthm vrthm hbmthm volt socvolt memvolt vrgfx vrsoc vrmem socclk fclk dclk visused vistotal gtt gtttotal "
                    L"cap link pcie_mode compute render copy enhance 3d euact eustall euidle memrd memwr membw xerx xetx "
                    L"pkgpwr pkgmj burst peak board vrtemp reason engsrc maxlim free reset_cor reset_unc prog_cor prog_unc drv_cor drv_unc "
                    L"comp_cor comp_unc noncomp_cor noncomp_unc noncomp_tot cache_cor cache_unc cache_tot disp_cor disp_unc scale_cor scale_unc "
                    L"l3fab_cor l3fab_unc pcie_cor pcie_unc fabric_cor fabric_unc offline ecc_on health soc_cor soc_unc ");
  const aiz::Viewport small{36, 10};
  for (int n = 0; n < 118; ++n) aiz::applyCommand(state, cfg, aiz::Command::Right, small);
  aiz::renderFrame(frame, small, state, cfg, false);
  REQUIRE(shows(frame, L"soc_unc"));
  REQUIRE(shows(frame, L"12345"));
  for (int n = 0; n < 118; ++n) aiz::applyCommand(state, cfg, aiz::Command::Left, small);
  aiz::renderFrame(frame, small, state, cfg, false);
  REQUIRE(shows(frame, L"pwr"));
  REQUIRE(rowText(frame, 2).find(L"←") == std::wstring::npos);
  REQUIRE(state.dmon.samples.size() == 1);
}

TEST_CASE("DMON hides unreported fields and locks muted settings until the first valid reading") {
  TemporaryConfig temp;
  aiz::Config cfg;
  cfg.timelineSamples = 1;
  aiz::TuiState state;
  state.customGpuCount = 1;
  auto& gpu = state.latest.gpus.emplace_back();
  gpu.watts = std::numeric_limits<double>::quiet_NaN();
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  const auto draw = [&] { aiz::renderFrame(frame, {80, 24}, state, cfg, false); };
  press(aiz::Command::ViewDmon);
  aiz::updateDashboardHistory(state, cfg);
  draw();
  REQUIRE(shows(frame, L"N/A"));
  REQUIRE(!shows(frame, L"pwr"));
  press(aiz::Command::ConfigureView);
  draw();
  REQUIRE(showsReading(frame, L"> pwr (W)", L"N/A"));
  for (int y = 0; y < frame.height; ++y) {
    const auto row = rowText(frame, y);
    if (row.find(L"> pwr") == row.npos) continue;
    REQUIRE(frame.at(row.find(L"pwr"), y).style == static_cast<std::uint16_t>(aiz::Style::Muted));
    REQUIRE(frame.at(row.find(L"N/A"), y).style == static_cast<std::uint16_t>(aiz::Style::Muted));
  }
  for (auto cmd : {aiz::Command::Toggle, aiz::Command::Activate, aiz::Command::Left, aiz::Command::Right}) {
    press(cmd);
    REQUIRE(state.draft.viewOptions.empty());
    REQUIRE(!state.inferenceEditing);
  }
  gpu.watts = 0;
  gpu.throttled = false;
  gpu.euActivePct = 0;
  aiz::updateDashboardHistory(state, cfg);
  draw();
  REQUIRE(showsReading(frame, L"> pwr (W)", L"[x]"));
  press(aiz::Command::Back);
  draw();
  REQUIRE(shows(frame, L"Columns 1–3/3"));
  REQUIRE(showsReading(frame, L"throt", L"euact"));
  REQUIRE(shows(frame, L"0.0"));
  gpu = {};
  aiz::updateDashboardHistory(state, cfg);
  draw();
  REQUIRE(shows(frame, L"Columns 1–3/3"));
  REQUIRE(shows(frame, L"pwr"));
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Right);
  REQUIRE(state.draft.viewOptions.at("builtin:dmon").at("dmon.p.pwr") == 0);
}

TEST_CASE("DMON follows GPU focus without changing saved preferences or restricting imported tables") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  state.latest.gpus[0].tempC = 30;
  state.latest.gpus[1].watts = 0;
  aiz::updateDashboardHistory(state, cfg);
  state.customViews = {userView(R"({"version":1,"title":"Board","layout":{"type":"dmon","groups":"p"}})",
                                "user:board.json")};
  cfg.customView = state.customViews.front().id;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) {
    aiz::applyCommand(state, cfg, cmd);
    aiz::renderFrame(frame, {80, 24}, state, cfg, false);
  };
  press(aiz::Command::ViewDmon);
  REQUIRE(showsReading(frame, L"pwr", L"gtemp"));
  press(aiz::Command::CycleGpu);
  REQUIRE(shows(frame, L"gtemp"));
  REQUIRE(!shows(frame, L"pwr"));
  press(aiz::Command::ConfigureView);
  REQUIRE(showsReading(frame, L"> pwr (W)", L"N/A"));
  REQUIRE(showsReading(frame, L"gtemp (C)", L"[x]"));
  press(aiz::Command::Back);
  press(aiz::Command::ViewCustom);
  REQUIRE(showsReading(frame, L"pwr", L"gtemp"));
  press(aiz::Command::ConfigureView);
  REQUIRE(showsReading(frame, L"> pwr (W)", L"[x]"));
  press(aiz::Command::Back);
  press(aiz::Command::ViewDmon);
  press(aiz::Command::CycleGpu);
  REQUIRE(!shows(frame, L"gtemp"));
  REQUIRE(shows(frame, L"pwr"));
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Toggle);
  press(aiz::Command::Save);
  press(aiz::Command::CycleGpu);
  press(aiz::Command::CycleGpu);
  press(aiz::Command::ConfigureView);
  REQUIRE(showsReading(frame, L"> pwr (W)", L"N/A"));
  press(aiz::Command::Toggle);
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().viewOptions.at("builtin:dmon").at("dmon.p.pwr") == 0);
  press(aiz::Command::CycleGpu);
  press(aiz::Command::ConfigureView);
  REQUIRE(showsReading(frame, L"> pwr (W)", L"[ ]"));
}

TEST_CASE("Timelines and H. Bars lock absent GPU metrics and allow combined video and PCIe controls") {
  TemporaryConfig temp;
  aiz::Config cfg;
  cfg.customView = aiz::kBarsView;
  aiz::TuiState state;
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  state.latest.gpus[0].videoActivityPct = 0;
  state.latest.gpus[0].pcieCombinedGBps = 0;
  state.latest.gpus[1].videoActivityPct = 15;
  state.latest.gpus[1].encoderUtilPct = 12;
  state.latest.gpus[1].pciePermissionDenied = true;
  aiz::updateDashboardHistory(state, cfg);
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  for (const auto view : {aiz::Command::ViewTimelines, aiz::Command::ViewCustom}) {
    const bool bars = view == aiz::Command::ViewCustom;
    state.processes.device.reset();
    press(view);
    press(aiz::Command::ConfigureView);
    aiz::Frame frame;
    aiz::renderFrame(frame, {80, 30}, state, cfg, false);
    REQUIRE(showsReading(frame, L"GPU usage", L"N/A"));
    REQUIRE(showsReading(frame, L"GPU encoder", L"["));
    REQUIRE(showsReading(frame, L"PCIe TX", L"["));
    state.configSel = 3;
    press(aiz::Command::Toggle);
    REQUIRE(state.draft.showGpu == cfg.showGpu);
    REQUIRE(state.draft.showGpuBars == cfg.showGpuBars);
    state.configSel = 8;
    press(aiz::Command::Toggle);
    REQUIRE((state.draft.showGpuEncBars != cfg.showGpuEncBars) == bars);
    REQUIRE((state.draft.showGpuEnc != cfg.showGpuEnc) == !bars);
    press(aiz::Command::Back);
    state.processes.device = 1;
    press(aiz::Command::ConfigureView);
    aiz::renderFrame(frame, {80, 30}, state, cfg, false);
    REQUIRE(showsReading(frame, L"GPU encoder", L"["));
    REQUIRE(showsReading(frame, L"GPU decoder", L"N/A"));
    REQUIRE(showsReading(frame, L"PCIe RX", L"N/A"));
    REQUIRE(showsReading(frame, L"PCIe TX", L"N/A"));
    press(aiz::Command::Back);
  }
}

TEST_CASE("DMON appends each GPU once per poll and preserves the history position until live again") {
  aiz::Config cfg;
  cfg.timelineSamples = 4;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  aiz::Frame frame;
  const aiz::Viewport size{80, 12};  // Four data rows, two GPUs per poll.
  const auto render = [&] { aiz::renderFrame(frame, size, state, cfg, false); };
  const auto press = [&](aiz::Command key) {
    aiz::applyCommand(state, cfg, key, size);
    render();
  };
  const auto poll = [&](int value) {
    state.latest.gpus[0].watts = value;
    state.latest.gpus[1].watts = value + 1;
    aiz::updateDashboardHistory(state, cfg);
    render();
  };
  press(aiz::Command::ViewDmon);
  poll(110);
  render();
  REQUIRE(state.dmon.samples.size() == 1);
  REQUIRE(rowText(frame, 6).substr(0, 12) == rowText(frame, 7).substr(0, 12));
  REQUIRE(rowText(frame, 6).at(8) == L'.');
  poll(120);
  REQUIRE(rowText(frame, 6).find(L"0  110.0") != std::wstring::npos);
  REQUIRE(rowText(frame, 7).find(L"1  111.0") != std::wstring::npos);
  REQUIRE(rowText(frame, 8).find(L"0  120.0") != std::wstring::npos);
  REQUIRE(rowText(frame, 9).find(L"1  121.0") != std::wstring::npos);
  poll(130);
  REQUIRE(aiz::maxCustomScroll(state, cfg, size) == 2);
  REQUIRE(!shows(frame, L"110.0"));
  REQUIRE(shows(frame, L"131.0"));
  press(aiz::Command::Up);
  REQUIRE(shows(frame, L"111.0"));
  REQUIRE(!shows(frame, L"131.0"));
  REQUIRE(!shows(frame, L"LIVE"));
  const auto first = rowText(frame, 6);
  poll(140);
  REQUIRE(rowText(frame, 6) == first);
  press(aiz::Command::CustomPageUp);
  REQUIRE(shows(frame, L"110.0"));
  poll(150);
  REQUIRE(state.dmon.samples.size() == 4);
  REQUIRE(!shows(frame, L"110.0"));
  REQUIRE(shows(frame, L"120.0"));
  press(aiz::Command::CustomPageDown);
  REQUIRE(shows(frame, L"LIVE"));
  REQUIRE(shows(frame, L"151.0"));
  poll(160);
  REQUIRE(shows(frame, L"161.0"));
}

TEST_CASE("Built-in DMON keeps GPU indices, column selection and focused history independent of Custom") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = mixedLibrary();
  cfg.customView = "user:first.json";
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  state.gpuDeviceNames = {"First adapter", "Second adapter"};
  auto& second = state.latest.gpus[1];
  second.watts = second.tempC = second.memoryTempC = second.hotspotC = 40;
  second.utilPct = second.memActivityPct = second.videoActivityPct = 0;
  second.pcieRxMBps = second.pcieTxMBps = 10;
  aiz::updateDashboardHistory(state, cfg);
  aiz::Frame frame;
  const aiz::Viewport size{80, 12};
  const auto render = [&] { aiz::renderFrame(frame, size, state, cfg, false); };
  const auto press = [&](aiz::Command key) {
    aiz::applyCommand(state, cfg, key, size);
    render();
  };
  press(aiz::Command::ViewDmon);
  REQUIRE(rowText(frame, 0).starts_with(L"DMON"));
  REQUIRE(shows(frame, L"First adapter"));
  REQUIRE(shows(frame, L"Second adapter"));
  REQUIRE(!shows(frame, L"Choose view"));
  press(aiz::Command::Right);
  press(aiz::Command::CycleGpu);
  press(aiz::Command::CycleGpu);
  REQUIRE(shows(frame, L"GPU 1 = Second adapter"));
  REQUIRE(!shows(frame, L"First adapter"));
  REQUIRE(shows(frame, L"← Columns 2–"));
  for (int i = 0; i < 10; ++i) {
    state.latest.gpus[1].tempC = 60 + i;
    aiz::updateDashboardHistory(state, cfg);
  }
  press(aiz::Command::Up);
  const auto last = rowText(frame, 9);
  REQUIRE(last.substr(12, 4) == L"   1");
  REQUIRE(last.find(L"68") != last.npos);
  state.latest.gpus[1].tempC = 70;
  aiz::updateDashboardHistory(state, cfg);
  render();
  REQUIRE(rowText(frame, 9) == last);
  press(aiz::Command::ViewCustom);
  REQUIRE(shows(frame, L"Custom | First"));
  press(aiz::Command::ViewDmon);
  REQUIRE(shows(frame, L"GPU 1 = Second adapter"));
  REQUIRE(shows(frame, L"LIVE"));
  REQUIRE(cfg.customView == "user:first.json");
}

TEST_CASE("DMON group selection keeps large counters, missing readings and zero aligned across GPUs") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = {userView(R"({"version":1,"title":"Media","layout":{"type":"dmon","groups":"aea"}})",
                                "user:media.json")};
  cfg.customView = state.customViews.front().id;
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  state.latest.gpus[0].jpegUtilPct = 0;
  state.latest.gpus[1].ofaUtilPct = 17;
  state.latest.gpus[1].eccCorrectable = 9007199254740993ULL;
  state.latest.gpus[1].eccUncorrectable = 0;
  aiz::updateDashboardHistory(state, cfg);
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::Frame frame;
  aiz::renderFrame(frame, {84, 12}, state, cfg, false);
  const auto heading = rowText(frame, 4);
  REQUIRE(heading.starts_with(L"        time gpu jpeg ofa "));
  REQUIRE(heading.find(L"vclk") == heading.npos);
  REQUIRE(heading.find(L"jpeg") == heading.rfind(L"jpeg"));
  REQUIRE(heading.find(L"util") == heading.npos);
  REQUIRE(rowText(frame, 6).substr(13).starts_with(L"  0    0   -"));
  REQUIRE(rowText(frame, 7).substr(13).starts_with(L"  1    -  17"));
  REQUIRE(rowText(frame, 7).find(L"9007199254740993") + 16 == heading.find(L"ecc_cor") + 7);
  REQUIRE(rowText(frame, 7).at(heading.find(L"ecc_unc") + 6) == L'0');

  state.latest.gpus[1].eccCorrectable = std::numeric_limits<std::uint64_t>::max();
  aiz::updateDashboardHistory(state, cfg);
  const aiz::Viewport narrow{24, 12};
  for (int i = 0; i < 2; ++i) aiz::applyCommand(state, cfg, aiz::Command::Right, narrow);
  aiz::renderFrame(frame, narrow, state, cfg, false);
  REQUIRE(shows(frame, L"ecc_cor"));
  REQUIRE(rowText(frame, 9) == L"  1 18446744073709551615");
}

TEST_CASE("DMON can re-enable a single metric from a hidden group with its previous samples") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = {userView(R"({"version":1,"title":"Board","layout":{"type":"dmon","groups":"p"}})",
                                "user:board.json")};
  cfg.customView = state.customViews.front().id;
  cfg.viewOptions[cfg.customView]["dmon.p"] = 0;
  state.customGpuCount = 1;
  auto& gpu = state.latest.gpus.emplace_back();
  gpu.watts = 123.4;
  aiz::updateDashboardHistory(state, cfg);
  gpu.watts = 245.6;
  aiz::updateDashboardHistory(state, cfg);
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  press(aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {80, 12}, state, cfg, false);
  REQUIRE(shows(frame, L"No visible panels"));
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Toggle);
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  aiz::renderFrame(frame, {80, 12}, state, cfg, false);
  REQUIRE(shows(frame, L"pwr"));
  REQUIRE(!shows(frame, L"gtemp"));
  REQUIRE(shows(frame, L"123.4"));
  REQUIRE(shows(frame, L"245.6"));
}

TEST_CASE("The custom preview browser flips through valid views without selecting them") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = mixedLibrary();
  const aiz::Viewport size{80, 20};
  aiz::Frame frame;
  const auto key = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd, size); };
  key(aiz::Command::ViewCustom);
  key(aiz::Command::ChooseCustomView);
  key(aiz::Command::ViewCustom);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"Preview 1/3 | H. Bars"));
  REQUIRE(shows(frame, L"Enter Select"));
  key(aiz::Command::Right);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(state.screen == aiz::Screen::CustomPreview);
  REQUIRE(shows(frame, L"Preview 2/3 | First"));
  REQUIRE(!shows(frame, L"Cycle"));
  REQUIRE(cfg.customView == "builtin:menu");

  key(aiz::Command::CycleCustomViews);
  aiz::renderFrame(frame, size, state, cfg, true);
  REQUIRE(shows(frame, L"Preview 3/3 | Second"));
  key(aiz::Command::Back);
  REQUIRE(state.screen == aiz::Screen::CustomPicker);
  REQUIRE(state.customViews[state.customViewSel].title == "Second");
  REQUIRE(cfg.customView == "builtin:menu");

  key(aiz::Command::ViewCustom);
  key(aiz::Command::Activate);
  REQUIRE(state.screen == aiz::Screen::Custom);
  REQUIRE(cfg.customView == "builtin:menu");
  REQUIRE(state.activeCustomId == "user:second.json");
}

TEST_CASE("Cycling leaves the configured destination for key 4 intact") {
  aiz::Config cfg;
  cfg.customView = "user:first.json";
  aiz::TuiState state;
  state.customViews = mixedLibrary();
  const aiz::Viewport size{80, 20};
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd, std::wstring_view title) {
    aiz::applyCommand(state, cfg, cmd, size);
    aiz::renderFrame(frame, size, state, cfg, true);
    REQUIRE(shows(frame, title));
  };
  press(aiz::Command::CycleCustomViews, L"Custom | First");
  REQUIRE(rowText(frame, 0).ends_with(L"5 Cycle views   V Configure this view "));
  REQUIRE(rowText(frame, frame.height - 2).find(L"Cycle") == std::wstring::npos);
  REQUIRE(rowText(frame, frame.height - 1).find(L"Cycle") == std::wstring::npos);
  state.customScroll = 10;
  press(aiz::Command::CycleCustomViews, L"Custom | Second");
  REQUIRE(state.customScroll == 0);
  press(aiz::Command::CycleCustomViews, L"H. Bars   T Activity");
  press(aiz::Command::ViewOverview, L"CPU history");
  REQUIRE(!shows(frame, L"Cycle"));
  press(aiz::Command::ViewCustom, L"Custom | First");
  REQUIRE(cfg.customView == "user:first.json");
}

TEST_CASE("A custom dashboard reflows and distinguishes zero from absent history samples") {
  aiz::Config cfg;
  cfg.timelineSamples = 3;
  aiz::TuiState state;
  state.customViews = aiz::loadCustomViews({});
  state.customViews.push_back(cpuView());
  cfg.customView = state.customViews.back().id;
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
  REQUIRE(rowText(frame, 0).starts_with(L"Custom charts"));
  REQUIRE(rowText(frame, 0).ends_with(L"5 Cycle   V Edit "));
  REQUIRE(rowText(frame, frame.height - 2).starts_with(L"4 Choose view   I Import   ↑↓"));
  REQUIRE(rowText(frame, frame.height - 1).starts_with(L"ESC 1 2 3 4 6 7 F4"));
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
  REQUIRE(shows(frame, L"PCIe RX: 0.0 MiB/s / 154.5 MiB/s"));
  REQUIRE(shows(frame, L"PCIe RX: N/A"));
  REQUIRE(shows(frame, L"PCIe TX: 73.5 MiB/s"));
  REQUIRE(shows(frame, L"PCIe TX: 21.0 MiB/s"));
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
  state.latest.pcieRx = aiz::Sample{0.0, "MiB/s", "pcie_bw"};
  aiz::applyCommand(state, cfg, aiz::Command::CycleCustomViews);
  aiz::renderFrame(frame, {100, 40}, state, cfg, false);
  REQUIRE(showsReading(frame, L"Total PCIe est. RX", L"0.0 MiB/s"));
  REQUIRE(shows(frame, L"▾ GPU 1"));
  REQUIRE(showsReading(frame, L"PCIe RX+TX", L"0.0 GB/s"));
}

TEST_CASE("Custom value widgets render board sensors independently for two adapters") {
  aiz::Config cfg;
  aiz::TuiState state;
  state.customViews = {userView(R"({"version":1,"title":"Sensors","layout":{
    "type":"repeat","source":"gpus","item":{"type":"column","children":[
      {"type":"value","label":"Hotspot","metric":"gpu.temperature.hotspot"},
      {"type":"value","label":"VRAM temp","metric":"gpu.temperature.memory"},
      {"type":"value","label":"Power limit","metric":"gpu.power.limit"},
      {"type":"value","label":"Core voltage","metric":"gpu.voltage"},
      {"type":"value","label":"Fan","metric":"gpu.fan.rpm"},
      {"type":"value","label":"Fan duty","metric":"gpu.fan.usage"},
      {"type":"value","label":"GTT used","metric":"gpu.gtt.used"},
      {"type":"value","label":"GTT total","metric":"gpu.gtt.total"},
      {"type":"gpuVideoBars"},
      {"type":"value","label":"Throttle flag","metric":"gpu.throttled"},
      {"type":"value","label":"ECC correctable","metric":"gpu.ecc.correctable"},
      {"type":"value","label":"ECC uncorrectable","metric":"gpu.ecc.uncorrectable"},
      {"type":"value","label":"ECC deferred","metric":"gpu.ecc.deferred"}
    ]}}})", "user:sensors.json")};
  cfg.customView = state.customViews[0].id;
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
  cfg.customView = aiz::kBarsView;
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
  for (const auto cmd : {aiz::Command::ViewCustom, aiz::Command::ViewTimelines}) {
    aiz::applyCommand(state, cfg, cmd);
    if (cmd == aiz::Command::ViewCustom) aiz::applyCommand(state, cfg, aiz::Command::CyclePreset);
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
    REQUIRE(!shows(frame, L"Windows diagnostics:"));
    REQUIRE(shows(frame, L"3 DMON"));
    REQUIRE(shows(frame, L"4 Custom"));
    REQUIRE(shows(frame, L"6 LLM"));
    REQUIRE(shows(frame, L"7 Memory Map"));
    REQUIRE(shows(frame, L"Space Pause"));
    std::size_t column = std::wstring::npos;
    for (int y = 0; y < frame.height; ++y) {
      const auto line = rowText(frame, y);
      if (line.find(L"Params:") != line.npos) column = line.find(L"Params:");
      if (line.find(L"--") != line.npos) REQUIRE(line.find(L"--") == column);
    }
    for (const auto* syntax : {L"--debug", L"--view FILE", L"--check-view FILE", L"--lang TAG",
                               L"--agent guide|prompt|paths|schema|defaults", L"--help, -h", L"--version",
                               L"dmon [options]", L"--hardware", L"benchmark", L"--bench-report", L"--snapshot", L"--format FMT",
                               L"--snapshot-loop [MS]"})
      REQUIRE(shows(frame, syntax));
    aiz::applyCommand(state, cfg, aiz::Command::HelpPageDown, {width, 24});
    aiz::renderFrame(frame, {width, 24}, state, cfg, false);
    REQUIRE(shows(frame, L"P Pin"));
    REQUIRE(shows(frame, L"F2 Hardware"));
    REQUIRE(shows(frame, L"Params:"));
    REQUIRE(shows(frame, L"--snapshot-loop [MS]"));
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
  REQUIRE(shows(frame, L"--snapshot-loop [MS]"));
  REQUIRE(shows(frame, L"Esc: back"));
  press(aiz::Command::NextSection);
  REQUIRE(shows(frame, L"Pages:"));
  size = {80, 12};
  press(aiz::Command::Down);
  REQUIRE(showsReading(frame, L"Monitor CPU", L"--debug"));
  press(aiz::Command::HelpPageDown);
  press(aiz::Command::HelpPageDown);
  REQUIRE(shows(frame, L"--snapshot-loop [MS]"));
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
  REQUIRE(row(L"Help me build") > row(L"bottleneck?"));
  REQUIRE(row(L"7B FP16") > row(L"Help me build"));
  REQUIRE(row(L"llama.cpp") > row(L"7B FP16"));
  REQUIRE(row(L"temperature limit?") > row(L"llama.cpp"));
  REQUIRE(row(L"╰") > row(L"temperature limit?"));
  REQUIRE(row(L"╰") < frame.height - 2);
  REQUIRE(row(L"Tab Section") == frame.height - 2);
  REQUIRE(row(L"S Save config") == frame.height - 1);
  REQUIRE(row(L"Esc Cancel") == frame.height - 1);

  state.latest.inference.emplace_back().engine = "Test engine";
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
  REQUIRE(!shows(frame, L"Help me build"));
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

TEST_CASE("Overview previews and saves its DMON columns and GPU rows independently") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  state.customGpuCount = 1;
  state.latest.gpus.resize(1);
  state.latest.gpus[0].utilPct = 50;
  state.latest.gpus[0].pcieRxMBps = 0;
  aiz::updateDashboardHistory(state, cfg);
  for (int i = 1; i <= 5; ++i)
    state.customGpuProcesses.push_back({i, "worker-" + std::to_string(i), "", 0, 0, double(10 - i), 1, {}, 0});
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  const auto draw = [&] { aiz::renderFrame(frame, {150, 32}, state, cfg, true); };
  draw();
  REQUIRE(shows(frame, L"worker-4"));
  REQUIRE(!shows(frame, L"worker-5"));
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
  press(aiz::Command::Toggle);  // util
  for (int i = 0; i < 20; ++i) press(aiz::Command::Down);
  press(aiz::Command::Left);   // Automatic to 4
  press(aiz::Command::Left);   // 4 to 3
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  REQUIRE(cfg.viewOptions.count(aiz::kSystemOverview) == 1);
  draw();
  REQUIRE(!shows(frame, L"worker-4"));
  REQUIRE(shows(frame, L"worker-3"));
  REQUIRE(!shows(frame, L"util"));
  REQUIRE(shows(frame, L"rxpci"));
  state.customViews = aiz::loadCustomViews({});
  press(aiz::Command::ViewDmon);
  draw();
  REQUIRE(shows(frame, L"util"));
  press(aiz::Command::ViewOverview);
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().viewOptions.empty());
  draw();
  REQUIRE(shows(frame, L"worker-4"));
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
  press(aiz::Command::ViewCustom);
  press(aiz::Command::Activate);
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
  REQUIRE(state.screen == aiz::Screen::Custom);
  REQUIRE(aiz::isBarsView(state, cfg));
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

#if defined(AI_Z_HAS_LEVEL_ZERO_SYSMAN)
TEST_CASE("Intel profiling is an app sampling preference applied on restart") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  const auto edit = [&] {
    press(aiz::Command::NavConfig);
    press(aiz::Command::Down);
    press(aiz::Command::Down);
    press(aiz::Command::Toggle);
  };
  edit();
  aiz::renderFrame(frame, {80, 24}, state, cfg, false);
  REQUIRE(showsReading(frame, L"Intel EU profiling (restart)", L"[x]"));
  REQUIRE(!cfg.intelEuProfiling);
  press(aiz::Command::Back);
  REQUIRE(!aiz::Config::load().intelEuProfiling);
  edit();
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().intelEuProfiling);
  press(aiz::Command::NavConfig);
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(!aiz::Config::load().intelEuProfiling);
}
#endif

TEST_CASE("App color themes cycle, preview, cancel, save and reset across views") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  const auto draw = [&] { aiz::renderFrame(frame, {100, 30}, state, cfg, true); };
  const auto edit = [&] {
    press(aiz::Command::NavConfig);
    press(aiz::Command::NextSection);
  };
  edit();
  for (const auto name : {L"Tokyo Night", L"Catppuccin Mocha", L"Gruvbox Dark", L"Nord", L"Dracula", L"Rosé Pine Dawn"}) {
    draw();
    REQUIRE(showsReading(frame, L"> Color theme", name));
    press(aiz::Command::Toggle);
  }
  draw();
  REQUIRE(showsReading(frame, L"> Color theme", L"Classic"));
  REQUIRE(state.draft.colorTheme == aiz::ColorTheme::Classic);
  REQUIRE(cfg.colorTheme == aiz::ColorTheme::TokyoNight);
  press(aiz::Command::Back);
  REQUIRE(cfg.colorTheme == aiz::ColorTheme::TokyoNight);
  REQUIRE(!std::filesystem::exists(aiz::Config::path()));

  edit();
  press(aiz::Command::Left);
  draw();
  REQUIRE(showsReading(frame, L"> Color theme", L"Colorful"));
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  REQUIRE(cfg.colorTheme == aiz::ColorTheme::Colorful);
  edit();
  press(aiz::Command::Right);
  REQUIRE(state.draft.colorTheme == aiz::ColorTheme::TokyoNight);
  press(aiz::Command::Left);
  press(aiz::Command::Left);
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  REQUIRE(cfg.colorTheme == aiz::ColorTheme::Classic);
  state.customViews = {cpuView()};
  cfg.customView = state.customViews[0].id;
  state.latest.cpu = aiz::Sample{50, "%", ""};
  state.latest.cpuMax = aiz::Sample{75, "%", ""};
  press(aiz::Command::ViewCustom);
  draw();
  const auto cpu = rowText(frame, 1).find(L"50.0%");
  const auto hot = rowText(frame, 1).find(L"75.0%");
  REQUIRE(cpu != std::wstring::npos);
  REQUIRE(hot != std::wstring::npos);
  REQUIRE(frame.at(static_cast<int>(cpu), 1).style == static_cast<std::uint16_t>(aiz::Style::Section));
  press(aiz::Command::ConfigureView);
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().colorTheme == aiz::ColorTheme::Classic);
  press(aiz::Command::NavConfig);
  press(aiz::Command::Defaults);
  press(aiz::Command::Save);
  REQUIRE(aiz::Config::load().colorTheme == aiz::ColorTheme::TokyoNight);
  draw();
  REQUIRE(frame.at(static_cast<int>(cpu), 1).style == static_cast<std::uint16_t>(aiz::Style::Cpu));
  REQUIRE(frame.at(static_cast<int>(hot), 1).style == static_cast<std::uint16_t>(aiz::Style::Thermal));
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
  REQUIRE(aiz::customDefaultName(state, 0) == L"a.json");
  REQUIRE(aiz::customDefaultName(state, 1) == L"b = c.json");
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

TEST_CASE("DMON settings survive a restart without affecting other dashboards") {
  TemporaryConfig temp;
  aiz::Config cfg;
  aiz::TuiState state;
  aiz::Frame frame;
  const auto press = [&](aiz::Command cmd) { aiz::applyCommand(state, cfg, cmd); };
  state.latest.gpus.resize(1);
  auto& gpu = state.latest.gpus[0];
  gpu.tempC = 30;
  gpu.memoryTempC = 40;
  gpu.watts = 8;
  gpu.pcieRxMBps = gpu.pcieTxMBps = 0;
  gpu.pcieLinkGen = 4;
  gpu.pcieLinkWidth = 8;
  aiz::updateDashboardHistory(state, cfg);
  state.customViews = aiz::loadCustomViews({});
  cfg.fahrenheit = true;
  state.customGpuCount = 1;
  press(aiz::Command::ViewDmon);
  aiz::renderFrame(frame, {140, 40}, state, cfg, false);
  REQUIRE(shows(frame, L"gtemp"));
  REQUIRE(shows(frame, L"86"));
  REQUIRE(shows(frame, L"rxpci"));
  press(aiz::Command::ConfigureView);
  aiz::renderFrame(frame, {80, 24}, state, cfg, false);
  REQUIRE(shows(frame, L"1/118"));
  REQUIRE(showsReading(frame, L"> pwr (W)", L"[x]"));
  press(aiz::Command::Down);
  press(aiz::Command::Toggle);
  aiz::renderFrame(frame, {80, 24}, state, cfg, false);
  REQUIRE(showsReading(frame, L"> gtemp (F)", L"[ ]"));
  REQUIRE(showsReading(frame, L"mtemp (F)", L"[x]"));
  press(aiz::Command::NextSection);
  REQUIRE(state.configSel == 4);
  for (int i = 0; i < 61; ++i) press(aiz::Command::Down);
  press(aiz::Command::Toggle);
  aiz::renderFrame(frame, {80, 24}, state, cfg, false);
  REQUIRE(shows(frame, L"66/118"));
  REQUIRE(showsReading(frame, L"> pcie_mode", L"[ ]"));
  press(aiz::Command::Save);
  cfg = aiz::Config::load();
  aiz::renderFrame(frame, {140, 40}, state, cfg, false);
  REQUIRE(cfg.showGpu);
  REQUIRE(cfg.showGpuBars);
  REQUIRE(!shows(frame, L"gtemp"));
  REQUIRE(shows(frame, L"pwr"));
  REQUIRE(shows(frame, L"mtemp"));
  REQUIRE(shows(frame, L"/10"));
  aiz::renderFrame(frame, {600, 12}, state, cfg, false);
  REQUIRE(!shows(frame, L"pcie_mode"));
  REQUIRE(shows(frame, L"link"));
  REQUIRE(shows(frame, L"rxpci"));
  REQUIRE(cfg.viewOptions.count("builtin:dmon") == 1);
}

TEST_CASE("Intel custom views keep bandwidth gaps and combined video scoped to the selected adapter") {
  std::string error;
  REQUIRE(!aiz::parseCustomView(R"({"version":1,"title":"Test","layout":{
    "type":"bar","metric":"gpu.memory.read","label":"Rate"}})", error));
  aiz::Config cfg;
  aiz::TuiState state;
  state.overrideView = aiz::parseCustomView(R"({
    "version":1,"title":"Test","layout":{"type":"repeat","source":"gpus","maxColumns":2,
      "item":{"type":"column","children":[
        {"type":"timeline","label":"Read","metric":"gpu.memory.read","height":3},
        {"type":"bar","label":"Compute","metric":"gpu.compute.usage"},
        {"type":"bar","label":"BW","metric":"gpu.memory.bandwidth"},
        {"type":"value","label":"Reason","metric":"gpu.throttle.reason"},
        {"type":"value","label":"Free","metric":"gpu.vram.free"},
        {"type":"value","label":"Max","metric":"gpu.power.max_limit"},
        {"type":"gpuVideoBars"}
      ]}}
  })", error);
  REQUIRE(state.overrideView);
  state.customGpuCount = 2;
  state.latest.gpus.resize(2);
  auto& first = state.latest.gpus[0];
  first.source = "level-zero+fdinfo";
  first.videoActivityPct = 32;
  first.computeUtilPct = 0;
  first.memoryReadMBps = 18;
  first.memoryBandwidthPct = 50;
  first.throttleReason = "thermal";
  first.vramTotalGiB = 8;
  first.vramUsedGiB = 6;
  first.powerMaxLimitWatts = 225;
  state.latest.gpus[1].memoryReadMBps = 0;
  aiz::updateDashboardHistory(state, cfg);
  first.memoryReadMBps.reset();
  state.latest.gpus[1].memoryReadMBps = 27;
  aiz::updateDashboardHistory(state, cfg);
  REQUIRE(state.customHistory.gpus[0].memoryReadMBps.values().front() == 18);
  REQUIRE(std::isnan(state.customHistory.gpus[0].memoryReadMBps.values().back()));
  REQUIRE(state.customHistory.gpus[1].memoryReadMBps.values().front() == 0);
  REQUIRE(state.customHistory.gpus[1].memoryReadMBps.values().back() == 27);
  aiz::Frame frame;
  aiz::applyCommand(state, cfg, aiz::Command::ViewCustom);
  aiz::renderFrame(frame, {132, 32}, state, cfg, false);
  REQUIRE(shows(frame, L"Compute: 0.0%"));
  REQUIRE(shows(frame, L"Compute: N/A"));
  REQUIRE(shows(frame, L"BW: 50.0%"));
  REQUIRE(shows(frame, L"Reason: thermal"));
  REQUIRE(shows(frame, L"Free: 2.0 GiB"));
  REQUIRE(shows(frame, L"Max: 225.0 W"));
  REQUIRE(shows(frame, L"Media: 32.0%"));
}
