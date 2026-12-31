#pragma once

#include <aiz/bench/bench.h>
#include <aiz/config/config.h>
#include <aiz/i18n.h>
#include <aiz/metrics/process_list.h>
#include <aiz/tui/custom_view.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <aiz/tui/telemetry.h>

#include <aiz/metrics/timeline.h>

namespace aiz {

enum class Screen {
  Overview,
  Timelines,
  Dmon,
  Llm,
  MemoryMap,
  Custom,
  CustomPreview,
  CustomPicker,
  ViewSettings,
  Help,
  Benchmarks,
  Config,
  Hardware,
  Processes,
};

constexpr bool isInferenceDashboard(Screen screen) {
  return screen == Screen::Llm || screen == Screen::MemoryMap;
}

constexpr bool isCustomDashboard(Screen screen) {
  return screen == Screen::Overview || screen == Screen::Dmon ||
         screen == Screen::Custom || screen == Screen::CustomPreview;
}

enum class Command {
  None,
  Quit,
  Back,

  NavHelp,
  NavHardware,
  NavBenchmarks,
  NavConfig,
  NavProcesses,

  Up,
  Down,
  Left,
  Right,
  NextSection,
  Activate,
  Toggle,
  Save,
  Defaults,
  Refresh,

  SortProcessName,
  SortCpu,
  SortGpu,
  SortRam,
  SortVram,
  ToggleGpuOnly,
  CycleGpu,
  CycleProcessGpu = CycleGpu,
  ZoomIn,
  ZoomOut,
  ResetZoom,
  CyclePreset,
  CycleCpuMeters,
  SearchProcesses,
  PinProcess,
  ProcessPageUp,
  ProcessPageDown,

  BenchRunAll,
  BenchReport,
  BenchDetails,

  HardwareDetails,
  HardwarePageUp,
  HardwarePageDown,

  ViewOverview,
  ConfigureView,
  ChooseCustomView,
  ViewTimelines,
  ViewDmon,
  ViewLlm,
  ViewMemoryMap,
  ViewCustom,
  CycleCustomViews,
  CustomPageUp,
  CustomPageDown,
  CpuBarsPageUp,
  CpuBarsPageDown,
  HelpPageUp,
  HelpPageDown,
};

struct KeyEvent {
  Command cmd = Command::None;
};

// Keep an independent scale per device/server even when an old peak
// leaves the visible window or the ring buffer wraps.
struct DashboardSeries final : Timeline {
  explicit DashboardSeries(std::size_t capacity = 240) : Timeline(capacity) {}
  bool gpuClock = false;
  double maximumSeen = 0;
};

struct CustomGpuHistory {
  DashboardSeries usage;
  DashboardSeries clientBusy;
  DashboardSeries smActivity;
  DashboardSeries power;
  DashboardSeries temperature;
  DashboardSeries vram;
  DashboardSeries clock;
  DashboardSeries memoryActivity;
  DashboardSeries encoderUsage;
  DashboardSeries decoderUsage;
  DashboardSeries memoryClock;
  DashboardSeries throttled;
  DashboardSeries hotspotC;
  DashboardSeries memoryTempC;
  DashboardSeries voltageMv;
  DashboardSeries fanRpm;
  DashboardSeries fanPct;
  DashboardSeries gttUsedGiB;
  DashboardSeries computeUtilPct;
  DashboardSeries renderUtilPct;
  DashboardSeries copyUtilPct;
  DashboardSeries mediaEnhancementUtilPct;
  DashboardSeries threeDUtilPct;
  DashboardSeries euActivePct;
  DashboardSeries euStallPct;
  DashboardSeries euIdlePct;
  DashboardSeries memoryReadMBps;
  DashboardSeries memoryWriteMBps;
  DashboardSeries memoryBandwidthPct;
  DashboardSeries xeLinkRxMBps;
  DashboardSeries xeLinkTxMBps;
  DashboardSeries packagePowerWatts;
  DashboardSeries boardTempC;
  DashboardSeries regulatorTempC;
  DashboardSeries videoActivityPct;
  DashboardSeries pcieRx;
  DashboardSeries pcieTx;
  DashboardSeries pcieTotal;
  DashboardSeries pcieLoad;
  DashboardSeries pcieGen;
  DashboardSeries pcieWidth;
  DashboardSeries pcieEstimated;
};

struct InferenceHistory {
  DashboardSeries generation;
  DashboardSeries prompt;
  DashboardSeries queued;
  DashboardSeries kv;
};

using SampleClock = std::chrono::steady_clock;

struct PollTime {
  SampleClock::time_point time;
  std::chrono::milliseconds interval;
};

struct CustomViewHistory {
  // One timestamp per poll. Shorter histories (e.g. new servers) align at the right.
  std::deque<PollTime> times;
  std::deque<PollTime> gpuTimes;
  std::map<std::string, InferenceHistory> inference;
  DashboardSeries cpu;
  DashboardSeries hottestCore;
  DashboardSeries ram;
  DashboardSeries ramUsedGiB;
  DashboardSeries ramTotalGiB;
  DashboardSeries diskRead;
  DashboardSeries diskWrite;
  DashboardSeries networkRx;
  DashboardSeries networkTx;
  DashboardSeries pcieRx;
  DashboardSeries pcieTx;
  std::vector<CustomGpuHistory> gpus;
};

struct BenchEntry {
  BenchSpec spec;
  std::string title;
  bool available;
  std::string unavailableReason;
  std::optional<BenchResult> result;

  explicit BenchEntry(BenchSpec test);
};

struct BenchDevice {
  std::string label;
  std::string name;
  std::vector<BenchEntry> tests;
  bool collapsed = false;
  std::string selectedBackend{};  // Retain the column when moving to a header or another device.
  BenchCategory category = BenchCategory::Basic;
};

struct BenchCursor {
  int device = -1;
  int test = -1;  // A device header has no test.
  bool operator==(const BenchCursor&) const = default;
};

struct BenchmarkView {
  // The catalog is built once, before any worker starts. The worker updates
  // results and progress under this lock, and runs the test outside it.
  mutable std::mutex mutex;
  std::vector<BenchDevice> devices;
  BenchCategory category = BenchCategory::Basic;
  bool categoryFocus = true;
  std::map<BenchCategory, BenchCursor> categorySelections;
  bool detecting = false;
  BenchCursor selected;
  bool details = false;
  std::optional<BenchCursor> active;
  int completed = 0;
  int total = 0;
  bool stopping = false;
  std::wstring notice;

  bool canExport() const;
};

struct HardwareField {
  std::wstring label;
  std::wstring value;
  bool detail = false;
};

struct HardwareSection {
  std::wstring label;
  std::wstring name;
  std::vector<HardwareField> fields;
  std::wstring nativeTensorInputs;
  bool collapsed = false;
};

struct HardwareView {
  std::vector<HardwareSection> sections;
  int selected = 0;
  int scroll = 0;
  bool details = true;
  bool refreshing = false;
};

using ProcessLifetime = std::pair<int, std::uint64_t>;  // PID and start ticks
using ProcessKey = std::pair<ProcessLifetime, std::optional<int>>;

struct ProcessEntry {
  int pid = 0;
  std::string name;
  std::string cmdline;
  double cpuPct = 0.0;
  std::uint64_t ramBytes = 0;
  std::optional<double> gpuUtilPct;
  std::optional<double> vramUsedGiB;
  std::optional<double> gttUsedGiB;
  std::optional<int> gpuIndex;
  std::uint64_t startTicks = 0;
  ProcessLifetime lifetime() const { return {pid, startTicks}; }
  ProcessKey key() const { return {lifetime(), gpuIndex}; }
};

struct ProcessHistory {
  Timeline utilization{48};
  Timeline memory{48};
};

struct ProcessDevice {
  std::string name;
  std::optional<double> usedGiB;
  std::optional<double> totalGiB;
};

struct ProcessView {
  // Keep the sample intact so filtering and sorting also work when paused.
  std::vector<ProcessEntry> rows;
  std::vector<std::size_t> visible;
  std::size_t visiblePids = 0;
  std::vector<ProcessDevice> devices;
  std::map<int, InferenceTelemetry> inference;
  std::map<ProcessKey, ProcessHistory> history;
  Command sort = Command::SortVram;
  bool descending = true;
  bool explicitSort = false;
  bool gpuOnly = true;
  std::optional<int> device;
  bool onlyGpuProcesses() const { return gpuOnly || device.has_value(); }
  std::optional<ProcessLifetime> pinned;
  int selected = 0;
  bool followSelection = false;
  bool details = false;
  int detailScroll = 0;
  bool paused = false;
  bool sampled = false;
  bool searching = false;
  std::string query;
  int cursor = 0;
};

enum class TimelinePreset { Activity, Saved, Inference, Training, Thermal };
enum class CpuMeters { All, Busiest, Compact };

struct ServerMemoryUsage {
  double ramGiB = 0;
  std::map<unsigned, double> vramGiB;
};

struct DashboardSample {
  TelemetrySnapshot latest;
  CustomViewHistory customHistory;
  std::map<ProcessLifetime, ServerMemoryUsage> serverMemory;
};

struct DmonSample {
  std::string time;
  std::vector<GpuTelemetrySnapshot> gpus;
};

struct DmonView {
  std::deque<DmonSample> samples;
  // DMON names are static. Keep observed fields past gaps and history eviction.
  std::vector<std::set<std::string_view>> reported;
  bool available(std::string_view column, std::optional<std::size_t> focus) const;
  int column = 0;
  int rowsBack = 0;  // Zero follows the newest poll.
};

struct TuiState : DashboardSample {
  Screen screen = Screen::Overview;
  Screen settingsFrom = Screen::Overview;
  Config draft;
  Screen dashboard() const { return screen == Screen::ViewSettings ? settingsFrom : screen; }
  bool editingSettings() const { return screen == Screen::Config || screen == Screen::ViewSettings; }
  std::size_t cpuBarsPage = 0;
  int metricOffset = 0;
  std::string timelineDevice;
  std::set<std::string> foldedTimelines;
  CpuMeters cpuMeters = CpuMeters::All;
  TimelinePreset preset = TimelinePreset::Activity;
  unsigned zoomSeconds = 0;  // 0 follows the app's history and refresh settings.
  std::optional<DashboardSample> frozen;
  std::size_t cursorAgo = 0;  // Polls before the newest frozen sample.

  // Simple per-screen cursors.
  int helpScroll = 0;
  bool helpParams = false;
  int configSel = 0;
  int inferenceSel = 0;
  bool inferenceEditing = false;
  int inferenceCursor = 0;
  std::string inferenceInput;
  std::string inferenceError;
  int customViewSel = 0;
  bool customImportEditing = false;
  bool customImportPending = false;
  bool customImportDone = false;
  int customImportCursor = 0;
  std::string customImportSource;
  std::string customImportError;
  int customScroll = 0;
  DmonView dmon;
  std::uint64_t gpuSequence = 0;
  std::string llmServer;
  int llmScroll = 0;
  std::optional<DashboardSample> llmFrozen;
  void resetCustomScroll() {
    customScroll = dmon.column = dmon.rowsBack = 0;
  }
  std::vector<ViewEntry> customViews{horizontalBars()};
  std::string activeCustomId;
  std::string overrideViewId;
  std::optional<ViewDefinition> overrideView;
  std::size_t customGpuCount = 0;
  std::vector<CpuProcessInfo> customCpuProcesses;
  std::vector<CpuProcessInfo> customRamProcesses;
  // Independent of the search, sort order and pause state on the Processes page.
  std::vector<ProcessEntry> customGpuProcesses;

  BenchmarkView benchmarks;

  bool settingsSaveFailed = false;
  std::optional<i18n::MsgId> promptNotice;

  ProcessView processes;
  // The process filter also selects a GPU on the built-in dashboards.
  std::optional<std::size_t> selectedGpu() const {
    const auto index = processes.device;
    if (latest.gpus.size() < 2 || !index || *index < 0 ||
        static_cast<std::size_t>(*index) >= latest.gpus.size()) return std::nullopt;
    return static_cast<std::size_t>(*index);
  }

  // A focused DMON poll contributes one row. Imported tables always show every GPU.
  std::optional<std::size_t> dmonFocus() const {
    const auto view = editingSettings() ? settingsFrom : screen;
    return view == Screen::Dmon || view == Screen::Overview ? selectedGpu() : std::nullopt;
  }

  // Device names for section titles (best-effort; may be empty until probed).
  std::string cpuDevice;
  std::vector<std::string> gpuDeviceNames;
  std::string ramDevice;
  std::string diskDevice;
  std::string netDevice;

  // Debug: increments each rendered frame.
  std::uint64_t tick = 0;

  HardwareView hardware;
  // Keep the complete probe output for benchmark reports.
  std::vector<std::string> hardwareLines;
};

struct Cell {
  wchar_t ch = L' ';
  std::uint16_t style = 0;
  bool underline = false;
};

struct Frame {
  int width = 0;
  int height = 0;
  std::vector<Cell> cells;

  void resize(int w, int h);
  void clear(Cell fill = {});

  Cell& at(int x, int y);
  const Cell& at(int x, int y) const;
};

// Sentinel used by the shared renderer to mark columns that are covered by the
// previous cell's wide glyph (e.g., CJK characters). Backends must avoid
// drawing into these cells.
constexpr wchar_t kWideContinuation = static_cast<wchar_t>(0xFFFF);

// All styles are backend-defined mappings.
enum class Style : std::uint16_t {
  Default = 0,
  Header = 1,
  FooterKey = 2,
  FooterBlock = 7,
  FooterHot = 8,
  FooterActive = 9,
  Hot = 3,
  Section = 4,
  Value = 5,
  Warning = 6,
  Muted = 10,
  Cpu,
  Gpu,
  Memory,
  Thermal,
  Incoming,
  Outgoing,
  Inference,
  Track,
  PromptButton,
  Link,
};

struct Viewport {
  int width = 0;
  int height = 0;
};

// Drives shared state transitions.
// Note: this may mutate cfg for screen-local actions (e.g., Config toggles).
void applyCommand(TuiState& state, Config& cfg, Command cmd, const Viewport& vp = {});

// Renders the current screen into a full frame.
void renderFrame(Frame& out, const Viewport& vp, const TuiState& state, const Config& cfg, bool debugMode);

}  // namespace aiz
