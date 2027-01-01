#pragma once

#include <cstdint>
#include <iosfwd>
#include <map>
#include <string>

namespace aiz {

inline constexpr char kSystemOverview[] = "builtin:system-overview";
inline constexpr char kDmonView[] = "builtin:dmon";
inline constexpr char kBarsView[] = "builtin:h-bars";
inline constexpr char kDefaultCustomView[] = "builtin:menu";

enum class TimelineAgg {
  Max,  // max in bucket (preserves spikes)
  Avg,  // average in bucket
};

enum class ColorTheme {
  Classic, Colorful, TokyoNight, CatppuccinMocha, GruvboxDark, Nord, Dracula, RosePineDawn,
};

enum class MetricNameColor {
  Cyan,
  White,
  Green,
  Yellow,
};

enum class TimelineGraphStyle {
  Block,   // Classic block characters (█▓)
  Braille, // Braille dot patterns for high resolution
  Smooth,  // Half-block characters for smooth lines
};

struct InferenceConfig {
  bool enabled = true;
  bool discover = true;
  bool logs = true;
  std::string endpoint;
  std::string logFile;
  std::string generationCounter;
  std::string promptCounter;
  bool operator==(const InferenceConfig&) const = default;
};

struct Config {
  InferenceConfig inference;
  // Display toggles
  bool showCpu = true;
  bool showCpuHot = true;
  bool showGpu = true;
  bool showGpuMem = false;
  bool showGpuClock = false;
  bool showGpuMemClock = false;
  bool showGpuEnc = false;
  bool showGpuDec = false;
  // Backward-compat aggregate toggle (controls both read+write).
  bool showDisk = false;
  bool showDiskRead = false;
  bool showDiskWrite = false;
  bool showNetRx = false;
  bool showNetTx = false;
  bool showPcieRx = true;
  bool showPcieTx = false;
  bool showRam = false;
  bool showVram = true;
  bool showGpuPower = true;
  bool showGpuTemp = true;

  // H. Bars view display toggles (independent from Timelines view).
  // Defaults are "all on" so H. Bars is maximally informative out of the box.
  bool showCpuBars = true;
  bool showCpuHotBars = true;
  bool showGpuBars = true;
  bool showGpuMemBars = true;
  bool showGpuClockBars = true;
  bool showGpuMemClockBars = true;
  bool showGpuEncBars = true;
  bool showGpuDecBars = true;
  bool showDiskReadBars = true;
  bool showDiskWriteBars = true;
  bool showNetRxBars = true;
  bool showNetTxBars = true;
  bool showPcieRxBars = true;
  bool showPcieTxBars = true;
  bool showRamBars = true;
  bool showVramBars = true;

  // Sampling
  static constexpr std::uint32_t minRefreshMs = 200, maxRefreshMs = 5000;
  static constexpr std::uint32_t maxTimelineSamples = 4096;
  std::uint32_t refreshMs = 500;
  std::uint32_t timelineSamples = 120;
  bool intelEuProfiling = false;

  bool fahrenheit = false;
  std::string language;  // Empty follows the system locale.

  // Timelines
  bool showInference = true;
  bool compactGraphs = false;
  bool showPcieOverlay = true;

  // Peak value display
  bool showPeakValues = true;
  std::uint32_t peakWindowSec = 30;  // Peak window in seconds (default 30s)

  // Timeline rendering
  TimelineAgg timelineAgg = TimelineAgg::Max;
  TimelineGraphStyle timelineGraphStyle = TimelineGraphStyle::Braille;

  // UI colors
  ColorTheme colorTheme = ColorTheme::TokyoNight;
  MetricNameColor metricNameColor = MetricNameColor::Cyan;
  // Destination of key 4. Opening a view from the menu does not change this preference.
  std::string customView = kDefaultCustomView;

  // Dashboard overrides keyed by library ID, never by display title.
  using ViewOptions = std::map<std::string, int>;
  std::map<std::string, ViewOptions> viewOptions;

  static Config load();
  static std::string path();
  void write(std::ostream& out) const;
  bool save() const;
};

}  // namespace aiz
