#include "dashboard_model.h"
#include "tui_widgets.h"
#include "../config/color_themes.h"
#include "../dmon_columns.h"

#include <aiz/i18n.h>

#include <algorithm>
#include <array>
#include <functional>
#include <utility>

namespace aiz {
using namespace dashboard;
namespace {

using i18n::MsgId;
using i18n::tr;

std::wstring label(MsgId id) { return std::wstring(tr(id)); }

std::wstring toggle(bool on) {
  return (on ? L"[x] " : L"[ ] ") + label(on ? MsgId::ConfigToggleOn : MsgId::ConfigToggleOff);
}

template<typename T>
T cycle(T value, int direction, std::initializer_list<T> choices) {
  auto pos = std::find(choices.begin(), choices.end(), value);
  if (direction < 0) return *(pos == choices.begin() ? choices.end() - 1 : pos - 1);
  return pos == choices.end() || ++pos == choices.end() ? *choices.begin() : *pos;
}

void inferenceRows(Rows& rows, const Config& cfg) {
  const auto inference = label(MsgId::SettingsInference);
  const auto add = [&](MsgId id, bool InferenceConfig::*field) {
    rows.push_back({inference, label(id), toggle(cfg.inference.*field),
      [field](Config& c, int) { c.inference.*field = !(c.inference.*field); }});
  };
  add(MsgId::SettingsMonitoring, &InferenceConfig::enabled);
  add(MsgId::SettingsDiscover, &InferenceConfig::discover);
  add(MsgId::SettingsLogs, &InferenceConfig::logs);
  const auto text = [&](MsgId id, const std::string& value, int field) {
    rows.push_back({inference, label(id), value.empty() ? L"—" : wideText(value), {}, field});
  };
  text(MsgId::SettingsEndpoint, cfg.inference.endpoint, 3);
  text(MsgId::SettingsLogPath, cfg.inference.logFile, 4);
  text(MsgId::SettingsGen, cfg.inference.generationCounter, 5);
  text(MsgId::SettingsPrompt, cfg.inference.promptCounter, 6);
}

void appRows(Rows& rows, const Config& cfg, const TuiState& state) {
  const auto sample = label(MsgId::SettingsSampling);
  const auto display = label(MsgId::SettingsAppearance);
  rows.push_back({sample, label(MsgId::ConfigReadonlySamplingRate), std::to_wstring(cfg.refreshMs) + L" ms",
    [](Config& c, int d) { c.refreshMs = cycle(c.refreshMs, d, {250u, 500u, 1000u, 2000u, 5000u}); }});
  rows.push_back({sample, label(MsgId::SettingsHistory), std::to_wstring(cfg.timelineSamples),
    [](Config& c, int d) { c.timelineSamples = cycle(c.timelineSamples, d, {60u, 120u, 240u, 480u, 960u}); }});
#if defined(AI_Z_HAS_LEVEL_ZERO_SYSMAN)
  rows.push_back({sample, label(MsgId::SettingsIntelEuProfiling), toggle(cfg.intelEuProfiling),
    [](Config& c, int) { c.intelEuProfiling = !c.intelEuProfiling; }});
#endif
  const auto theme = colorThemeIndex(cfg.colorTheme);
  rows.push_back({display, label(MsgId::SettingsColorTheme), label(kColorThemes[theme].label),
    [theme](Config& c, int d) {
      const auto step = d < 0 ? kColorThemes.size() - 1 : 1;
      c.colorTheme = kColorThemes[(theme + step) % kColorThemes.size()].theme;
    }});
  const wchar_t* colors[] = {L"Cyan", L"White", L"Green", L"Yellow"};
  rows.push_back({display, label(MsgId::ConfigReadonlyMetricNameColor), colors[static_cast<int>(cfg.metricNameColor)],
    [](Config& c, int d) {
      using Color = MetricNameColor;
      c.metricNameColor = cycle(c.metricNameColor, d, {Color::Cyan, Color::Green, Color::White, Color::Yellow});
    }});
  rows.push_back({display, label(MsgId::SettingsTemperature), cfg.fahrenheit ? L"°F" : L"°C",
    [](Config& c, int) { c.fahrenheit = !c.fahrenheit; }});
  rows.push_back({display, label(MsgId::SettingsLanguage),
    cfg.language.empty() ? label(MsgId::SettingsAuto) : cfg.language == "en" ? L"English" : L"简体中文",
    [](Config& c, int d) { c.language = cycle<std::string>(c.language, d, {"", "en", "zh-CN"}); }});

  // The menu is always available, even if the saved dashboard has been removed.
  const auto saved = customViewIndex(state, cfg.customView);
  const auto destination = customDefaultName(state, saved);
  rows.push_back({display, label(MsgId::SettingsDefaultView), destination,
    [&state, saved](Config& c, int d) {
      const int count = static_cast<int>(state.customViews.size());
      int i = saved ? static_cast<int>(*saved) : -1;
      do {
        i += d;
        if (i == count) i = -1;
        else if (i < -1) i = count - 1;
      } while (i >= 0 && !state.customViews[i].available());
      c.customView = i < 0 ? kDefaultCustomView : state.customViews[i].id;
    }});

  inferenceRows(rows, cfg);
}

struct Metric {
  MsgId label;
  bool Config::*timeline;
  bool Config::*bar;
  std::string_view column = {};
};

constexpr Metric metrics[] = {
  {MsgId::ConfigToggleCpuUsage, &Config::showCpu, &Config::showCpuBars},
  {MsgId::ConfigToggleCpuHotCoreUsage, &Config::showCpuHot, &Config::showCpuHotBars},
  {MsgId::ConfigToggleRamUsage, &Config::showRam, &Config::showRamBars},
  {MsgId::ConfigToggleGpuUsage, &Config::showGpu, &Config::showGpuBars, "util"},
  {MsgId::ConfigToggleGpuMemCtrl, &Config::showGpuMem, &Config::showGpuMemBars, "mem"},
  {MsgId::ConfigToggleVramUsage, &Config::showVram, &Config::showVramBars, "vram"},
  {MsgId::ConfigToggleGpuClock, &Config::showGpuClock, &Config::showGpuClockBars, "pclk"},
  {MsgId::ConfigToggleGpuMemClock, &Config::showGpuMemClock, &Config::showGpuMemClockBars, "mclk"},
  {MsgId::ConfigToggleGpuEnc, &Config::showGpuEnc, &Config::showGpuEncBars, "enc"},
  {MsgId::ConfigToggleGpuDec, &Config::showGpuDec, &Config::showGpuDecBars, "dec"},
  {MsgId::ConfigTogglePcieRx, &Config::showPcieRx, &Config::showPcieRxBars, "rxpci"},
  {MsgId::ConfigTogglePcieTx, &Config::showPcieTx, &Config::showPcieTxBars, "txpci"},
  {MsgId::ConfigToggleDiskRead, &Config::showDiskRead, &Config::showDiskReadBars},
  {MsgId::ConfigToggleDiskWrite, &Config::showDiskWrite, &Config::showDiskWriteBars},
  {MsgId::ConfigToggleNetRx, &Config::showNetRx, &Config::showNetRxBars},
  {MsgId::ConfigToggleNetTx, &Config::showNetTx, &Config::showNetTxBars},
};

void metricRows(Rows& rows, const TuiState& state, bool bars) {
  const auto& cfg = state.draft;
  const auto focus = state.selectedGpu();
  const auto available = [&](std::string_view column) {
    if (column.empty() || state.dmon.available(column, focus)) return true;
    if (column == "util") return state.dmon.available("clients", focus);
    // Either switch also controls the shared chart on combined-only devices.
    if (column == "enc" || column == "dec") {
      for (std::size_t i = 0; i < state.dmon.reported.size(); ++i) {
        if (focus && i != *focus) continue;
        const auto& gpu = state.dmon.reported[i];
        if (gpu.contains("vid") && !gpu.contains("enc") && !gpu.contains("dec")) return true;
      }
    }
    if (column == "rxpci" || column == "txpci") {
      if (!focus && state.latest.pcieRx && state.latest.pcieRx->label == "pdh")
        return column == "rxpci" || state.latest.pcieTx.has_value();
      return state.dmon.available("pcie", focus);
    }
    return false;
  };
  const auto add = [&](MsgId section, MsgId name, bool Config::*field, std::string_view column = {}) {
    rows.push_back({label(section), label(name), toggle(cfg.*field),
      [field](Config& c, int) { c.*field = !(c.*field); }, -1, available(column)});
  };
  for (const auto& m : metrics) add(MsgId::SettingsMetrics, m.label, bars ? m.bar : m.timeline, m.column);
  if (bars) return;

  add(MsgId::SettingsMetrics, MsgId::ConfigGpuPower, &Config::showGpuPower, "pwr");
  add(MsgId::SettingsMetrics, MsgId::ConfigGpuTemp, &Config::showGpuTemp, "gtemp");
  add(MsgId::SettingsMetrics, MsgId::SettingsInference, &Config::showInference);
  add(MsgId::SettingsCharts, MsgId::SettingsCompact, &Config::compactGraphs);
  const wchar_t* styles[] = {L"Block", L"Braille", L"Smooth"};
  rows.push_back({label(MsgId::SettingsCharts), label(MsgId::ConfigReadonlyGraphStyle),
    styles[static_cast<int>(cfg.timelineGraphStyle)], [](Config& c, int d) {
      using Graph = TimelineGraphStyle;
      c.timelineGraphStyle = cycle(c.timelineGraphStyle, d, {Graph::Block, Graph::Braille, Graph::Smooth});
    }});
  add(MsgId::SettingsCharts, MsgId::ConfigTogglePeakValues, &Config::showPeakValues);
  rows.push_back({label(MsgId::SettingsCharts), label(MsgId::ConfigReadonlyPeakWindow),
    std::to_wstring(cfg.peakWindowSec) + L" s",
    [](Config& c, int d) { c.peakWindowSec = cycle(c.peakWindowSec, d, {10u, 30u, 60u, 120u}); }});
  add(MsgId::SettingsCharts, MsgId::SettingsPcieOverlay, &Config::showPcieOverlay, "link");
}

std::string viewId(const TuiState& state, const Config& cfg) {
  const auto* entry = currentCustomEntry(state, cfg);
  return entry ? entry->id : state.overrideViewId;
}

std::wstring dmonSection(char group) {
  switch (group) {
    case 'p': return label(MsgId::DmonPowerTemp);
    case 'u': return label(MsgId::DmonUtil);
    case 'c': return label(MsgId::DmonClocks);
    case 'm': return label(MsgId::DmonVram);
    case 't': return label(MsgId::DmonTraffic);
    case 'e': return label(MsgId::DmonEcc);
    case 'v': return label(MsgId::DmonThrottle);
    case 'f': return label(MsgId::DmonFan);
    case 'b': return label(MsgId::DmonBoard);
    case 'h': return label(MsgId::DmonThrottle);
    case 'r': return label(MsgId::DmonLimits);
    case 'l': return label(MsgId::DmonLink);
    case 'a': return label(MsgId::DmonMedia);
    case 'i': return L"Intel GPU";
    case 'q': return L"Intel RAS";
    case 'x': return label(MsgId::DmonExtra);
    default: return L"DMON";
  }
}

// Walk the original layout in the same order for both the editor and rendering.
// A named group is one switch. Repeated items share one set of controls.
struct DashboardOptions {
  const std::string& id;
  const Config::ViewOptions& values;
  bool fahrenheit;
  Rows* rows;
  const TuiState& state;
  Rows details;
  bool combinedPcie = false;
  bool directionalPcie = false;

  bool overviewColumn(std::string_view name) const {
    if (name == "pcie") return combinedPcie;
    if (name == "rxpci" || name == "txpci") return directionalPcie || !combinedPcie;
    return name == "util" || name == "vram" || name == "pwr" || name == "gtemp" || name == "pclk";
  }

  int get(const std::string& key, int fallback, int low, int high) const {
    const auto it = values.find(key);
    return it == values.end() || it->second < low || it->second > high ? fallback : it->second;
  }

  auto change(const std::string& key, int initial, int value, int low, int high) const {
    return [id = id, key, initial, value, low, high](Config& c, int d) {
      const int next = value + d > high ? low : value + d < low ? high : value + d;
      auto& options = c.viewOptions[id];
      if (next == initial) options.erase(key);
      else options[key] = next;
      if (options.empty()) c.viewOptions.erase(id);
    };
  }

  bool apply(ViewNode& node, const std::string& path, bool grouped = false, bool root = true) {
    if (node.type == ViewWidget::Dmon) {
      bool any = false;
      for (const char group : node.dmonGroups) {
        const auto prefix = "dmon" + path + "." + group;
        // Existing group preferences are defaults for individual columns.
        const int initial = get(prefix, 1, 0, 1);
        for (const auto& col : dmon::dashboardColumns(std::string_view(&group, 1), {}, fahrenheit)) {
          // Keep PCIe beside utilization and VRAM even in a half-width table.
          if (id == kSystemOverview && !overviewColumn(col.name)) {
            node.dmonVisible.push_back(false);
            continue;
          }
          const auto key = prefix + "." + std::string(col.name);
          const int enabled = get(key, initial, 0, 1);
          node.dmonVisible.push_back(enabled != 0);
          if (enabled) any = true;
          if (rows) {
            auto title = wideText(col.name);
            if (col.unit != "-") title += L" (" + wideText(col.unit) + L")";
            rows->push_back({dmonSection(group), title, toggle(enabled), change(key, initial, enabled, 0, 1),
                             -1, state.dmon.available(col.name, state.dmonFocus())});
          }
        }
      }
      return any;
    }
    const bool container = node.type == ViewWidget::Column || node.type == ViewWidget::Row;
    const bool panel = !grouped && node.type != ViewWidget::Repeat &&
                       (!container || (!root && !node.label.empty()));
    bool visible = true;
    if (panel) {
      const std::string key = "show" + path + ":" + node.label;
      visible = get(key, 1, 0, 1) != 0;
      if (rows) {
        const auto title = node.type == ViewWidget::InferencePanel ? label(MsgId::SettingsInference)
                         : node.type == ViewWidget::GpuVideoBars ? label(MsgId::SettingsVideo) : wideText(node.label);
        rows->push_back({label(MsgId::SettingsPanels), title, toggle(visible), change(key, 1, visible, 0, 1)});
      }
    }

    if (node.type == ViewWidget::ProcessTable || node.type == ViewWidget::GpuProcessTable) {
      const bool overview = id == kSystemOverview;
      const std::string rowsKey = "rows" + path;
      const int initial = overview ? 0 : node.processRows;
      const int count = get(rowsKey, initial, overview ? 0 : 1, overview ? 4 : 32);
      if (node.type == ViewWidget::ProcessTable) {
        const std::string sortKey = "sort" + path;
        const int sort = get(sortKey, node.sortByRam, 0, 1);
        if (rows) details.push_back({wideText(node.label), label(MsgId::SettingsSort), sort ? L"RAM" : L"CPU",
                                     change(sortKey, node.sortByRam, sort, 0, 1)});
        node.sortByRam = sort != 0;
      }
      if (rows) details.push_back({wideText(node.label), label(MsgId::SettingsRows),
                                   count ? std::to_wstring(count) : label(MsgId::SettingsAuto),
                                   change(rowsKey, initial, count, overview ? 0 : 1, overview ? 4 : 32)});
      node.processRows = count;
    }
    if (node.type == ViewWidget::Repeat && id != kSystemOverview) {
      const std::string key = "columns" + path;
      const int count = get(key, node.maxColumns, 1, 8);
      if (rows) {
        const auto name = node.repeat == ViewRepeat::Gpus ? MsgId::SettingsGpuColumns :
                          node.repeat == ViewRepeat::CpuCores ? MsgId::SettingsCoreColumns : MsgId::SettingsLlmColumns;
        details.push_back({label(MsgId::SettingsLayout), label(name), std::to_wstring(count),
                           change(key, node.maxColumns, count, 1, 8)});
      }
      node.maxColumns = count;
    }
    if (!node.children.empty()) {
      std::size_t kept = 0;
      for (std::size_t i = 0; i < node.children.size(); ++i) {
        if (!apply(node.children[i], path + "." + std::to_string(i), grouped || panel,
                   node.type == ViewWidget::Repeat)) continue;
        if (i != kept) node.children[kept] = std::move(node.children[i]);
        ++kept;
      }
      node.children.resize(kept);
      if (node.children.empty()) return false;
    }
    return visible;
  }
};

void countProcessRows(const ViewNode& node, ViewDefinition& view) {
  if (node.type == ViewWidget::GpuProcessTable) view.gpuProcesses = true;
  if (node.type == ViewWidget::ProcessTable) {
    auto& count = node.sortByRam ? view.ramProcessRows : view.cpuProcessRows;
    count = std::max(count, node.processRows);
  }
  for (const auto& child : node.children) countProcessRows(child, view);
}

std::optional<ViewDefinition> configuredDashboard(const TuiState& state, const Config& cfg, Rows* rows) {
  const auto* entry = currentCustomEntry(state, cfg);
  auto result = entry ? entry->definition : state.overrideView;
  if (!result) return {};
  const auto& id = entry ? entry->id : state.overrideViewId;
  const auto saved = cfg.viewOptions.find(id);
  if (!rows && saved == cfg.viewOptions.end() && id != kSystemOverview) return result;
  static const Config::ViewOptions empty;
  DashboardOptions options{id, saved == cfg.viewOptions.end() ? empty : saved->second, cfg.fahrenheit, rows, state, {}};
  if (id == kSystemOverview) {
    const auto focus = state.selectedGpu();
    for (std::size_t i = 0; i < state.dmon.reported.size(); ++i) {
      if (focus && i != *focus) continue;
      const auto& gpu = state.dmon.reported[i];
      if (gpu.contains("rxpci") || gpu.contains("txpci")) options.directionalPcie = true;
      else if (gpu.contains("pcie")) options.combinedPcie = true;
    }
  }
  if (!options.apply(result->layout, "")) result->layout = ViewNode{.type = ViewWidget::Column};
  if (rows) rows->insert(rows->end(), options.details.begin(), options.details.end());
  result->cpuProcessRows = result->ramProcessRows = 0;
  result->gpuProcesses = false;
  countProcessRows(result->layout, *result);
  return result;
}

}  // namespace

namespace dashboard {
Rows settingsRows(const TuiState& state) {
  Rows rows;
  if (state.screen == Screen::Config) appRows(rows, state.draft, state);
  else if (isInferenceDashboard(state.settingsFrom)) inferenceRows(rows, state.draft);
  else if (state.settingsFrom == Screen::Timelines || isBarsView(state, state.draft))
    metricRows(rows, state, state.settingsFrom == Screen::Custom);
  else configuredDashboard(state, state.draft, &rows);
  return rows;
}

}  // namespace dashboard

namespace {
void resetSettings(TuiState& state) {
  Config defaults;
  auto& draft = state.draft;
  if (state.screen == Screen::Config) {
    draft.refreshMs = defaults.refreshMs;
    draft.timelineSamples = defaults.timelineSamples;
#if defined(AI_Z_HAS_LEVEL_ZERO_SYSMAN)
    draft.intelEuProfiling = defaults.intelEuProfiling;
#endif
    draft.language.clear();
    draft.fahrenheit = false;
    draft.colorTheme = defaults.colorTheme;
    draft.metricNameColor = defaults.metricNameColor;
    draft.customView = defaults.customView;
    draft.inference = defaults.inference;
  } else if (isInferenceDashboard(state.settingsFrom)) {
    draft.inference = defaults.inference;
  } else if (state.settingsFrom == Screen::Timelines || isBarsView(state, draft)) {
    const bool bars = state.settingsFrom == Screen::Custom;
    for (const auto& metric : metrics) {
      auto field = bars ? metric.bar : metric.timeline;
      draft.*field = defaults.*field;
    }
    if (!bars) {
      draft.showGpuPower = defaults.showGpuPower;
      draft.showGpuTemp = defaults.showGpuTemp;
      draft.showInference = defaults.showInference;
      draft.showPeakValues = defaults.showPeakValues;
      draft.peakWindowSec = defaults.peakWindowSec;
      draft.timelineGraphStyle = defaults.timelineGraphStyle;
      draft.compactGraphs = defaults.compactGraphs;
      draft.showPcieOverlay = defaults.showPcieOverlay;
    }
  } else {
    draft.viewOptions.erase(viewId(state, draft));
  }
}

}  // namespace

std::optional<ViewDefinition> activeCustomView(const TuiState& state, const Config& cfg) {
  return configuredDashboard(state, cfg, nullptr);
}

void resetInference(TuiState& state) {
  state.llmFrozen.reset();
  state.llmScroll = 0;
  state.latest.inference.clear();
  state.serverMemory.clear();
  state.customHistory.inference.clear();
}

void handleSettingsCommand(TuiState& state, Config& cfg, Command cmd) {
  state.promptNotice.reset();
  if (cmd == Command::Back || cmd == Command::Save) {
    if (cmd == Command::Save) {
      if (!state.draft.save()) {
        state.settingsSaveFailed = true;
        return;
      }
      if (cfg.language != state.draft.language)
        i18n::setLanguageTag(state.draft.language.empty() ? i18n::systemLanguageTag() : state.draft.language);
      if (state.screen == Screen::ViewSettings &&
          (state.settingsFrom == Screen::Timelines || isBarsView(state, state.draft))) {
        state.preset = TimelinePreset::Saved;
        state.metricOffset = 0;
      }
      if (cfg.inference != state.draft.inference) resetInference(state);
      cfg = std::move(state.draft);
    }
    state.settingsSaveFailed = false;
    state.screen = state.settingsFrom;
    return;
  }
  if (cmd == Command::Defaults) {
    resetSettings(state);
    return;
  }
  const auto rows = settingsRows(state);
  if (rows.empty()) return;
  auto& cursor = state.configSel;
  const int count = static_cast<int>(rows.size());
  cursor = std::clamp(cursor, 0, count - 1);
  if (cmd == Command::Up || cmd == Command::Down)
    cursor = std::clamp(cursor + (cmd == Command::Up ? -1 : 1), 0, count - 1);
  if (cmd == Command::NextSection) {
    const auto& section = rows[cursor].section;
    do { cursor = (cursor + 1) % count; } while (cursor != 0 && rows[cursor].section == section);
  }
  if (cmd == Command::Activate || cmd == Command::Toggle || cmd == Command::Left || cmd == Command::Right) {
    const auto& row = rows[cursor];
    if (!row.available) return;
    if (row.change) row.change(state.draft, cmd == Command::Left ? -1 : 1);
    else {
      state.inferenceSel = row.textField;
      state.inferenceInput = inferenceSetting(state.draft.inference, state.inferenceSel);
      state.inferenceCursor = static_cast<int>(state.inferenceInput.size());
      state.inferenceError.clear();
      state.inferenceEditing = true;
    }
  }
}

namespace {

struct AssistantPanel {
  std::vector<std::wstring> intro;
  std::vector<std::wstring> paste;
  std::wstring button;
  int height = 0;
  bool custom = false;
};

std::vector<std::wstring> wrapMessage(MsgId id, int width) {
  std::vector<std::wstring> lines;
  auto text = tr(id);
  while (!text.empty()) lines.push_back(takeWrappedLine(text, width));
  return lines;
}

AssistantPanel assistantPanel(int width, int room, bool copied, bool custom = false) {
  AssistantPanel panel;
  panel.custom = custom;
  if (width < 10 || room < 1) return panel;
  const int inner = width - 4;
  const bool compact = static_cast<int>(textWidth(tr(MsgId::CopyPrompt))) + 2 > inner;
  const auto action = compact ? MsgId::CopyPromptShort : MsgId::CopyPrompt;
  const auto done = compact ? MsgId::PromptCopiedShort : MsgId::PromptCopied;
  panel.button = L" " + label(copied ? done : action) + L" ";
  const auto buttonWidth = std::max(textWidth(tr(action)), textWidth(tr(done))) + 2;
  panel.button.append(buttonWidth - textWidth(panel.button), L' ');

  panel.paste = wrapMessage(custom ? MsgId::CustomAssistantPaste : MsgId::AssistantPaste, inner);
  panel.height = 3 + static_cast<int>(panel.paste.size());
  panel.intro = wrapMessage(custom ? MsgId::CustomAssistantIntro :
                          inner >= 30 ? MsgId::AssistantIntro : MsgId::AssistantIntroShort, inner);
  if (panel.height + static_cast<int>(panel.intro.size()) <= room)
    panel.height += static_cast<int>(panel.intro.size());
  else
    panel.intro.clear();
  if (panel.height > room || textWidth(tr(MsgId::AssistantTitleShort)) + 6 > static_cast<std::size_t>(width))
    panel.height = 1;
  return panel;
}

void drawAssistantPanel(Frame& out, const AssistantPanel& panel, int x, int y, int width, int bottom) {
  if (!panel.height) return;
  if (panel.height == 1) {
    drawText(out, x, y, panel.button, Style::PromptButton);
    return;
  }

  // Only add complete prompts. Leave two cells for the bullet and indent wrapped lines.
  std::vector<std::vector<std::wstring>> examples;
  int height = panel.height;
  constexpr std::array appExamples{MsgId::AssistantExample, MsgId::AssistantExampleView,
      MsgId::AssistantExampleMemory, MsgId::AssistantExampleInference, MsgId::AssistantExamplePower};
  constexpr std::array viewExamples{MsgId::CustomExamplePcie, MsgId::AssistantExampleView,
      MsgId::CustomExampleCompact, MsgId::CustomExampleProcesses, MsgId::CustomExamplePower};
  for (const auto id : panel.custom ? viewExamples : appExamples) {
    auto lines = wrapMessage(id, width - 6);
    const int cost = static_cast<int>(lines.size()) + (examples.empty() ? 1 : 0);
    if (y + height + cost > bottom) break;
    height += cost;
    examples.push_back(std::move(lines));
  }
  const bool gapBeforeExamples = !examples.empty() && y + height < bottom;
  if (gapBeforeExamples) ++height;
  const bool gapBeforeButton = !panel.intro.empty() && y + height < bottom;
  if (gapBeforeButton) ++height;
  const int gaps = static_cast<int>(examples.size()) - 1;
  const bool spaceExamples = gaps > 0 && y + height + gaps <= bottom;
  if (spaceExamples) height += gaps;
  if (y > 0 && y + height < bottom) ++y;
  const auto rule = std::wstring(width - 2, L'─');
  drawText(out, x, y, L"╭" + rule + L"╮", Style::Section);
  drawText(out, x, y + height - 1, L"╰" + rule + L"╯", Style::Section);
  for (int i = 1; i < height - 1; ++i) {
    drawText(out, x, y + i, L"│", Style::Section);
    drawText(out, x + width - 1, y + i, L"│", Style::Section);
  }
  const auto title = textWidth(tr(MsgId::AssistantTitle)) + 6 <= static_cast<std::size_t>(width)
      ? MsgId::AssistantTitle : MsgId::AssistantTitleShort;
  drawText(out, x + 2, y++, L" " + label(title) + L" ", Style::Hot);
  for (const auto& line : panel.intro) drawText(out, x + 2, y++, line, Style::Default);
  if (gapBeforeButton) ++y;
  drawText(out, x + 2, y++, panel.button, Style::PromptButton);
  for (const auto& line : panel.paste) drawText(out, x + 2, y++, line, Style::Default);
  if (examples.empty()) return;
  if (gapBeforeExamples) ++y;
  drawText(out, x + 2, y++, label(MsgId::AssistantExamples), Style::Hot);
  for (const auto& lines : examples) {
    drawText(out, x + 2, y, L"•", Style::Section);
    for (const auto& line : lines) drawText(out, x + 4, y++, line, Style::Value);
    if (spaceExamples) ++y;
  }
}

}  // namespace

void renderCustomAssistant(Frame& out, const TuiState& state, int x, int y, int width, int bottom) {
  const auto panel = assistantPanel(width, bottom - y, state.promptNotice == MsgId::PromptCopied, true);
  drawAssistantPanel(out, panel, x, y, width, bottom);
}

void renderSettings(Frame& out, const TuiState& state) {
  const bool global = state.screen == Screen::Config;
  const bool previewDashboard = !global && out.width >= 96;
  // Leave 34 cells for the longest setting and its toggle, plus margins.
  const bool sideBySide = global && !state.inferenceEditing && out.width >= 72;
  const int span = previewDashboard ? std::clamp(out.width / 3, 36, 48) : std::min(out.width, sideBySide ? 128 : 72);
  const int left = previewDashboard ? out.width - span : (out.width - span) / 2;
  const int width = sideBySide ? span / 2 : span;
  const int x = left + span - width;
  if (previewDashboard) {
    Frame preview;
    preview.resize(x - 2, out.height);
    renderDashboard(preview, state, state.draft);
    for (int y = 0; y < out.height; ++y) {
      std::copy_n(&preview.at(0, y), preview.width, &out.at(0, y));
      drawText(out, x - 1, y, L"│", Style::Muted);
    }
  }
  const int pad = width >= 30 ? 1 : 0;
  const int available = width - 2 * pad;
  const auto write = [&](int y, std::wstring_view text, Style style) {
    drawText(out, x + pad, y, clipToWidth(text, available), style);
  };
  std::wstring title = label(MsgId::ConfigTitle);
  if (!global) {
    if (state.settingsFrom == Screen::Llm) title = L"LLM";
    else if (state.settingsFrom == Screen::MemoryMap) title = label(MsgId::MemoryMap);
    else if (state.settingsFrom == Screen::Timelines) title = label(MsgId::FooterViewTimelines);
    else if (isBarsView(state, state.draft)) title = label(MsgId::FooterViewBars);
    else if (state.settingsFrom == Screen::Overview) title = label(MsgId::Overview);
    else if (const auto* entry = currentCustomEntry(state, state.draft)) title = wideText(entry->title);
    else if (state.overrideView) title = wideText(state.overrideView->title);
    if (textWidth(title) + textWidth(tr(MsgId::ConfigureView)) + 3 <= static_cast<std::size_t>(available)) title = label(MsgId::ConfigureView) + L" | " + title;
  }
  write(0, title, Style::FooterActive);
  if (state.inferenceEditing) {
    renderInferenceEditor(out, 2, state);
    return;
  }

  const auto rows = settingsRows(state);
  const int bottom = std::max(1, out.height - 2);
  // In the stacked layout reserve space for the selected setting and its section.
  const int panelWidth = sideBySide ? span - width - 2 * pad : available;
  const auto panel = global ? assistantPanel(panelWidth, sideBySide ? bottom : bottom - 4,
                                             state.promptNotice == MsgId::PromptCopied)
                            : AssistantPanel{};
  const int listEnd = sideBySide ? bottom : bottom - panel.height;
  const int budget = listEnd - 1;
  const int cursor = std::clamp(state.configSel, 0, std::max(0, static_cast<int>(rows.size()) - 1));
  int top = 0;
  int used = 0;
  for (int i = cursor; !rows.empty() && i >= 0; --i) {
    const int cost = 1 + (i == cursor || rows[i].section != rows[i + 1].section);
    if (used + cost > budget) break;
    top = i;
    used += cost;
  }
  if (!used) top = cursor;
  int listHeight = static_cast<int>(rows.size());
  for (std::size_t i = 0; i < rows.size(); ++i)
    if (!i || rows[i].section != rows[i - 1].section) ++listHeight;
  if (listHeight > budget) {
    const auto position = std::to_wstring(cursor + 1) + L"/" + std::to_wstring(rows.size());
    if (textWidth(position) + textWidth(title) < static_cast<std::size_t>(available))
      drawText(out, x + width - pad - static_cast<int>(position.size()), 0, position, Style::Muted);
  }
  int y = 1;
  for (int i = top; i < static_cast<int>(rows.size()) && y < listEnd; ++i) {
    const auto& row = rows[i];
    if ((i == top || row.section != rows[i - 1].section) && y + 1 < listEnd) {
      const int gap = available - static_cast<int>(textWidth(row.section)) - 1;
      const auto rule = gap > 0 ? L" " + std::wstring(gap, L'─') : std::wstring{};
      write(y++, row.section + rule, Style::Section);
    }
    const bool active = i == cursor && row.available;
    const auto valueText = row.available ? std::wstring_view(row.value) : tr(MsgId::CustomUnavailable);
    const int valueSpace = std::min(static_cast<int>(textWidth(valueText)), available / 2);
    const auto value = clipToWidth(valueText, valueSpace);
    const auto name = clipToWidth((i == cursor ? L"> " : L"  ") + row.name, std::max(0, available - valueSpace - 1));
    if (active) write(y, std::wstring(available, L' '), Style::FooterActive);
    write(y, name, !row.available ? Style::Muted : active ? Style::FooterActive : Style::Default);
    if (i == cursor && !row.available) write(y, L">", Style::FooterKey);
    drawText(out, x + pad + available - static_cast<int>(textWidth(value)), y, value,
             active ? Style::FooterActive : !row.available || row.value == toggle(false) ? Style::Muted : Style::Value);
    ++y;
  }
  if (global && !state.latest.inference.empty() && y < listEnd) {
    const auto source = [](const auto& server) {
      return wideText(server.engine + "  " + server.address + "  " + server.model);
    };
    if (listEnd - y < 3) {
      write(y++, label(MsgId::SettingsSources) + L"  " + source(state.latest.inference.front()), Style::Muted);
    } else {
      ++y;
      write(y++, tr(MsgId::SettingsSources), Style::Section);
      for (const auto& server : state.latest.inference) {
        if (y >= listEnd) break;
        write(y++, source(server), Style::Muted);
      }
    }
  }
  drawAssistantPanel(out, panel, left + pad, sideBySide ? 0 : y, panelWidth, bottom);
  const int footerWidth = span - 2 * pad;
  const auto footer = [&](int row, std::wstring_view text, Style style) {
    drawText(out, left + pad, row, clipToWidth(text, footerWidth), style);
  };
  if (out.height > 2) {
    if (state.promptNotice && (state.promptNotice != MsgId::PromptCopied || !panel.height)) {
      if (textWidth(tr(*state.promptNotice)) <= static_cast<std::size_t>(footerWidth))
        footer(bottom, tr(*state.promptNotice), Style::FooterKey);
      else
        footer(bottom, L"ai-z --agent prompt", Style::FooterKey);
    } else if (state.settingsSaveFailed) footer(bottom, tr(MsgId::SettingsSaveError), Style::Warning);
    else if (textWidth(tr(MsgId::SettingsKeys)) <= static_cast<std::size_t>(footerWidth))
      footer(bottom, tr(MsgId::SettingsKeys), Style::Muted);
    else footer(bottom, tr(MsgId::SettingsKeysShort), Style::Muted);
  }
  if (out.height > 1) {
    auto actions = label(global ? MsgId::SettingsSaveApp : MsgId::SettingsSave) + L"   " + label(MsgId::SettingsCancel);
    if (textWidth(actions) > static_cast<std::size_t>(footerWidth)) actions = L"S  Esc";
    footer(out.height - 1, actions, Style::FooterKey);
  }
}

}  // namespace aiz
