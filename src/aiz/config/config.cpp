#include <aiz/config/config.h>

#include <aiz/platform/config_paths.h>

#include "color_themes.h"
#include "../platform/atomic_file.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

namespace aiz {

static fs::path configPath() {
  return platform::configDirectory() / "config.ini";
}

static bool parseBool(std::string v, bool fallback) {
  for (char& c : v) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
  if (v == "0" || v == "false" || v == "no" || v == "off") return false;
  return fallback;
}

// Headless monitoring also reads this file. A malformed display preference
// shouldn't prevent a snapshot or dmon session from starting.
static std::uint32_t parseUnsigned(const std::string& text, std::uint32_t fallback) {
  std::uint32_t value;
  const auto end = text.data() + text.size();
  const auto [ptr, error] = std::from_chars(text.data(), end, value);
  return error == std::errc{} && ptr == end ? value : fallback;
}

static TimelineAgg parseTimelineAgg(std::string v, TimelineAgg fallback) {
  for (char& c : v) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (v == "max" || v == "peak" || v == "highest") return TimelineAgg::Max;
  if (v == "avg" || v == "average" || v == "mean") return TimelineAgg::Avg;
  return fallback;
}

static const char* timelineAggToString(TimelineAgg v) {
  switch (v) {
    case TimelineAgg::Max:
      return "max";
    case TimelineAgg::Avg:
      return "avg";
    default:
      return "max";
  }
}

static ColorTheme parseColorTheme(std::string v, ColorTheme fallback) {
  for (char& c : v) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (c == ' ') c = '-';
  }
  if (v == "tokyonight") return ColorTheme::TokyoNight;
  if (v == "rosé-pine-dawn") return ColorTheme::RosePineDawn;
  for (const auto& choice : kColorThemes)
    if (v == choice.key) return choice.theme;
  return fallback;
}

static MetricNameColor parseMetricNameColor(std::string v, MetricNameColor fallback) {
  for (char& c : v) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (v == "cyan" || v == "lightblue" || v == "light-blue" || v == "light blue") return MetricNameColor::Cyan;
  if (v == "white" || v == "gray" || v == "grey") return MetricNameColor::White;
  if (v == "green") return MetricNameColor::Green;
  if (v == "yellow" || v == "amber") return MetricNameColor::Yellow;
  return fallback;
}

static const char* metricNameColorToString(MetricNameColor v) {
  switch (v) {
    case MetricNameColor::White:
      return "white";
    case MetricNameColor::Green:
      return "green";
    case MetricNameColor::Yellow:
      return "yellow";
    case MetricNameColor::Cyan:
    default:
      return "cyan";
  }
}

static TimelineGraphStyle parseTimelineGraphStyle(std::string v, TimelineGraphStyle fallback) {
  for (char& c : v) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (v == "block" || v == "blocks" || v == "classic") return TimelineGraphStyle::Block;
  if (v == "braille" || v == "dots" || v == "highres") return TimelineGraphStyle::Braille;
  if (v == "smooth" || v == "halfblock" || v == "half-block") return TimelineGraphStyle::Smooth;
  return fallback;
}

static const char* timelineGraphStyleToString(TimelineGraphStyle v) {
  switch (v) {
    case TimelineGraphStyle::Block:
      return "block";
    case TimelineGraphStyle::Smooth:
      return "smooth";
    case TimelineGraphStyle::Braille:
    default:
      return "braille";
  }
}

struct DisplayField {
  const char* name;
  bool Config::*value;
};

// Keep key order stable for --agent defaults and previously saved profiles.
static constexpr DisplayField displayFields[] = {
    {"showCpu", &Config::showCpu},
    {"showCpuHot", &Config::showCpuHot},
    {"showGpu", &Config::showGpu},
    {"showGpuMem", &Config::showGpuMem},
    {"showGpuClock", &Config::showGpuClock},
    {"showGpuMemClock", &Config::showGpuMemClock},
    {"showGpuEnc", &Config::showGpuEnc},
    {"showGpuDec", &Config::showGpuDec},
    {"showDiskRead", &Config::showDiskRead},
    {"showDiskWrite", &Config::showDiskWrite},
    {"showNetRx", &Config::showNetRx},
    {"showNetTx", &Config::showNetTx},
    {"showPcieRx", &Config::showPcieRx},
    {"showPcieTx", &Config::showPcieTx},
    {"showRam", &Config::showRam},
    {"showVram", &Config::showVram},
    {"showGpuPower", &Config::showGpuPower},
    {"showGpuTemp", &Config::showGpuTemp},
    {"showCpuBars", &Config::showCpuBars},
    {"showCpuHotBars", &Config::showCpuHotBars},
    {"showGpuBars", &Config::showGpuBars},
    {"showGpuMemBars", &Config::showGpuMemBars},
    {"showGpuClockBars", &Config::showGpuClockBars},
    {"showGpuMemClockBars", &Config::showGpuMemClockBars},
    {"showGpuEncBars", &Config::showGpuEncBars},
    {"showGpuDecBars", &Config::showGpuDecBars},
    {"showDiskReadBars", &Config::showDiskReadBars},
    {"showDiskWriteBars", &Config::showDiskWriteBars},
    {"showNetRxBars", &Config::showNetRxBars},
    {"showNetTxBars", &Config::showNetTxBars},
    {"showPcieRxBars", &Config::showPcieRxBars},
    {"showPcieTxBars", &Config::showPcieTxBars},
    {"showRamBars", &Config::showRamBars},
    {"showVramBars", &Config::showVramBars},
};

Config Config::load() {
  Config cfg;
  bool sawCpuHot = false;
  bool sawCpuHotBars = false;

  std::ifstream in(configPath());
  if (!in.is_open()) {
    return cfg;
  }

  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    const auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string key = line.substr(0, eq);
    std::string val = line.substr(eq + 1);
    if (!val.empty() && val.back() == '\r') val.pop_back();

    const auto field = std::find_if(std::begin(displayFields), std::end(displayFields),
                                    [&](const auto& entry) { return key == entry.name; });
    if (field != std::end(displayFields)) {
      auto& toggle = cfg.*field->value;
      toggle = parseBool(val, toggle);
      // Old configs did not have independent hottest-core toggles.
      if (key == "showCpuHot") sawCpuHot = true;
      if (key == "showCpuHotBars") sawCpuHotBars = true;
      if (key == "showCpu" && !sawCpuHot) cfg.showCpuHot = toggle;
      if (key == "showCpuBars" && !sawCpuHotBars) cfg.showCpuHotBars = toggle;
    }
    else if (key == "showDisk") {
      // Backward compat: old single toggle controls both.
      const bool v = parseBool(val, cfg.showDisk);
      cfg.showDisk = v;
      cfg.showDiskRead = v;
      cfg.showDiskWrite = v;
    }
    else if (key == "showNet") {
      // Backward compat: single toggle controls both.
      const bool v = parseBool(val, true);
      cfg.showNetRx = v;
      cfg.showNetTx = v;
    }
    else if (key == "showPcie") {
      // Backward compat: old single toggle controls both.
      const bool v = parseBool(val, true);
      cfg.showPcieRx = v;
      cfg.showPcieTx = v;
    }
    else if (key == "refreshMs")
      cfg.refreshMs = std::clamp(parseUnsigned(val, cfg.refreshMs), minRefreshMs, maxRefreshMs);
    else if (key == "timelineSamples")
      cfg.timelineSamples = std::clamp(parseUnsigned(val, cfg.timelineSamples), 1u, maxTimelineSamples);
    else if (key == "intelEuProfiling") cfg.intelEuProfiling = parseBool(val, cfg.intelEuProfiling);
    else if (key == "showPeakValues") cfg.showPeakValues = parseBool(val, cfg.showPeakValues);
    else if (key == "peakWindowSec") cfg.peakWindowSec = parseUnsigned(val, cfg.peakWindowSec);
    else if (key == "timelineAgg") cfg.timelineAgg = parseTimelineAgg(val, cfg.timelineAgg);
    else if (key == "timelineGraphStyle") cfg.timelineGraphStyle = parseTimelineGraphStyle(val, cfg.timelineGraphStyle);
    else if (key == "colorTheme") cfg.colorTheme = parseColorTheme(val, cfg.colorTheme);
    else if (key == "metricNameColor") cfg.metricNameColor = parseMetricNameColor(val, cfg.metricNameColor);
    else if (key == "llmEnabled") cfg.inference.enabled = parseBool(val, cfg.inference.enabled);
    else if (key == "llmDiscover") cfg.inference.discover = parseBool(val, cfg.inference.discover);
    else if (key == "llmLogs") cfg.inference.logs = parseBool(val, cfg.inference.logs);
    else if (key == "llmEndpoint") cfg.inference.endpoint = val;
    else if (key == "llmLogFile") cfg.inference.logFile = val;
    else if (key == "llmGenerationCounter") cfg.inference.generationCounter = val;
    else if (key == "llmPromptCounter") cfg.inference.promptCounter = val;
    else if (key == "customView" && !val.empty() && val != kSystemOverview) {
      const bool retired = val == kDmonView || val == "builtin:compute-grid" ||
                           val == "builtin:gpu-fleet" || val == "builtin:compact-meters";
      cfg.customView = retired ? kDefaultCustomView : val;
    }
    else if (key == "fahrenheit") cfg.fahrenheit = parseBool(val, false);
    else if (key == "language" && (val == "en" || val == "zh-CN")) cfg.language = val;
    else if (key == "showInference") cfg.showInference = parseBool(val, true);
    else if (key == "compactGraphs") cfg.compactGraphs = parseBool(val, false);
    else if (key == "showPcieOverlay") cfg.showPcieOverlay = parseBool(val, cfg.showPcieOverlay);
    else if (key == "viewOption") {
      std::istringstream fields(val);
      std::string id, option;
      int value;
      if (fields >> std::quoted(id) >> std::quoted(option) >> value && !id.empty() && !option.empty() &&
          id.find_first_of("\r\n") == id.npos && option.find_first_of("\r\n") == option.npos)
        cfg.viewOptions[id][option] = value;
    }
  }

  return cfg;
}

std::string Config::path() {
  return configPath().string();
}

bool Config::save() const {
  const fs::path path = configPath();
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  if (ec) return false;

  std::ostringstream out;
  write(out);
  return out && platform::writeFileAtomically(path, out.str());
}

void Config::write(std::ostream& out) const {
  out << "# ai-z config\n";
  for (const auto& field : displayFields)
    out << field.name << '=' << (this->*field.value ? "true" : "false") << '\n';
  out << "refreshMs=" << refreshMs << "\n";
  out << "timelineSamples=" << timelineSamples << "\n";
  out << "intelEuProfiling=" << (intelEuProfiling ? "true" : "false") << "\n";
  out << "showPeakValues=" << (showPeakValues ? "true" : "false") << "\n";
  out << "peakWindowSec=" << peakWindowSec << "\n";
  out << "timelineAgg=" << timelineAggToString(timelineAgg) << "\n";
  out << "timelineGraphStyle=" << timelineGraphStyleToString(timelineGraphStyle) << "\n";
  out << "colorTheme=" << kColorThemes[colorThemeIndex(colorTheme)].key << "\n";
  out << "metricNameColor=" << metricNameColorToString(metricNameColor) << "\n";
  out << "llmEnabled=" << inference.enabled << "\n";
  out << "llmDiscover=" << inference.discover << "\n";
  out << "llmLogs=" << inference.logs << "\n";
  out << "llmEndpoint=" << inference.endpoint << "\n";
  out << "llmLogFile=" << inference.logFile << "\n";
  out << "llmGenerationCounter=" << inference.generationCounter << "\n";
  out << "llmPromptCounter=" << inference.promptCounter << "\n";
  out << "customView=" << customView << "\n";
  out << "language=" << language << "\n";
  out << "fahrenheit=" << fahrenheit << "\n";
  out << "showInference=" << showInference << "\n";
  out << "compactGraphs=" << compactGraphs << "\n";
  out << "showPcieOverlay=" << (showPcieOverlay ? "true" : "false") << "\n";
  for (const auto& [id, options] : viewOptions) {
    for (const auto& [key, value] : options)
      out << "viewOption=" << std::quoted(id) << ' ' << std::quoted(key) << ' ' << value << '\n';
  }
}

}  // namespace aiz
