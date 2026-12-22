#include "tui_widgets.h"

#include <aiz/i18n.h>

#include <algorithm>
#include <functional>
#include <utility>

namespace aiz {
namespace {

using i18n::MsgId;
using i18n::tr;

std::wstring label(MsgId id) { return std::wstring(tr(id)); }

struct Setting {
  std::wstring section;
  std::wstring name;
  std::wstring value;
  std::function<void(Config&, int)> change;
  int textField = -1;
};

using Rows = std::vector<Setting>;

std::wstring toggle(bool on) {
  return (on ? L"[x] " : L"[ ] ") + label(on ? MsgId::ConfigToggleOn : MsgId::ConfigToggleOff);
}

template<typename T>
T cycle(T value, int direction, std::initializer_list<T> choices) {
  auto pos = std::find(choices.begin(), choices.end(), value);
  if (direction < 0) return *(pos == choices.begin() ? choices.end() - 1 : pos - 1);
  return pos == choices.end() || ++pos == choices.end() ? *choices.begin() : *pos;
}

void appRows(Rows& rows, const Config& cfg) {
  const auto sample = label(MsgId::SettingsSampling);
  const auto display = label(MsgId::SettingsAppearance);
  const auto inference = label(MsgId::SettingsInference);
  rows.push_back({sample, label(MsgId::ConfigReadonlySamplingRate), std::to_wstring(cfg.refreshMs) + L" ms",
    [](Config& c, int d) { c.refreshMs = cycle(c.refreshMs, d, {250u, 500u, 1000u, 2000u, 5000u}); }});
  rows.push_back({sample, label(MsgId::SettingsHistory), std::to_wstring(cfg.timelineSamples),
    [](Config& c, int d) { c.timelineSamples = cycle(c.timelineSamples, d, {60u, 120u, 240u, 480u, 960u}); }});
  rows.push_back({display, label(MsgId::SettingsColorTheme),
    label(cfg.colorTheme == ColorTheme::Colorful ? MsgId::ThemeColorful : MsgId::ThemeClassic),
    [](Config& c, int d) { c.colorTheme = cycle(c.colorTheme, d, {ColorTheme::Classic, ColorTheme::Colorful}); }});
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

struct Metric {
  MsgId label;
  bool Config::*timeline;
  bool Config::*bar;
};

constexpr Metric metrics[] = {
  {MsgId::ConfigToggleCpuUsage, &Config::showCpu, &Config::showCpuBars},
  {MsgId::ConfigToggleCpuHotCoreUsage, &Config::showCpuHot, &Config::showCpuHotBars},
  {MsgId::ConfigToggleRamUsage, &Config::showRam, &Config::showRamBars},
  {MsgId::ConfigToggleGpuUsage, &Config::showGpu, &Config::showGpuBars},
  {MsgId::ConfigToggleGpuMemCtrl, &Config::showGpuMem, &Config::showGpuMemBars},
  {MsgId::ConfigToggleVramUsage, &Config::showVram, &Config::showVramBars},
  {MsgId::ConfigToggleGpuClock, &Config::showGpuClock, &Config::showGpuClockBars},
  {MsgId::ConfigToggleGpuMemClock, &Config::showGpuMemClock, &Config::showGpuMemClockBars},
  {MsgId::ConfigToggleGpuEnc, &Config::showGpuEnc, &Config::showGpuEncBars},
  {MsgId::ConfigToggleGpuDec, &Config::showGpuDec, &Config::showGpuDecBars},
  {MsgId::ConfigTogglePcieRx, &Config::showPcieRx, &Config::showPcieRxBars},
  {MsgId::ConfigTogglePcieTx, &Config::showPcieTx, &Config::showPcieTxBars},
  {MsgId::ConfigToggleDiskRead, &Config::showDiskRead, &Config::showDiskReadBars},
  {MsgId::ConfigToggleDiskWrite, &Config::showDiskWrite, &Config::showDiskWriteBars},
  {MsgId::ConfigToggleNetRx, &Config::showNetRx, &Config::showNetRxBars},
  {MsgId::ConfigToggleNetTx, &Config::showNetTx, &Config::showNetTxBars},
};

void metricRows(Rows& rows, const Config& cfg, bool bars) {
  const auto add = [&](MsgId section, MsgId name, bool Config::*field) {
    rows.push_back({label(section), label(name), toggle(cfg.*field),
      [field](Config& c, int) { c.*field = !(c.*field); }});
  };
  for (const auto& m : metrics) add(MsgId::SettingsMetrics, m.label, bars ? m.bar : m.timeline);
  if (bars) return;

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
}

std::string viewId(const TuiState& state, const Config& cfg) {
  const auto* entry = currentCustomEntry(state, cfg);
  return entry ? entry->id : state.overrideViewId;
}

// Walk the original layout in the same order for both the editor and rendering.
// A named group is one switch. Repeated items share one set of controls.
struct DashboardOptions {
  const std::string& id;
  const Config::ViewOptions& values;
  Rows* rows;
  Rows details;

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

    if (node.type == ViewWidget::ProcessTable) {
      const std::string sortKey = "sort" + path;
      const std::string rowsKey = "rows" + path;
      const int sort = get(sortKey, node.sortByRam, 0, 1);
      const int count = get(rowsKey, node.processRows, 1, 32);
      if (rows) {
        details.push_back({wideText(node.label), label(MsgId::SettingsSort), sort ? L"RAM" : L"CPU",
                           change(sortKey, node.sortByRam, sort, 0, 1)});
        details.push_back({wideText(node.label), label(MsgId::SettingsRows), std::to_wstring(count),
                           change(rowsKey, node.processRows, count, 1, 32)});
      }
      node.sortByRam = sort != 0;
      node.processRows = count;
    }
    if (node.type == ViewWidget::Repeat) {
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
  if (!rows && saved == cfg.viewOptions.end()) return result;
  static const Config::ViewOptions empty;
  DashboardOptions options{id, saved == cfg.viewOptions.end() ? empty : saved->second, rows, {}};
  if (!options.apply(result->layout, "")) result->layout = ViewNode{.type = ViewWidget::Column};
  if (rows) rows->insert(rows->end(), options.details.begin(), options.details.end());
  result->cpuProcessRows = result->ramProcessRows = 0;
  countProcessRows(result->layout, *result);
  return result;
}

Rows settingsRows(const TuiState& state) {
  Rows rows;
  if (state.screen == Screen::Config) appRows(rows, state.draft);
  else if (state.settingsFrom == Screen::Timelines)
    metricRows(rows, state.draft, state.timelineView == TimelineView::Bars);
  else if (state.settingsFrom == Screen::Minimal) {
    const auto add = [&](MsgId name, bool Config::*field) {
      rows.push_back({label(MsgId::SettingsPanels), label(name), toggle(state.draft.*field),
                      [field](Config& c, int) { c.*field = !(c.*field); }});
    };
    add(MsgId::ConfigToggleGpuUsage, &Config::showGpuMinimal);
    add(MsgId::HwDisk, &Config::showDiskMinimal);
    add(MsgId::HwNetwork, &Config::showNetworkMinimal);
  } else configuredDashboard(state, state.draft, &rows);
  return rows;
}

void resetSettings(TuiState& state) {
  Config defaults;
  auto& draft = state.draft;
  if (state.screen == Screen::Config) {
    draft.refreshMs = defaults.refreshMs;
    draft.timelineSamples = defaults.timelineSamples;
    draft.language.clear();
    draft.fahrenheit = false;
    draft.colorTheme = defaults.colorTheme;
    draft.metricNameColor = defaults.metricNameColor;
    draft.inference = defaults.inference;
  } else if (state.settingsFrom == Screen::Timelines) {
    const bool bars = state.timelineView == TimelineView::Bars;
    for (const auto& metric : metrics) {
      auto field = bars ? metric.bar : metric.timeline;
      draft.*field = defaults.*field;
    }
    if (!bars) {
      draft.showInference = defaults.showInference;
      draft.showPeakValues = defaults.showPeakValues;
      draft.peakWindowSec = defaults.peakWindowSec;
      draft.timelineGraphStyle = defaults.timelineGraphStyle;
      draft.compactGraphs = defaults.compactGraphs;
    }
  } else if (state.settingsFrom == Screen::Minimal) {
    draft.showGpuMinimal = defaults.showGpuMinimal;
    draft.showDiskMinimal = defaults.showDiskMinimal;
    draft.showNetworkMinimal = defaults.showNetworkMinimal;
  } else {
    draft.viewOptions.erase(viewId(state, draft));
  }
}

}  // namespace

std::optional<ViewDefinition> activeCustomView(const TuiState& state, const Config& cfg) {
  return configuredDashboard(state, cfg, nullptr);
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

// Use the same bounds to render the Config action and handle mouse clicks.
std::pair<int, std::wstring> promptButton(int columns) {
  const int width = std::min(columns, 72);
  const int pad = width >= 30 ? 1 : 0;
  const int available = width - 2 * pad;
  if (available < 10) return {0, {}};
  auto text = L" " + label(MsgId::CopyPrompt) + L" ";
  if (textWidth(text) + 7 > static_cast<std::size_t>(available)) text = L" " + label(MsgId::CopyPromptShort) + L" ";
  if (textWidth(text) + 7 > static_cast<std::size_t>(available)) text = L" P ";
  return {(columns - width) / 2 + width - pad - static_cast<int>(textWidth(text)), text};
}

void renderSettings(Frame& out, const TuiState& state) {
  const bool global = state.screen == Screen::Config;
  const bool split = !global && out.width >= 96;
  const int width = split ? std::clamp(out.width / 3, 36, 48) : std::min(out.width, 72);
  const int x = split ? out.width - width : (out.width - width) / 2;
  if (split) {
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
    if (state.settingsFrom == Screen::Timelines)
      title = label(state.timelineView == TimelineView::Bars ? MsgId::FooterViewBars : MsgId::FooterViewTimelines);
    else if (state.settingsFrom == Screen::Minimal) title = label(MsgId::FooterViewMinimal);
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
  const int budget = bottom - 1;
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
  if (top > 0 || static_cast<int>(rows.size()) + 1 > budget) {
    const auto position = std::to_wstring(cursor + 1) + L"/" + std::to_wstring(rows.size());
    if (textWidth(position) + textWidth(title) < static_cast<std::size_t>(available))
      drawText(out, x + width - pad - static_cast<int>(position.size()), 0, position, Style::Muted);
  }
  int y = 1;
  for (int i = top; i < static_cast<int>(rows.size()) && y < bottom; ++i) {
    const auto& row = rows[i];
    if ((i == top || row.section != rows[i - 1].section) && y + 1 < bottom) {
      const int gap = available - static_cast<int>(textWidth(row.section)) - 1;
      const auto rule = gap > 0 ? L" " + std::wstring(gap, L'─') : std::wstring{};
      write(y++, row.section + rule, Style::Section);
    }
    const bool active = i == cursor;
    const int valueSpace = std::min(static_cast<int>(textWidth(row.value)), available / 2);
    const auto value = clipToWidth(row.value, valueSpace);
    const auto name = clipToWidth((active ? L"> " : L"  ") + row.name, std::max(0, available - valueSpace - 1));
    if (active) write(y, std::wstring(available, L' '), Style::FooterActive);
    write(y, name, active ? Style::FooterActive : Style::Default);
    drawText(out, x + pad + available - static_cast<int>(textWidth(value)), y, value,
             active ? Style::FooterActive : row.value == toggle(false) ? Style::Muted : Style::Value);
    ++y;
  }
  if (global && !state.latest.inference.empty() && y + 2 < bottom) {
    write(++y, tr(MsgId::SettingsSources), Style::Section);
    for (const auto& server : state.latest.inference) {
      if (++y >= bottom) break;
      write(y, wideText(server.engine + "  " + server.address + "  " + server.model), Style::Muted);
    }
  }
  if (out.height > 2) {
    if (state.promptNotice) {
      if (textWidth(tr(*state.promptNotice)) <= static_cast<std::size_t>(available))
        write(bottom, tr(*state.promptNotice), Style::FooterKey);
      else if (state.promptNotice == MsgId::PromptCopied)
        write(bottom, tr(MsgId::PromptCopiedShort), Style::FooterKey);
      else
        write(bottom, L"ai-z --agent prompt", Style::FooterKey);
    } else if (state.settingsSaveFailed) write(bottom, tr(MsgId::SettingsSaveError), Style::Warning);
    else if (textWidth(tr(MsgId::SettingsKeys)) <= static_cast<std::size_t>(available))
      write(bottom, tr(MsgId::SettingsKeys), Style::Muted);
    else write(bottom, tr(MsgId::SettingsKeysShort), Style::Muted);
  }
  if (out.height > 1) {
    auto actions = label(global ? MsgId::SettingsSaveApp : MsgId::SettingsSave) + L"   " + label(MsgId::SettingsCancel);
    int room = available;
    if (global) {
      const auto [left, text] = promptButton(out.width);
      if (!text.empty()) {
        drawText(out, left, out.height - 1, text, Style::FooterBlock);
        room = left - x - pad - 1;
      }
    }
    if (textWidth(actions) > static_cast<std::size_t>(room)) actions = L"S  Esc";
    write(out.height - 1, actions, Style::FooterKey);
  }
}

}  // namespace aiz
