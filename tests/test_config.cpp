#include <aiz/config/config.h>

#include "test_framework.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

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
  REQUIRE(!cfg.intelEuProfiling);
  REQUIRE(cfg.timelineAgg == aiz::TimelineAgg::Max);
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
