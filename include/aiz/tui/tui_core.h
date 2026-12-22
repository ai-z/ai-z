#pragma once

#include <aiz/bench/bench.h>
#include <aiz/config/config.h>
#include <aiz/i18n.h>
#include <aiz/metrics/process_list.h>
#include <aiz/tui/custom_view.h>

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <aiz/tui/telemetry.h>

#include <aiz/metrics/timeline.h>

namespace aiz {

enum class Screen {
  Overview,
  Timelines,
  Minimal,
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

constexpr bool isCustomDashboard(Screen screen) {
  return screen == Screen::Overview || screen == Screen::Custom || screen == Screen::CustomPreview;
}

enum class TimelineView {
  Timelines,
  Bars,
};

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
  CycleProcessGpu,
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
  ViewBars,
  ViewMinimal,
  ViewCustom,
  CycleCustomViews,
  CustomPageUp,
  CustomPageDown,
  CpuBarsPageUp,
  CpuBarsPageDown,
};

struct KeyEvent {
  Command cmd = Command::None;
};

struct CustomGpuHistory {
  Timeline usage{240};
  Timeline power{240};
  Timeline memoryActivity{240};
  Timeline encoderUsage{240};
  Timeline decoderUsage{240};
  Timeline memoryClock{240};
  Timeline hotspotC{240};
  Timeline memoryTempC{240};
  Timeline voltageMv{240};
  Timeline fanRpm{240};
  Timeline fanPct{240};
  Timeline gttUsedGiB{240};
  Timeline videoActivityPct{240};
  Timeline pcieRx{240};
  Timeline pcieTx{240};
  Timeline pcieTotal{240};
};

struct InferenceHistory {
  Timeline generation{240};
  Timeline prompt{240};
};

struct CustomViewHistory {
  std::map<std::string, InferenceHistory> inference;
  Timeline cpu{240};
  Timeline hottestCore{240};
  Timeline ram{240};
  Timeline diskRead{240};
  Timeline diskWrite{240};
  Timeline networkRx{240};
  Timeline networkTx{240};
  std::vector<CustomGpuHistory> gpus;
};

struct BenchEntry {
  BenchSpec spec;
  std::string title;
  bool available;
  std::optional<BenchResult> result;

  explicit BenchEntry(BenchSpec test)
      : spec(std::move(test)), title(spec.benchmark->name()), available(spec.benchmark->isAvailable()) {}
};

struct BenchDevice {
  std::string label;
  std::string name;
  std::vector<BenchEntry> tests;
  bool collapsed = false;
  std::string selectedBackend;  // Retain the column when moving to a header or another device.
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
  bool details = false;
  bool refreshing = false;
};

using ProcessKey = std::pair<int, std::optional<int>>;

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
  ProcessKey key() const { return {pid, gpuIndex}; }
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
  std::optional<int> pinnedPid;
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

struct TuiState {
  Screen screen = Screen::Overview;
  Screen settingsFrom = Screen::Overview;
  Config draft;
  Screen dashboard() const { return screen == Screen::ViewSettings ? settingsFrom : screen; }
  bool editingSettings() const { return screen == Screen::Config || screen == Screen::ViewSettings; }
  TimelineView timelineView = TimelineView::Timelines;
  std::size_t cpuBarsPage = 0;

  // Simple per-screen cursors.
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
  std::vector<ViewEntry> customViews;
  std::string cycledCustomView;
  std::string overrideViewId;
  std::optional<ViewDefinition> overrideView;
  CustomViewHistory customHistory;
  std::size_t customGpuCount = 0;
  std::vector<CpuProcessInfo> customCpuProcesses;
  std::vector<CpuProcessInfo> customRamProcesses;

  BenchmarkView benchmarks;

  bool settingsSaveFailed = false;
  std::optional<i18n::MsgId> promptNotice;

  ProcessView processes;

  // Timelines screen: latest telemetry snapshot.
  TelemetrySnapshot latest;

  // Device names for section titles (best-effort; may be empty until probed).
  std::string cpuDevice;
  std::vector<std::string> gpuDeviceNames;
  std::string ramDevice;
  std::string diskDevice;
  std::string netDevice;

  // Timelines history (oldest -> newest) for scrolling bars.
  Timeline cpuTl{240};
  Timeline cpuMaxTl{240};
  std::vector<Timeline> gpuTls;
  Timeline gpuMemUtilTl{240};
  Timeline gpuClockTl{240};
  Timeline gpuMemClockTl{240};
  Timeline gpuEncTl{240};
  Timeline gpuDecTl{240};
  Timeline ramTl{240};
  Timeline vramTl{240};
  Timeline diskTl{240};
  Timeline diskReadTl{240};
  Timeline diskWriteTl{240};
  Timeline netRxTl{240};
  Timeline netTxTl{240};
  Timeline pcieRxTl{240};
  Timeline pcieTxTl{240};

  // Debug: increments each rendered frame.
  std::uint64_t tick = 0;

  HardwareView hardware;
  // Keep the complete probe output for benchmark reports.
  std::vector<std::string> hardwareLines;
};

struct Cell {
  wchar_t ch = L' ';
  std::uint16_t style = 0;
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
