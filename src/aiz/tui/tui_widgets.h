#pragma once

#include <aiz/tui/tui_core.h>

namespace aiz {

void handleHelpCommand(TuiState& state, Command cmd, const Viewport& vp);
void renderHelp(Frame& frame, const TuiState& state);

struct HardwareInfo;
void updateHardwareView(TuiState& state, const HardwareInfo& info);
void handleHardwareCommand(TuiState& state, Command cmd, const Viewport& vp);
void renderHardware(Frame& frame, const TuiState& state);

Command processKey(char key);
void updateProcesses(TuiState& state, std::vector<ProcessEntry> rows);
void filterProcesses(ProcessView& view);
void cycleGpu(ProcessView& view, std::size_t count);
std::string ramAmount(double usedGiB, double totalGiB, int width, std::optional<double> pct = {});
inline bool intelMediaSource(const GpuTelemetrySnapshot& gpu) {
  return gpu.source == "level-zero" || gpu.source == "igcl" || gpu.source.ends_with("+fdinfo");
}

bool showClientActivity(const GpuTelemetrySnapshot& gpu, const CustomGpuHistory* history);
void updateDashboardHistory(TuiState& state, const Config& cfg, SampleClock::time_point now = SampleClock::now());
double dashboardRateScale(double peak);
std::wstring sparkline(const Timeline& history, int space, double scale);
struct HistoryPlot {
  Frame& frame;
  int x, y, width, height;
};

// Returns the peak inside the exact time window, independent of the chart scale.
std::optional<double> drawDashboardHistory(HistoryPlot plot, const CustomViewHistory& history, const Config& cfg,
                                           const DashboardSeries& series, double maximum, TimelineGraphStyle style,
                                           Style accent, std::optional<ViewMetric> overviewMetric = {},
                                           std::size_t gpu = 0);
void renderLlm(Frame& frame, const TuiState& state, const Config& cfg);
void renderMemoryMap(Frame& out, const TuiState& state, const Config& cfg, const DashboardSample& data,
                     const InferenceTelemetry* server);
int memoryMapMaxScroll(const TuiState& state, const Config& cfg, const DashboardSample& data,
                       const InferenceTelemetry* server, const Viewport& vp);
void handleLlmCommand(TuiState& state, const Config& cfg, Command cmd, const Viewport& vp);
void handleMonitoringCommand(TuiState& state, const Config& cfg, Command cmd, const Viewport& vp);
void renderMonitoring(Frame& frame, int headerWidth, const TuiState& state, const Config& cfg);
std::wstring busiestCpu(const TelemetrySnapshot& latest);
bool handleProcessCommand(ProcessView& view, Command cmd, const Viewport& vp);
void renderProcesses(Frame& frame, const ProcessView& view, const Config& cfg);

bool handleBenchCommand(BenchmarkView& view, Command cmd);
void renderBenchmarks(Frame& frame, const BenchmarkView& view);
std::wstring benchmarkProgressText(const BenchmarkView& view);
std::wstring benchmarkResultsText(const BenchmarkView& view, int columns);

std::string pcieLinkText(const GpuTelemetrySnapshot& gpu);

std::wstring wideText(std::string_view text);
void drawText(Frame& frame, int x, int y, const std::wstring& text, Style style);
std::size_t textWidth(std::wstring_view text);
std::wstring clipToWidth(std::wstring_view text, std::size_t width);
bool appendIfFits(std::wstring& line, const std::wstring& part, int width);
std::wstring takeWrappedLine(std::wstring_view& text, int available);

void drawHistoryBars(Frame& frame, int topY, int leftX, int height, const Timeline& graph,
                     double maxValue, TimelineGraphStyle graphStyle, Style accent);
void drawHorizontalBarNoClear(Frame& frame, int y, int leftX, int width, double value, double maxValue,
                              Style accent, bool segmented = false);

std::optional<std::size_t> selectedCustomView(const TuiState& state, const Config& cfg);
std::wstring customDefaultName(const TuiState& state, std::optional<std::size_t> index);
std::optional<std::size_t> customViewIndex(const TuiState& state, std::string_view id);
const ViewEntry* highlightedCustomView(const TuiState& state);
const ViewEntry* currentCustomEntry(const TuiState& state, const Config& cfg);
bool isBarsView(const TuiState& state, const Config& cfg);
std::wstring customPreviewTitle(const TuiState& state);
std::optional<ViewDefinition> activeCustomView(const TuiState& state, const Config& cfg);
void resetInference(TuiState& state);
void handleSettingsCommand(TuiState& state, Config& cfg, Command cmd);
void renderSettings(Frame& frame, const TuiState& state);
void renderDashboard(Frame& frame, const TuiState& state, const Config& cfg);
Style metricNameStyle(const Config& cfg);
Style metricAccent(const Config& cfg, ViewMetric metric);
inline double displayTemperature(double celsius, const Config& cfg) {
  return cfg.fahrenheit ? celsius * 1.8 + 32.0 : celsius;
}
int maxCustomScroll(const TuiState& state, const Config& cfg, const Viewport& vp);
void scrollCustomView(TuiState& state, const Config& cfg, Command cmd, const Viewport& vp);
void renderInferenceEditor(Frame& frame, int top, const TuiState& state);
std::string& inferenceSetting(InferenceConfig& cfg, int row);
void renderCustomView(Frame& frame, const TuiState& state, const Config& cfg, int headerWidth);
int customMenuPageSize(const Viewport& vp);
void renderCustomViewPicker(Frame& frame, const TuiState& state, const Config& cfg);
void renderCustomAssistant(Frame& frame, const TuiState& state, int x, int y, int width, int bottom);

}  // namespace aiz
