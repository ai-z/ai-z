#include <aiz/config/config.h>

#include "test_framework.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>

#if defined(AI_Z_PLATFORM_LINUX)
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

static void setEnvVar(const char* key, const std::string& value) {
#if defined(_WIN32)
  _putenv_s(key, value.c_str());
#else
  setenv(key, value.c_str(), 1);
#endif
}

static fs::path makeTempDir() {
  const auto now = std::chrono::high_resolution_clock::now().time_since_epoch().count();
  fs::path dir = fs::temp_directory_path() / ("ai-z-tests-" + std::to_string(static_cast<long long>(now)));
  fs::create_directories(dir);
  return dir;
}

TEST_CASE("Config::load returns defaults when no config exists") {
  const fs::path temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());

  const aiz::Config cfg = aiz::Config::load();

  REQUIRE(cfg.showCpu == true);
  REQUIRE(cfg.showCpuBars == true);
  REQUIRE(cfg.showGpu == true);
  REQUIRE(cfg.showPcieOverlay);
  REQUIRE(cfg.showGpuBars == true);
  REQUIRE(cfg.showDiskReadBars == true);
  REQUIRE(cfg.showDiskWriteBars == true);
  REQUIRE(cfg.showNetRxBars == true);
  REQUIRE(cfg.showNetTxBars == true);
  REQUIRE(cfg.showRamBars == true);
  REQUIRE(cfg.showVramBars == true);
  REQUIRE(cfg.refreshMs == 500);
  REQUIRE(cfg.timelineSamples == 120);
  REQUIRE(cfg.colorTheme == aiz::ColorTheme::TokyoNight);
  REQUIRE(!cfg.intelEuProfiling);
  REQUIRE(cfg.timelineAgg == aiz::TimelineAgg::Max);
}

TEST_CASE("Terminal theme keys round trip and unknown names keep the default") {
  const auto temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());
  fs::create_directories(temp / "ai-z");
  const auto path = temp / "ai-z/config.ini";
  using Theme = aiz::ColorTheme;
  const std::pair<const char*, Theme> themes[] = {
      {"tokyo-night", Theme::TokyoNight}, {"catppuccin-mocha", Theme::CatppuccinMocha},
      {"gruvbox-dark", Theme::GruvboxDark}, {"nord", Theme::Nord}, {"dracula", Theme::Dracula},
      {"rose-pine-dawn", Theme::RosePineDawn}, {"classic", Theme::Classic}, {"colorful", Theme::Colorful},
  };
  for (const auto& [key, theme] : themes) {
    const std::string line = std::string("colorTheme=") + key + '\n';
    std::ofstream(path) << line;
    const auto cfg = aiz::Config::load();
    REQUIRE(cfg.colorTheme == theme);
    std::ostringstream saved;
    cfg.write(saved);
    REQUIRE(saved.str().find(line) != std::string::npos);
  }
  std::ofstream(path) << "colorTheme=unknown\n";
  REQUIRE(aiz::Config::load().colorTheme == Theme::TokyoNight);
  fs::remove_all(temp);
}

TEST_CASE("Intel EU profiling survives saved config and unrelated invalid display values") {
  const auto temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());
  fs::create_directories(temp / "ai-z");
  std::ofstream(temp / "ai-z/config.ini") << "refreshMs=bad\ntimelineSamples=\npeakWindowSec=999999999999999999999\n"
                                            "intelEuProfiling=yes\n";
  auto cfg = aiz::Config::load();
  REQUIRE(cfg.intelEuProfiling);
  REQUIRE(cfg.refreshMs == 500);
  REQUIRE(cfg.timelineSamples == 120);
  REQUIRE(cfg.peakWindowSec == 30);
  REQUIRE(cfg.save());
  REQUIRE(aiz::Config::load().intelEuProfiling);
  cfg.intelEuProfiling = false;
  REQUIRE(cfg.save());
  REQUIRE(!aiz::Config::load().intelEuProfiling);
  fs::remove_all(temp);
}

TEST_CASE("Config::load parses basic toggles and backward-compat keys") {
  const fs::path temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());

  const fs::path cfgDir = temp / "ai-z";
  fs::create_directories(cfgDir);

  const fs::path cfgFile = cfgDir / "config.ini";
  std::ofstream out(cfgFile);
  out << "showCpu=false\n";
  out << "showDisk=false\n";
  out << "showNet=false\n";
  out << "timelineAgg=mean\n";
  out.close();

  const aiz::Config cfg = aiz::Config::load();

  REQUIRE(cfg.showCpu == false);
  // Bars toggles are independent and default to all-on unless set explicitly.
  REQUIRE(cfg.showCpuBars == true);

  // Backward-compat: showDisk controls both read+write.
  REQUIRE(cfg.showDisk == false);
  REQUIRE(cfg.showDiskRead == false);
  REQUIRE(cfg.showDiskWrite == false);
  REQUIRE(cfg.showDiskReadBars == true);
  REQUIRE(cfg.showDiskWriteBars == true);

  // Backward-compat: showNet controls both Rx+Tx.
  REQUIRE(cfg.showNetRx == false);
  REQUIRE(cfg.showNetTx == false);
  REQUIRE(cfg.showNetRxBars == true);
  REQUIRE(cfg.showNetTxBars == true);

  // Synonym parsing.
  REQUIRE(cfg.timelineAgg == aiz::TimelineAgg::Avg);
}

TEST_CASE("Config saves the selected custom view without changing built-in settings") {
  const fs::path temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());
  aiz::Config cfg;
  cfg.customView = "user:custom=dashboard.json";
  cfg.showCpu = false;
  cfg.showGpuPower = false;
  cfg.showGpuTemp = false;
  cfg.showPcieOverlay = false;
  cfg.showVram = false;
  cfg.save();
  const auto loaded = aiz::Config::load();
  REQUIRE(loaded.customView == cfg.customView);
  REQUIRE(!loaded.showCpu);
  REQUIRE(!loaded.showGpuPower);
  REQUIRE(!loaded.showGpuTemp);
  REQUIRE(!loaded.showPcieOverlay);
  REQUIRE(!loaded.showVram);
  REQUIRE(loaded.showVramBars);
  fs::remove(temp / "ai-z" / "config.ini");
  fs::remove(temp / "ai-z");
  fs::remove(temp);
}

TEST_CASE("Inference settings round trip without enabling disabled discovery or logs") {
  const auto temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());
  aiz::Config cfg;
  REQUIRE(cfg.inference.enabled);
  REQUIRE(cfg.inference.discover);
  REQUIRE(cfg.inference.logs);
  cfg.inference.discover = false;
  cfg.inference.logs = false;
  cfg.inference.endpoint = "http://localhost:1234";
  cfg.inference.logFile = "timing logs/llama.log";
  cfg.inference.generationCounter = "my_engine:tokens_total";
  cfg.inference.promptCounter = "my_engine:input_total";
  cfg.save();
  REQUIRE(aiz::Config::load().inference == cfg.inference);
  fs::remove_all(temp);
}

TEST_CASE("Saving an older config drops retired dashboard keys and retains active preferences") {
  const auto temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());
  fs::create_directories(temp / "ai-z");
  const auto path = temp / "ai-z" / "config.ini";
  std::ofstream(path) << "showGpu=false\nshowGpuMinimal=true\nshowDiskMinimal=false\n"
                         "showNetworkMinimal=false\nshowGpuBars=true\ncustomView=builtin:gpu-fleet\n";
  const auto cfg = aiz::Config::load();
  REQUIRE(!cfg.showGpu);
  REQUIRE(cfg.showGpuBars);
  REQUIRE(cfg.customView == "builtin:menu");
  REQUIRE(cfg.save());
  {
    std::ifstream saved(path);
    REQUIRE(saved.good());
    for (std::string line; std::getline(saved, line);) REQUIRE(line.find("Minimal") == std::string::npos);
  }
  const auto reloaded = aiz::Config::load();
  REQUIRE(!reloaded.showGpu);
  REQUIRE(reloaded.showGpuBars);
  REQUIRE(reloaded.customView == cfg.customView);
  auto oldDmon = reloaded;
  oldDmon.customView = "builtin:dmon";
  oldDmon.viewOptions[oldDmon.customView]["dmon.p.pwr"] = 0;
  REQUIRE(oldDmon.save());
  const auto upgraded = aiz::Config::load();
  REQUIRE(upgraded.customView == "builtin:menu");
  REQUIRE(upgraded.viewOptions == oldDmon.viewOptions);
  fs::remove_all(temp);
}

TEST_CASE("Display keys keep their order, legacy defaults and bounded sampling values") {
  const auto temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());
  fs::create_directories(temp / "ai-z");
  const auto path = temp / "ai-z/config.ini";
  std::ofstream(path) << "showCpuHot=true\nshowCpu=false\nshowCpuBars=false\n"
                         "showPcie=false\nshowPcieRx=true\nshowNetRxBars=false\n"
                         "refreshMs=4294967295\ntimelineSamples=0\n";
  auto cfg = aiz::Config::load();
  REQUIRE(cfg.refreshMs == aiz::Config::maxRefreshMs);
  REQUIRE(cfg.timelineSamples == 1);
  REQUIRE(!cfg.showCpu);
  REQUIRE(cfg.showCpuHot);
  REQUIRE(!cfg.showCpuHotBars);
  REQUIRE(cfg.showPcieRx);
  REQUIRE(!cfg.showPcieTx);
  REQUIRE(!cfg.showNetRxBars);
  REQUIRE(cfg.save());
  std::ostringstream expected, actual;
  cfg.write(expected);
  aiz::Config::load().write(actual);
  REQUIRE(expected.str() == actual.str());
  std::ofstream(path) << "refreshMs=0\ntimelineSamples=8000\n";
  cfg = aiz::Config::load();
  REQUIRE(cfg.refreshMs == aiz::Config::minRefreshMs);
  REQUIRE(cfg.timelineSamples == aiz::Config::maxTimelineSamples);
  fs::remove_all(temp);
}

TEST_CASE("Saving refuses non-file destinations and leaves the draft retryable") {
  const auto temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());
  const auto dir = temp / "ai-z";
  const auto path = dir / "config.ini";
  fs::create_directories(path);
  aiz::Config cfg;
  cfg.language = "zh-CN";
  REQUIRE(!cfg.save());
  REQUIRE(fs::is_directory(path));
  REQUIRE(std::distance(fs::directory_iterator(dir), fs::directory_iterator{}) == 1);
  fs::remove(path);
  REQUIRE(cfg.save());
  REQUIRE(aiz::Config::load().language == cfg.language);
  fs::remove_all(temp);
}

#if defined(AI_Z_PLATFORM_LINUX)
TEST_CASE("A short config write preserves the original bytes and removes the staging file") {
  const auto temp = makeTempDir();
  setEnvVar("XDG_CONFIG_HOME", temp.string());
  const auto dir = temp / "ai-z";
  const auto path = dir / "config.ini";
  aiz::Config cfg;
  REQUIRE(cfg.save());
  const auto contents = [&]() {
    std::ifstream in(path);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  const auto original = contents();
  REQUIRE(original.size() > 100);
  cfg.language = "zh-CN";
  // Apply the size limit only in this short-lived, single-threaded test child.
  const auto pid = ::fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    std::signal(SIGXFSZ, SIG_IGN);
    const rlimit cap{100, 100};
    if (::setrlimit(RLIMIT_FSIZE, &cap) != 0) ::_exit(2);
    ::_exit(cfg.save() ? 1 : 0);
  }
  int status = 0;
  REQUIRE(::waitpid(pid, &status, 0) == pid);
  REQUIRE(status == 0);
  REQUIRE(contents() == original);
  REQUIRE(std::distance(fs::directory_iterator(dir), fs::directory_iterator{}) == 1);
  const auto linked = temp / "linked.ini";
  fs::rename(path, linked);
  fs::permissions(linked, fs::perms::owner_read | fs::perms::owner_write);
  fs::create_symlink(linked, path);
  REQUIRE(cfg.save());
  REQUIRE(fs::is_symlink(path));
  REQUIRE(fs::status(linked).permissions() == (fs::perms::owner_read | fs::perms::owner_write));
  REQUIRE(aiz::Config::load().language == cfg.language);
  fs::remove_all(temp);
}
#endif
