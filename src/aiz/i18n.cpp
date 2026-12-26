#include <aiz/i18n.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <string>

namespace aiz::i18n {

namespace {
std::atomic<Lang> g_lang{Lang::En};

std::string normalize(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char ch : s) {
    if (ch == '_') {
      out.push_back('-');
      continue;
    }
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

bool isZhCnTag(const std::string& tag) {
  // Be liberal: users may pass zh, zh-cn, zh-hans, zh_cn.UTF-8, etc.
  if (tag.rfind("zh", 0) != 0) return false;
  if (tag == "zh") return true;
  if (tag.rfind("zh-", 0) == 0) return true;
  return false;
}

constexpr std::wstring_view en(MsgId id) {
  switch (id) {
    case MsgId::Overview: return L"System Overview";
    case MsgId::OverviewShort: return L"Home";
    case MsgId::HardwareShort: return L"HW";
    case MsgId::BenchShort: return L"Bench";
    case MsgId::ConfigureView: return L"Configure this view";
    case MsgId::Edit: return L"Edit";
    case MsgId::Quit: return L"Quit";
    case MsgId::SettingsSampling: return L"Sampling";
    case MsgId::SettingsHistory: return L"History (samples)";
    case MsgId::SettingsIntelEuProfiling: return L"Intel EU profiling (restart)";
    case MsgId::SettingsAppearance: return L"Appearance";
    case MsgId::SettingsColorTheme: return L"Color theme";
    case MsgId::ThemeClassic: return L"Classic";
    case MsgId::ThemeColorful: return L"Colorful";
    case MsgId::SettingsLanguage: return L"Language";
    case MsgId::SettingsAuto: return L"Automatic";
    case MsgId::SettingsTemperature: return L"Temperature";
    case MsgId::SettingsInference: return L"Inference";
    case MsgId::SettingsMonitoring: return L"Monitoring";
    case MsgId::SettingsDiscover: return L"Local discovery (Linux)";
    case MsgId::SettingsLogs: return L"Read timing logs";
    case MsgId::SettingsEndpoint: return L"Server URL";
    case MsgId::SettingsLogPath: return L"Timing log path";
    case MsgId::SettingsGen: return L"Generation counter";
    case MsgId::SettingsPrompt: return L"Prompt counter";
    case MsgId::SettingsPanels: return L"Visible panels";
    case MsgId::SettingsMetrics: return L"Visible metrics";
    case MsgId::SettingsSort: return L"Sort by";
    case MsgId::SettingsRows: return L"Rows";
    case MsgId::SettingsLayout: return L"Layout";
    case MsgId::SettingsGpuColumns: return L"Max GPU columns";
    case MsgId::SettingsCoreColumns: return L"Max core columns";
    case MsgId::SettingsLlmColumns: return L"Max server columns";
    case MsgId::SettingsVideo: return L"Video engines";
    case MsgId::SettingsCompact: return L"Compact graphs";
    case MsgId::SettingsPcieOverlay: return L"PCIe on GPU usage";
    case MsgId::SettingsCharts: return L"Charts";
    case MsgId::SettingsEmpty: return L"No visible panels. Press V to configure this view.";
    case MsgId::SettingsSave: return L"S Save view";
    case MsgId::SettingsSaveApp: return L"S Save config";
    case MsgId::SettingsCancel: return L"Esc Cancel";
    case MsgId::SettingsKeysShort: return L"↑↓ Move  Space Change  D Reset";
    case MsgId::SettingsKeys: return L"↑↓ Select   Space Change   Tab Section   D Reset";
    case MsgId::SettingsSaveError: return L"Could not save config";
    case MsgId::AssistantTitle: return L"USE AI-Z WITH YOUR CODING ASSISTANT";
    case MsgId::AssistantTitleShort: return L"CODING ASSISTANT";
    case MsgId::AssistantIntro: return L"Create views, edit settings and read live telemetry.";
    case MsgId::AssistantIntroShort: return L"Customize AI-Z. Read live telemetry.";
    case MsgId::AssistantPaste: return L"Paste into Claude Code, Codex or Copilot. Add a task.";
    case MsgId::AssistantExamples: return L"Example prompts";
    case MsgId::AssistantExample: return L"Sample my training run for 30 seconds. Where’s the bottleneck?";
    case MsgId::AssistantExampleView: return L"Help me build a custom view for GPU load, VRAM and token rate.";
    case MsgId::AssistantExampleMemory: return L"Can my GPU run a 7B FP16 model?";
    case MsgId::AssistantExampleInference: return L"Why can’t AI-Z see llama.cpp?";
    case MsgId::AssistantExamplePower: return L"Is my GPU hitting a power or temperature limit?";
    case MsgId::CopyPrompt: return L"P Copy AI prompt";
    case MsgId::CopyPromptShort: return L"P Copy";
    case MsgId::PromptCopied: return L"Prompt copied";
    case MsgId::PromptCopiedShort: return L"Copied";
    case MsgId::PromptSent: return L"Sent to terminal. If paste fails, run ai-z --agent prompt";
    case MsgId::PromptUnavailable: return L"Clipboard unavailable. Run ai-z --agent prompt";
    case MsgId::SettingsReturn: return L"Esc Back";
    case MsgId::SettingsScroll: return L"↑↓ PgUp/PgDn Scroll";
    case MsgId::SettingsSources: return L"Connected sources";

    case MsgId::FooterViewTimelines: return L"Timelines";
    case MsgId::FooterViewBars: return L"H. Bars";
    case MsgId::FooterViewCustom: return L"Custom";
    case MsgId::CycleViews: return L"Cycle views";
    case MsgId::CycleShort: return L"Cycle";
    case MsgId::CustomConfigTitle: return L"Custom views";
    case MsgId::SettingsDefaultView: return L"Default custom view";
    case MsgId::CustomMenu: return L"Menu";
    case MsgId::CustomPickerHintShort: return L"Enter Open  4 Preview  I Import  Esc Back";
    case MsgId::CustomAssistantIntro: return L"Build a dashboard for your workload.";
    case MsgId::CustomAssistantPaste: return L"Paste into Codex, Claude Code or Copilot. Describe the view you want.";
    case MsgId::CustomExamplePcie: return L"Chart PCIe RX and TX below GPU usage.";
    case MsgId::CustomExampleCompact: return L"Fit CPU, RAM and disk activity in an 80×24 terminal.";
    case MsgId::CustomExampleProcesses: return L"Show token rate above the four busiest GPU processes.";
    case MsgId::CustomExamplePower: return L"Give each GPU a column with power, temperature and clock speed.";
    case MsgId::CustomViewColumn: return L"View";
    case MsgId::CustomSourceColumn: return L"Source";
    case MsgId::CustomBundled: return L"Bundled";
    case MsgId::CustomUser: return L"User";
    case MsgId::CustomPickerHint: return L"↑↓ Select   Enter Open   4 Preview   I Import   R Refresh   Esc Back";
    case MsgId::CustomPreviewTitle: return L"Preview";
    case MsgId::CustomPreviewHint: return L"\u2190/\u2192/5 Browse  Enter Select  Esc Back  PgUp/PgDn Scroll";
    case MsgId::CustomImportTitle: return L"Import View: HTTPS URL or local JSON path";
    case MsgId::CustomImportHint: return L"Paste a direct JSON URL or file path  |  Enter: Import  Esc: Cancel";
    case MsgId::CustomImportPending: return L"Importing view...";
    case MsgId::CustomImportDone: return L"Imported. Enter to open, 4 to preview.";
    case MsgId::CustomConfigHint: return L"4 Choose view   I Import";
    case MsgId::CustomScrollHint: return L"PgUp/PgDn Scroll";
    case MsgId::DmonColumns: return L"Columns";
    case MsgId::DmonHistory: return L"History";
    case MsgId::DmonLive: return L"LIVE";
    case MsgId::DmonPowerTemp: return L"Power and temperature";
    case MsgId::DmonUtil: return L"Utilization";
    case MsgId::DmonClocks: return L"Clocks";
    case MsgId::DmonVram: return L"VRAM";
    case MsgId::DmonTraffic: return L"PCIe traffic";
    case MsgId::DmonEcc: return L"ECC errors";
    case MsgId::DmonThrottle: return L"Throttling";
    case MsgId::DmonFan: return L"Fan speed";
    case MsgId::DmonBoard: return L"Power and energy";
    case MsgId::DmonLimits: return L"Time under limits";
    case MsgId::DmonLink: return L"PCIe link and BAR1";
    case MsgId::DmonMedia: return L"Media engines";
    case MsgId::DmonExtra: return L"Board and link sensors";
    case MsgId::CustomFallback: return L"Default view unavailable. Choose another view.";
    case MsgId::CustomNoViews: return L"No valid custom views";
    case MsgId::CustomNoGpus: return L"No GPUs detected";
    case MsgId::CustomUnavailable: return L"N/A";
    case MsgId::CustomProcessName: return L"Process";
    case MsgId::CustomNoGpuProcesses: return L"No GPU processes reported";

    case MsgId::ScreenHelpTitle: return L"Help";
    case MsgId::ScreenConfigTitle: return L"Config";
    case MsgId::ScreenHardwareTitle: return L"Hardware";
    case MsgId::ScreenBenchmarksTitle: return L"Benchmarks";
    case MsgId::ScreenProcessesTitle: return L"Processes";
    case MsgId::ProcGpuOnly: return L"GPU only";
    case MsgId::ProcSearch: return L"Search";
    case MsgId::ProcDevice: return L"Device";
    case MsgId::ProcName: return L"Name";
    case MsgId::ProcAll: return L"All";
    case MsgId::ProcPaused: return L"PAUSED";
    case MsgId::ProcResume: return L"Resume";
    case MsgId::ProcPause: return L"Pause";
    case MsgId::ProcPin: return L"Pin";
    case MsgId::ProcUnpin: return L"Unpin";
    case MsgId::ProcEmpty: return L"No GPU processes reported. Press G to show all.";
    case MsgId::ProcNoData: return L"No process data available.";
    case MsgId::ProcWaiting: return L"Reading processes…";
    case MsgId::ProcNoMatch: return L"No matches. Esc clears search.";
    case MsgId::ProcSearchKeys: return L"Enter Apply   Esc Clear   Ctrl+U Reset text";
    case MsgId::ProcCommand: return L"Command";
    case MsgId::ProcContext: return L"Context";
    case MsgId::ProcLast: return L"Last";
    case MsgId::ProcClear: return L"Clear";
    case MsgId::ProcScroll: return L"Scroll details";
    case MsgId::ProcCount: return L"processes";
    case MsgId::ProcSingle: return L"process";

    case MsgId::ConfigGpuTemp: return L"GPU temperature";
    case MsgId::ConfigGpuPower: return L"GPU power";
    case MsgId::MonActivity: return L"Activity";
    case MsgId::MonSaved: return L"Saved";
    case MsgId::MonInference: return L"Inference";
    case MsgId::MonTraining: return L"Training";
    case MsgId::MonThermal: return L"Thermal";
    case MsgId::MonCompact: return L"Compact";
    case MsgId::MonBusiest: return L"Busiest";
    case MsgId::MonAllCpus: return L"All cores";
    case MsgId::MonPreset: return L"T Presets";
    case MsgId::MonMaxColumn: return L"Max/column";
    case MsgId::MonAvgColumn: return L"Avg/column";
    case MsgId::MonScale: return L"Scale";
    case MsgId::MonKeys: return L"Space Pause   [ ] Zoom   0 Reset";
    case MsgId::MonFrozenKeys: return L"Space Resume   ←→ Inspect   [ ] Zoom";
    case MsgId::MonScroll: return L"↑↓ Scroll";
    case MsgId::MonDevices: return L"↑↓ Device";
    case MsgId::MonCpus: return L"PgUp/PgDn Cores";
    case MsgId::MonNoServer: return L"No server detected";
    case MsgId::LlmGeneration: return L"Generation";
    case MsgId::LlmPrefill: return L"Prefill";
    case MsgId::LlmPeak: return L"Peak";
    case MsgId::LlmActive: return L"Active";
    case MsgId::LlmQueued: return L"Queued";
    case MsgId::LlmCache: return L"KV cache";
    case MsgId::LlmPrefix: return L"Prefix hits";
    case MsgId::LlmDraft: return L"Draft accepted";
    case MsgId::LlmKvTokens: return L"KV capacity";
    case MsgId::LlmKvMemory: return L"KV max / GPU";
    case MsgId::LlmLimit: return L"Context limit";
    case MsgId::LlmMeans: return L"Latency · server mean";
    case MsgId::LlmFirst: return L"First token";
    case MsgId::LlmToken: return L"Inter-token";
    case MsgId::LlmWait: return L"Queue wait";
    case MsgId::LlmRequest: return L"End to end";
    case MsgId::LlmTotals: return L"Server totals";
    case MsgId::LlmFinished: return L"Requests";
    case MsgId::LlmPreemptions: return L"Preemptions";
    case MsgId::LlmInput: return L"Input tokens";
    case MsgId::LlmOutput: return L"Output tokens";
    case MsgId::LlmLocal: return L"Local GPU";
    case MsgId::LlmServers: return L"Server";
    case MsgId::LlmSources: return L"Sources";
    case MsgId::LlmDisabled: return L"Inference monitoring is off";
    case MsgId::LlmSetup: return L"Press V to configure discovery or a server URL.";
    case MsgId::LlmSupported: return L"Radiance, vLLM, llama.cpp and Ollama";
    case MsgId::LlmOffline: return L"Metrics unavailable";
    case MsgId::LlmModelOnly: return L"This source reports loaded models only.";
    case MsgId::LlmLogAvg: return L"Log average";
    case MsgId::LlmTokens: return L"tokens";
    case MsgId::LlmHistory: return L"History";
    case MsgId::LlmDecode: return L"Last generation";
    case MsgId::LlmLastPrompt: return L"Last prefill";
    case MsgId::TimelinesTitle: return L"Timelines";
    case MsgId::TimelinesNoneEnabled: return L"No metrics enabled. Press V to configure this view.";
    case MsgId::CpuMetersUnavailable: return L"Per-CPU usage unavailable";

    case MsgId::ConfigTitle: return L"Config";

    case MsgId::ConfigToggleCpuUsage: return L"CPU usage";
    case MsgId::ConfigToggleCpuHotCoreUsage: return L"CPU hot core usage";
    case MsgId::ConfigToggleGpuUsage: return L"GPU usage";
    case MsgId::ConfigToggleGpuMemCtrl: return L"GPU mem ctrl";
    case MsgId::ConfigToggleGpuClock: return L"GPU MHz";
    case MsgId::ConfigToggleGpuMemClock: return L"Mem MHz";
    case MsgId::ConfigToggleGpuEnc: return L"GPU encoder";
    case MsgId::ConfigToggleGpuDec: return L"GPU decoder";
    case MsgId::ConfigToggleDiskRead: return L"Disk Read";
    case MsgId::ConfigToggleDiskWrite: return L"Disk Write";
    case MsgId::ConfigToggleNetRx: return L"Net RX";
    case MsgId::ConfigToggleNetTx: return L"Net TX";
    case MsgId::ConfigTogglePcieRx: return L"PCIe RX";
    case MsgId::ConfigTogglePcieTx: return L"PCIe TX";
    case MsgId::ConfigToggleRamUsage: return L"RAM usage";
    case MsgId::ConfigToggleVramUsage: return L"VRAM usage";

    case MsgId::ConfigToggleOn: return L"ON";
    case MsgId::ConfigToggleOff: return L"OFF";
    case MsgId::ConfigTogglePeakValues: return L"Show peak values";
    case MsgId::ConfigReadonlyPeakWindow: return L"Peak window";
    case MsgId::ConfigReadonlySamplingRate: return L"Sampling rate";
    case MsgId::ConfigReadonlyMetricNameColor: return L"Metric name color";
    case MsgId::ConfigReadonlyGraphStyle: return L"Graph style";

    case MsgId::HwRefresh: return L"Refresh";
    case MsgId::HwRefreshing: return L"Refreshing...";
    case MsgId::HwScroll: return L"Scroll";
    case MsgId::HwSystem: return L"System";
    case MsgId::HwDevices: return L"Storage & network";
    case MsgId::HwDisk: return L"Disk";
    case MsgId::HwNetwork: return L"Network";
    case MsgId::HwGpuDriver: return L"GPU driver";
    case MsgId::HwCuda: return L"CUDA support";
    case MsgId::HwKernel: return L"Kernel";
    case MsgId::HwCores: return L"Physical cores";
    case MsgId::HwThreads: return L"Threads";
    case MsgId::HwCache: return L"cache";
    case MsgId::HwVulkanLoader: return L"Vulkan loader";
    case MsgId::HwOpenClPlatform: return L"OpenCL platform";
    case MsgId::HwOpenClBuild: return L"OpenCL build";
    case MsgId::HwInstructions: return L"Instructions";
    case MsgId::HwRamSpeed: return L"RAM speed";
    case MsgId::HwChannels: return L"RAM channels";
    case MsgId::HwBandwidth: return L"Peak bandwidth";
    case MsgId::HwEstimate: return L"(est.)";
    case MsgId::HwPower: return L"Max power limit";
    case MsgId::HwCompute: return L"Compute cap.";
    case MsgId::HwLink: return L"PCIe link";
    case MsgId::HwShared: return L"Shared memory";
    case MsgId::HwGpuClock: return L"Max GPU clock";
    case MsgId::HwMemClock: return L"Max mem clock";
    case MsgId::HwDataRate: return L"Max data rate";
    case MsgId::HwTransfer: return L"Max transfer";
    case MsgId::HwCudaCores: return L"CUDA cores";
    case MsgId::HwDriver: return L"Driver";
    case MsgId::HwPci: return L"PCI address";
    case MsgId::HwPeak: return L"Peak compute";
    case MsgId::HwArch: return L"Architecture";
    case MsgId::HwComputeUnits: return L"Compute units";
    case MsgId::HwMemoryType: return L"Memory type";
    case MsgId::HwMemoryVendor: return L"Memory vendor";
    case MsgId::HwDeviceId: return L"Device ID";
    case MsgId::HwBus: return L"Memory bus";
    case MsgId::HwPowerLimit: return L"Power limit";
    case MsgId::HwPowerRange: return L"Power range";
    case MsgId::HwMaxLink: return L"Max PCIe link";
    case MsgId::HwMax: return L"max";
    case MsgId::HwSms: return L"SM count";
    case MsgId::HwTensorCores: return L"Tensor cores";
    case MsgId::HwRtCores: return L"RT cores";
    case MsgId::HwAv1Both: return L"Encode + decode";
    case MsgId::HwAv1Decode: return L"Decode only";
    case MsgId::HwUnsupported: return L"Unsupported";
    case MsgId::HwAi: return L"AI capabilities";
    case MsgId::HwNative: return L"Native tensor";
    case MsgId::HwEmulated: return L"Emulated tests";

    case MsgId::BenchRunAll: return L"Run all";
    case MsgId::BenchExport: return L"Export HTML";
    case MsgId::BenchDetails: return L"Details";
    case MsgId::BenchSummary: return L"Summary";
    case MsgId::BenchUnavailable: return L"unavailable";
    case MsgId::BenchEmpty: return L"No available tests. Press D for details.";
    case MsgId::BenchComplete: return L"Complete";
    case MsgId::BenchStopped: return L"Stopped";
    case MsgId::BenchStopping: return L"Stopping after this test";
    case MsgId::BenchRunning: return L"Running";
    case MsgId::BenchDetecting: return L"Detecting hardware for benchmarks...";
    case MsgId::BenchFailed: return L"Failed";
    case MsgId::BenchSaved: return L"Saved";
    case MsgId::BenchExportError: return L"Could not save report";
    case MsgId::BenchNoResults: return L"Run a test before exporting.";
    case MsgId::BenchNotRun: return L"Not run";
    case MsgId::BenchSelect: return L"Select";
    case MsgId::BenchRun: return L"Run";
    case MsgId::BenchFold: return L"Collapse";
    case MsgId::BenchExpand: return L"Expand";
    case MsgId::BenchStop: return L"Stop";
    case MsgId::BenchBack: return L"Back";
    case MsgId::BenchMetric: return L"Test";
    case MsgId::BenchUnit: return L"Unit";
    case MsgId::BenchMatMul: return L"Matrix multiply";
    case MsgId::BenchMemory: return L"Memory bandwidth";
    case MsgId::BenchHidden: return L"hidden";
    case MsgId::BenchEmulated: return L"emulated";
    case MsgId::BenchBoth: return L"RX and TX run together";
  }
  return L"";
}

constexpr std::wstring_view zhCN(MsgId id) {
  switch (id) {
    case MsgId::Overview: return L"系统概览";
    case MsgId::OverviewShort: return L"概览";
    case MsgId::HardwareShort: return L"硬件";
    case MsgId::BenchShort: return L"基准";
    case MsgId::ConfigureView: return L"配置当前视图";
    case MsgId::Edit: return L"编辑";
    case MsgId::Quit: return L"退出";
    case MsgId::SettingsSampling: return L"采样";
    case MsgId::SettingsHistory: return L"历史采样数";
    case MsgId::SettingsIntelEuProfiling: return L"Intel EU 性能分析（重启生效）";
    case MsgId::SettingsAppearance: return L"外观";
    case MsgId::SettingsColorTheme: return L"配色主题";
    case MsgId::ThemeClassic: return L"经典";
    case MsgId::ThemeColorful: return L"多彩";
    case MsgId::SettingsLanguage: return L"语言";
    case MsgId::SettingsAuto: return L"自动";
    case MsgId::SettingsTemperature: return L"温度";
    case MsgId::SettingsInference: return L"推理";
    case MsgId::SettingsMonitoring: return L"监测";
    case MsgId::SettingsDiscover: return L"本地发现 (Linux)";
    case MsgId::SettingsLogs: return L"读取计时日志";
    case MsgId::SettingsEndpoint: return L"服务器 URL";
    case MsgId::SettingsLogPath: return L"日志路径";
    case MsgId::SettingsGen: return L"生成计数器";
    case MsgId::SettingsPrompt: return L"提示词计数器";
    case MsgId::SettingsPanels: return L"显示面板";
    case MsgId::SettingsMetrics: return L"显示指标";
    case MsgId::SettingsSort: return L"排序";
    case MsgId::SettingsRows: return L"行数";
    case MsgId::SettingsLayout: return L"布局";
    case MsgId::SettingsGpuColumns: return L"GPU 最大列数";
    case MsgId::SettingsCoreColumns: return L"CPU 核心最大列数";
    case MsgId::SettingsLlmColumns: return L"服务器最大列数";
    case MsgId::SettingsVideo: return L"视频引擎";
    case MsgId::SettingsCompact: return L"紧凑图表";
    case MsgId::SettingsPcieOverlay: return L"在 GPU 使用率上叠加 PCIe";
    case MsgId::SettingsCharts: return L"图表";
    case MsgId::SettingsEmpty: return L"无可见面板，按 V 配置当前视图。";
    case MsgId::SettingsSave: return L"S 保存视图";
    case MsgId::SettingsSaveApp: return L"S 保存配置";
    case MsgId::SettingsCancel: return L"Esc 取消";
    case MsgId::SettingsKeysShort: return L"↑↓ 选择  空格 更改  D 重置";
    case MsgId::SettingsKeys: return L"↑↓ 选择   空格 更改   Tab 分组   D 重置";
    case MsgId::SettingsSaveError: return L"无法保存配置";
    case MsgId::AssistantTitle: return L"用 AI 编程助手定制 AI-Z";
    case MsgId::AssistantTitleShort: return L"AI 编程助手";
    case MsgId::AssistantIntro: return L"创建自定义视图、调整设置并查看实时监控数据。";
    case MsgId::AssistantIntroShort: return L"定制 AI-Z，查看实时数据。";
    case MsgId::AssistantPaste: return L"粘贴到 Claude Code、Codex 或 Copilot，然后补充任务。";
    case MsgId::AssistantExamples: return L"提示词示例";
    case MsgId::AssistantExample: return L"采样 30 秒，找出训练性能瓶颈。";
    case MsgId::AssistantExampleView: return L"帮我配置自定义视图，显示 GPU 负载、显存占用和词元生成速度。";
    case MsgId::AssistantExampleMemory: return L"我的显卡能运行 7B FP16 模型吗？";
    case MsgId::AssistantExampleInference: return L"为什么 AI-Z 检测不到 llama.cpp？";
    case MsgId::AssistantExamplePower: return L"GPU 是否达到功耗或温度上限？";
    case MsgId::CopyPrompt: return L"P 复制 AI 提示词";
    case MsgId::CopyPromptShort: return L"P 复制";
    case MsgId::PromptCopied: return L"提示词已复制";
    case MsgId::PromptCopiedShort: return L"已复制";
    case MsgId::PromptSent: return L"已发送到终端。如无法粘贴，请运行 ai-z --agent prompt";
    case MsgId::PromptUnavailable: return L"剪贴板不可用，请运行 ai-z --agent prompt";
    case MsgId::SettingsReturn: return L"Esc 返回";
    case MsgId::SettingsScroll: return L"↑↓ PgUp/PgDn 滚动";
    case MsgId::SettingsSources: return L"已连接的数据源";

    case MsgId::FooterViewTimelines: return L"时间线";
    case MsgId::FooterViewBars: return L"柱状";
    case MsgId::FooterViewCustom: return L"自定义";
    case MsgId::CycleViews: return L"轮换视图";
    case MsgId::CycleShort: return L"轮换";
    case MsgId::CustomConfigTitle: return L"自定义视图";
    case MsgId::SettingsDefaultView: return L"默认自定义视图";
    case MsgId::CustomMenu: return L"菜单";
    case MsgId::CustomPickerHintShort: return L"回车 打开  4 预览  I 导入  Esc 返回";
    case MsgId::CustomAssistantIntro: return L"为你的工作负载创建专属仪表盘。";
    case MsgId::CustomAssistantPaste: return L"粘贴到 Codex、Claude Code 或 Copilot，然后描述需要的视图。";
    case MsgId::CustomExamplePcie: return L"在 GPU 使用率下面显示 PCIe 接收和发送速率图。";
    case MsgId::CustomExampleCompact: return L"在 80×24 的终端中显示 CPU、内存和磁盘活动。";
    case MsgId::CustomExampleProcesses: return L"在词元生成速度下方列出 GPU 使用率最高的四个进程。";
    case MsgId::CustomExamplePower: return L"每块 GPU 各占一列，显示功耗、温度和时钟频率。";
    case MsgId::CustomViewColumn: return L"视图";
    case MsgId::CustomSourceColumn: return L"来源";
    case MsgId::CustomBundled: return L"内置";
    case MsgId::CustomUser: return L"用户";
    case MsgId::CustomPickerHint: return L"↑↓ 选择   回车 打开   4 预览   I 导入   R 刷新   Esc 返回";
    case MsgId::CustomPreviewTitle: return L"预览";
    case MsgId::CustomPreviewHint: return L"\u2190/\u2192/5 浏览  回车 选择  Esc 返回  PgUp/PgDn 滚动";
    case MsgId::CustomImportTitle: return L"导入视图：HTTPS URL 或本地 JSON 路径";
    case MsgId::CustomImportHint: return L"粘贴 JSON 链接或文件路径  |  回车: 导入  Esc: 取消";
    case MsgId::CustomImportPending: return L"正在导入视图...";
    case MsgId::CustomImportDone: return L"已导入。回车打开，按 4 预览。";
    case MsgId::CustomConfigHint: return L"4 选择视图   I 导入";
    case MsgId::CustomScrollHint: return L"PgUp/PgDn 滚动";
    case MsgId::DmonColumns: return L"列";
    case MsgId::DmonHistory: return L"历史";
    case MsgId::DmonLive: return L"实时";
    case MsgId::DmonPowerTemp: return L"功耗和温度";
    case MsgId::DmonUtil: return L"利用率";
    case MsgId::DmonClocks: return L"时钟频率";
    case MsgId::DmonVram: return L"显存";
    case MsgId::DmonTraffic: return L"PCIe 流量";
    case MsgId::DmonEcc: return L"ECC 错误";
    case MsgId::DmonThrottle: return L"降频状态";
    case MsgId::DmonFan: return L"风扇转速";
    case MsgId::DmonBoard: return L"功率和能耗";
    case MsgId::DmonLimits: return L"受限时长";
    case MsgId::DmonLink: return L"PCIe 链路和 BAR1";
    case MsgId::DmonMedia: return L"媒体引擎";
    case MsgId::DmonExtra: return L"板卡和链路传感器";
    case MsgId::CustomFallback: return L"默认视图不可用，请选择其他视图。";
    case MsgId::CustomNoViews: return L"没有有效的自定义视图";
    case MsgId::CustomNoGpus: return L"未检测到 GPU";
    case MsgId::CustomUnavailable: return L"不可用";
    case MsgId::CustomProcessName: return L"进程";
    case MsgId::CustomNoGpuProcesses: return L"没有可用的 GPU 进程数据";

    case MsgId::ScreenHelpTitle: return L"帮助";
    case MsgId::ScreenConfigTitle: return L"配置";
    case MsgId::ScreenHardwareTitle: return L"硬件";
    case MsgId::ScreenBenchmarksTitle: return L"基准测试";
    case MsgId::ScreenProcessesTitle: return L"进程";
    case MsgId::ProcGpuOnly: return L"仅 GPU";
    case MsgId::ProcSearch: return L"搜索";
    case MsgId::ProcDevice: return L"设备";
    case MsgId::ProcName: return L"名称";
    case MsgId::ProcAll: return L"全部";
    case MsgId::ProcPaused: return L"已暂停";
    case MsgId::ProcResume: return L"继续";
    case MsgId::ProcPause: return L"暂停";
    case MsgId::ProcPin: return L"置顶";
    case MsgId::ProcUnpin: return L"取消置顶";
    case MsgId::ProcEmpty: return L"没有可用的 GPU 进程数据。按 G 显示全部。";
    case MsgId::ProcNoData: return L"没有可用的进程数据。";
    case MsgId::ProcWaiting: return L"正在读取进程…";
    case MsgId::ProcNoMatch: return L"无匹配结果。按 Esc 清除搜索。";
    case MsgId::ProcSearchKeys: return L"Enter 应用   Esc 清除   Ctrl+U 重置输入";
    case MsgId::ProcCommand: return L"命令";
    case MsgId::ProcContext: return L"上下文";
    case MsgId::ProcLast: return L"上次";
    case MsgId::ProcClear: return L"清除";
    case MsgId::ProcScroll: return L"滚动详情";
    case MsgId::ProcCount: return L"个进程";
    case MsgId::ProcSingle: return L"个进程";

    case MsgId::ConfigGpuTemp: return L"GPU 温度";
    case MsgId::ConfigGpuPower: return L"GPU 功耗";
    case MsgId::MonActivity: return L"活动";
    case MsgId::MonSaved: return L"已保存";
    case MsgId::MonInference: return L"推理";
    case MsgId::MonTraining: return L"训练";
    case MsgId::MonThermal: return L"温度";
    case MsgId::MonCompact: return L"紧凑";
    case MsgId::MonBusiest: return L"最忙";
    case MsgId::MonAllCpus: return L"所有核心";
    case MsgId::MonPreset: return L"T 预设";
    case MsgId::MonMaxColumn: return L"每列最大值";
    case MsgId::MonAvgColumn: return L"每列平均值";
    case MsgId::MonScale: return L"量程";
    case MsgId::MonKeys: return L"空格 暂停   [ ] 缩放   0 重置";
    case MsgId::MonFrozenKeys: return L"空格 继续   ←→ 查看   [ ] 缩放";
    case MsgId::MonScroll: return L"↑↓ 滚动";
    case MsgId::MonDevices: return L"↑↓ 设备";
    case MsgId::MonCpus: return L"PgUp/PgDn 核心";
    case MsgId::MonNoServer: return L"未检测到服务器";
    case MsgId::LlmGeneration: return L"生成";
    case MsgId::LlmPrefill: return L"预填充";
    case MsgId::LlmPeak: return L"峰值";
    case MsgId::LlmActive: return L"运行中";
    case MsgId::LlmQueued: return L"排队";
    case MsgId::LlmCache: return L"KV 缓存";
    case MsgId::LlmPrefix: return L"前缀命中率";
    case MsgId::LlmDraft: return L"草稿接受率";
    case MsgId::LlmKvTokens: return L"KV 容量";
    case MsgId::LlmKvMemory: return L"每卡 KV 上限";
    case MsgId::LlmLimit: return L"上下文上限";
    case MsgId::LlmMeans: return L"延迟 · 服务平均值";
    case MsgId::LlmFirst: return L"首个词元";
    case MsgId::LlmToken: return L"词元间隔";
    case MsgId::LlmWait: return L"排队等待";
    case MsgId::LlmRequest: return L"端到端";
    case MsgId::LlmTotals: return L"服务累计";
    case MsgId::LlmFinished: return L"请求数";
    case MsgId::LlmPreemptions: return L"抢占次数";
    case MsgId::LlmInput: return L"输入词元";
    case MsgId::LlmOutput: return L"输出词元";
    case MsgId::LlmLocal: return L"本机 GPU";
    case MsgId::LlmServers: return L"服务";
    case MsgId::LlmSources: return L"数据源";
    case MsgId::LlmDisabled: return L"推理监测已关闭";
    case MsgId::LlmSetup: return L"按 V 配置自动发现或服务地址。";
    case MsgId::LlmSupported: return L"支持 Radiance、vLLM、llama.cpp 和 Ollama";
    case MsgId::LlmOffline: return L"无法获取指标";
    case MsgId::LlmModelOnly: return L"此数据源仅报告已加载的模型。";
    case MsgId::LlmLogAvg: return L"日志平均值";
    case MsgId::LlmTokens: return L"词元";
    case MsgId::LlmHistory: return L"历史";
    case MsgId::LlmDecode: return L"上次生成";
    case MsgId::LlmLastPrompt: return L"上次预填充";
    case MsgId::TimelinesTitle: return L"时间线";
    case MsgId::TimelinesNoneEnabled: return L"没有启用指标，按 V 配置当前视图。";
    case MsgId::CpuMetersUnavailable: return L"每个逻辑处理器的使用率不可用";

    case MsgId::ConfigTitle: return L"配置";

    case MsgId::ConfigToggleCpuUsage: return L"CPU 使用率";
    case MsgId::ConfigToggleCpuHotCoreUsage: return L"CPU 最热核心使用率";
    case MsgId::ConfigToggleGpuUsage: return L"GPU 使用率";
    case MsgId::ConfigToggleGpuMemCtrl: return L"GPU 显存控制";
    case MsgId::ConfigToggleGpuClock: return L"GPU 频率";
    case MsgId::ConfigToggleGpuMemClock: return L"显存频率";
    case MsgId::ConfigToggleGpuEnc: return L"GPU 编码";
    case MsgId::ConfigToggleGpuDec: return L"GPU 解码";
    case MsgId::ConfigToggleDiskRead: return L"磁盘读取";
    case MsgId::ConfigToggleDiskWrite: return L"磁盘写入";
    case MsgId::ConfigToggleNetRx: return L"网络接收";
    case MsgId::ConfigToggleNetTx: return L"网络发送";
    case MsgId::ConfigTogglePcieRx: return L"PCIe 接收";
    case MsgId::ConfigTogglePcieTx: return L"PCIe 发送";
    case MsgId::ConfigToggleRamUsage: return L"内存使用率";
    case MsgId::ConfigToggleVramUsage: return L"显存使用率";

    case MsgId::ConfigToggleOn: return L"开";
    case MsgId::ConfigToggleOff: return L"关";
    case MsgId::ConfigTogglePeakValues: return L"显示峰值";
    case MsgId::ConfigReadonlyPeakWindow: return L"峰值窗口";
    case MsgId::ConfigReadonlySamplingRate: return L"采样间隔";
    case MsgId::ConfigReadonlyMetricNameColor: return L"指标名称颜色";
    case MsgId::ConfigReadonlyGraphStyle: return L"图表样式";

    case MsgId::HwRefresh: return L"刷新";
    case MsgId::HwRefreshing: return L"刷新中...";
    case MsgId::HwScroll: return L"滚动";
    case MsgId::HwSystem: return L"系统";
    case MsgId::HwDevices: return L"存储和网络";
    case MsgId::HwDisk: return L"磁盘";
    case MsgId::HwNetwork: return L"网络";
    case MsgId::HwGpuDriver: return L"GPU 驱动";
    case MsgId::HwCuda: return L"CUDA 支持";
    case MsgId::HwKernel: return L"内核";
    case MsgId::HwCores: return L"物理核心";
    case MsgId::HwThreads: return L"逻辑线程";
    case MsgId::HwCache: return L"缓存";
    case MsgId::HwVulkanLoader: return L"Vulkan 加载器";
    case MsgId::HwOpenClPlatform: return L"OpenCL 平台";
    case MsgId::HwOpenClBuild: return L"OpenCL 版本";
    case MsgId::HwInstructions: return L"指令集";
    case MsgId::HwRamSpeed: return L"内存速率";
    case MsgId::HwChannels: return L"内存通道";
    case MsgId::HwBandwidth: return L"峰值带宽";
    case MsgId::HwEstimate: return L"（估算）";
    case MsgId::HwPower: return L"最大功率限制";
    case MsgId::HwCompute: return L"计算能力";
    case MsgId::HwLink: return L"PCIe 链路";
    case MsgId::HwShared: return L"共享内存";
    case MsgId::HwGpuClock: return L"最高核心频率";
    case MsgId::HwMemClock: return L"最高显存频率";
    case MsgId::HwDataRate: return L"最高数据速率";
    case MsgId::HwTransfer: return L"最高传输速率";
    case MsgId::HwCudaCores: return L"CUDA 核心";
    case MsgId::HwDriver: return L"驱动";
    case MsgId::HwPci: return L"PCI 地址";
    case MsgId::HwPeak: return L"峰值算力";
    case MsgId::HwArch: return L"架构";
    case MsgId::HwComputeUnits: return L"计算单元";
    case MsgId::HwMemoryType: return L"显存类型";
    case MsgId::HwMemoryVendor: return L"显存厂商";
    case MsgId::HwDeviceId: return L"设备 ID";
    case MsgId::HwBus: return L"显存位宽";
    case MsgId::HwPowerLimit: return L"功率限制";
    case MsgId::HwPowerRange: return L"功率范围";
    case MsgId::HwMaxLink: return L"最高 PCIe 链路";
    case MsgId::HwMax: return L"最高";
    case MsgId::HwSms: return L"SM 数量";
    case MsgId::HwTensorCores: return L"张量核心";
    case MsgId::HwRtCores: return L"光追核心";
    case MsgId::HwAv1Both: return L"编码和解码";
    case MsgId::HwAv1Decode: return L"仅解码";
    case MsgId::HwUnsupported: return L"不支持";
    case MsgId::HwAi: return L"AI 能力";
    case MsgId::HwNative: return L"原生张量输入";
    case MsgId::HwEmulated: return L"模拟测试";

    case MsgId::BenchRunAll: return L"运行全部";
    case MsgId::BenchExport: return L"导出 HTML";
    case MsgId::BenchDetails: return L"详情";
    case MsgId::BenchSummary: return L"概览";
    case MsgId::BenchUnavailable: return L"不可用";
    case MsgId::BenchEmpty: return L"无可用测试。按 D 查看详情。";
    case MsgId::BenchComplete: return L"已完成";
    case MsgId::BenchStopped: return L"已停止";
    case MsgId::BenchStopping: return L"当前测试结束后停止";
    case MsgId::BenchRunning: return L"运行中";
    case MsgId::BenchDetecting: return L"正在检测基准测试所需的硬件...";
    case MsgId::BenchFailed: return L"失败";
    case MsgId::BenchSaved: return L"已保存";
    case MsgId::BenchExportError: return L"无法保存报告";
    case MsgId::BenchNoResults: return L"请先运行测试再导出。";
    case MsgId::BenchNotRun: return L"未运行";
    case MsgId::BenchSelect: return L"选择";
    case MsgId::BenchRun: return L"运行";
    case MsgId::BenchFold: return L"收起";
    case MsgId::BenchExpand: return L"展开";
    case MsgId::BenchStop: return L"停止";
    case MsgId::BenchBack: return L"返回";
    case MsgId::BenchMetric: return L"测试";
    case MsgId::BenchUnit: return L"单位";
    case MsgId::BenchMatMul: return L"矩阵乘法";
    case MsgId::BenchMemory: return L"内存带宽";
    case MsgId::BenchHidden: return L"已隐藏";
    case MsgId::BenchEmulated: return L"模拟";
    case MsgId::BenchBoth: return L"同时测试接收和发送";
  }
  return L"";
}

}  // namespace

std::string systemLanguageTag() {
  if (const char* lc = std::getenv("LC_ALL"); lc && *lc) return lc;
  if (const char* lang = std::getenv("LANG"); lang && *lang) return lang;
  return "en";
}

void setLanguageTag(std::string_view langTag) {
  const std::string tag = normalize(langTag);
  if (isZhCnTag(tag)) {
    g_lang.store(Lang::ZhCN);
  } else {
    g_lang.store(Lang::En);
  }
}

Lang language() {
  return g_lang.load();
}

std::wstring_view tr(MsgId id) {
  if (language() == Lang::ZhCN) {
    const auto s = zhCN(id);
    if (!s.empty()) return s;
  }
  return en(id);
}

}  // namespace aiz::i18n
