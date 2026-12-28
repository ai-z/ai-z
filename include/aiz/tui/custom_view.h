#pragma once

#include <aiz/config/config.h>

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aiz {

inline constexpr std::size_t kMaxCustomViewBytes = 128 * 1024;
inline constexpr std::size_t kMaxUserCustomViews = 128;
inline constexpr std::size_t kMaxCustomViewImportSource = 8192;

enum class ViewWidget { Row, Column, Repeat, Timeline, Bar, Value, Text, ProcessTable, GpuProcessTable, GpuVideoBars, InferencePanel, Dmon };
enum class ViewRepeat { None, Gpus, CpuCores, Inference };
enum class ViewMetric {
  LlmEngine, LlmModel, LlmSource, LlmGeneration, LlmPrompt, LlmLastGeneration, LlmLastPrompt,
  LlmActive, LlmQueued, LlmKv, LlmTtft, LlmContextUsed, LlmContextSize,
  CpuUsage, CpuHottestCore, CpuCoreUsage, CpuCoreId, CpuName, CpuTemperature,
  RamUsage, RamSummary, GpuUsage, GpuPower, GpuVramUsage, GpuVramUsed, GpuVramTotal,
  GpuIndex, GpuName, GpuTemperature, GpuClock, GpuMemoryActivity, GpuEncoderUsage,
  GpuDecoderUsage, GpuMemoryClock, GpuPcieRx, GpuPcieTx,
  GpuHotspot, GpuMemTemp, GpuPowerLimit, GpuVoltage, GpuFanRpm, GpuFanPct, GpuGttUsed,
  GpuGttTotal, GpuVideo, GpuThrottled, GpuEccCorrected, GpuEccUncorrected, GpuEccDeferred,
  GpuClientBusy, GpuCompute, GpuRender, GpuCopy, GpuMediaEnhancement, GpuThreeD,
  GpuEuActive, GpuEuStall, GpuEuIdle, GpuMemoryRead, GpuMemoryWrite,
  GpuMemoryBandwidth, GpuXeRx, GpuXeTx, GpuPackagePower, GpuPackageEnergy,
  GpuBurst, GpuPeak, GpuBoardTemp, GpuRegulatorTemp, GpuThrottleReason,
  GpuOfflinePages, GpuEccEnabled, GpuHealth, GpuMaxLimit, GpuVramFree,
  GpuPcieLink, GpuPcieCapacity, GpuPcieTotal, GpuPcieStatus, DiskRead, DiskWrite, NetworkRx, NetworkTx,
};

struct ViewNode {
  ViewWidget type = ViewWidget::Text;
  std::string label{};
  std::vector<ViewNode> children{};
  ViewMetric metric = ViewMetric::CpuUsage;
  ViewRepeat repeat = ViewRepeat::None;
  std::optional<TimelineGraphStyle> graphStyle{};
  int height = 5;
  int stackBelow = 60;
  int maxColumns = 1;
  int minItemWidth = 24;
  int processRows = 8;
  bool segmented = false;
  bool sortByRam = false;
  std::string dmonGroups{};
  std::vector<bool> dmonVisible{};  // Empty enables every column in the selected groups.
};

struct ViewDefinition {
  std::string title;
  ViewNode layout;
  int cpuProcessRows = 0;
  int ramProcessRows = 0;
  bool gpuProcesses = false;
};

struct ViewEntry {
  std::string id;
  std::string title;
  std::optional<ViewDefinition> definition;
  std::string error{};
  bool bundled = false;

  // H. Bars uses the native monitoring renderer and has no JSON layout.
  bool available() const { return definition.has_value() || id == kBarsView; }
};

struct ViewImportResult {
  std::optional<ViewEntry> entry;
  std::string error;
};

std::optional<ViewDefinition> parseCustomView(std::string_view text, std::string& error);
std::optional<ViewDefinition> loadCustomView(const std::filesystem::path& path, std::string& error,
                                            std::string* source = nullptr);
const ViewEntry& systemOverview();
const ViewEntry& dmonView();
ViewEntry horizontalBars();
std::vector<ViewEntry> loadCustomViews(const std::filesystem::path& userDirectory);
ViewImportResult importCustomView(std::string_view source, const std::filesystem::path& userDirectory,
                                  const std::atomic<bool>& cancel);
bool isPercentViewMetric(ViewMetric metric);

}  // namespace aiz
