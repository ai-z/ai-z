// SPDX-License-Identifier: MIT
#include "model.h"
#include "bench/benchmark_metric.h"
#include "cli_help.h"
#include "tui/benchmark_table.h"
#include <aiz/version.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#if defined(AI_Z_PLATFORM_WINDOWS)
#include "platform/windows/utf8.h"
#else
#include <codecvt>
#endif
#include <locale>

namespace aiz::desktop {

std::string utf8(std::wstring_view text) {
#if defined(AI_Z_PLATFORM_WINDOWS)
  return platform::wideToUtf8(text);
#else
  return std::wstring_convert<std::codecvt_utf8<wchar_t>>{}.to_bytes(text.data(), text.data() + text.size());
#endif
}

std::string number(Value v, std::string_view unit, int precision) {
  if (!v || !std::isfinite(*v)) return "—";
  char buf[64];
  auto [end, error] = std::to_chars(buf, buf + sizeof(buf), *v, std::chars_format::fixed, precision);
  if (error != std::errc{}) return "—";
  return std::string(buf, end) + (unit.empty() || unit == "%" ? "" : " ") + std::string(unit);
}

// Keep each device together. Use its expanded height when balancing the
// columns so folding a card doesn't move other devices across the page.
std::vector<std::vector<int>> hardwareColumns(const HardwareView& view, int width) {
  constexpr int minWidth = 320, gap = 14;
  const int count = static_cast<int>(view.sections.size());
  const int columns = std::min(count, std::max(1, (width + gap) / (minWidth + gap)));
  std::vector<std::vector<int>> layout(columns);
  std::vector<int> heights(columns);
  for (int i = 0; i < count; ++i) {
    auto shortest = std::min_element(heights.begin(), heights.end());
    layout[shortest - heights.begin()].push_back(i);
    *shortest += 3;  // Heading, padding and card spacing in field rows.
    for (const auto& field : view.sections[i].fields) {
      if (view.details || !field.detail) ++*shortest;
    }
  }
  return layout;
}

namespace {
Json hardware(Json& header, const HardwareView& view, int width) {
  tool(header, view.details ? "Summary" : "Details", "details");
  tool(header, "Refresh", "refresh");
  if (view.refreshing) header["status"] = "Detecting hardware…";
  auto out = group("row");
  for (const auto& indices : hardwareColumns(view, width)) {
    auto column = group();
    for (int i : indices) {
      const auto& h = view.sections[i];
      auto item = group("hardware", utf8(h.label));
      item["detail"] = utf8(h.name);
      item["action"] = "section " + std::to_string(i);
      item["selected"] = i == view.selected;
      item["folded"] = h.collapsed;
      if (!h.collapsed) {
        for (const auto& f : h.fields)
          if (!f.detail || view.details) field(item, utf8(f.label), utf8(f.value));
      }
      add(column, std::move(item));
    }
    add(out, std::move(column));
  }
  return out;
}

Json processes(Json& header, const ProcessView& p) {
  auto out = group();
  header["query"] = p.query;
  tool(header, p.onlyGpuProcesses() ? "Include CPU" : "GPU only", "filter");
  tool(header, p.paused ? "Resume" : "Pause", "space");
  tool(header, p.pinned ? "Unpin" : "Pin", "pin");
  tool(header, "Previous", "pgup");
  tool(header, "Next", "pgdn");
  std::vector<std::string> names{"Process", "PID", "Device", "CPU %", "RAM MiB", "GPU %", "VRAM MiB", "GTT MiB"};
  const std::vector<std::string> actions{"name", "", "", "cpu", "ram", "gpu-sort", "vram", ""};
  using C = Command;
  int column = p.sort == C::SortProcessName ? 0 : p.sort == C::SortCpu ? 3 : p.sort == C::SortRam ? 4 :
               p.sort == C::SortGpu ? 5 : 6;
  names[column] += p.descending ? " ↓" : " ↑";
  auto list = table(std::to_string(p.visiblePids) + " processes", names);
  list["sort"] = actions;
  const int total = static_cast<int>(p.visible.size());
  const int first = std::clamp(p.selected - 10, 0, std::max(0, total - 22));
  if (!total) list["detail"] = p.sampled ? "No matching processes" : "Collecting processes…";
  else list["detail"] = std::to_string(first + 1) + "–" + std::to_string(std::min(first + 22, total)) + " of " +
                        std::to_string(total) + " rows";
  for (int i = first; i < std::min(first + 22, total); ++i) {
    const auto& r = p.rows[p.visible[i]];
    const auto mib = [](Value v) { return v ? number(*v * 1024, {}, 0) : "—"; };
    auto name = (r.lifetime() == p.pinned ? "★ " : "") + r.name;
    list["rows"].push_back({name, std::to_string(r.pid), r.gpuIndex ? "GPU " + std::to_string(*r.gpuIndex) : "CPU",
        number(r.cpuPct), number(r.ramBytes / 1048576., {}, 0), number(r.gpuUtilPct), mib(r.vramUsedGiB), mib(r.gttUsedGiB)});
    list["links"].push_back({"process " + processId(r)});
  }
  list["highlight"] = p.selected - first;
  add(out, std::move(list));
  if (p.details && !p.visible.empty()) {
    const auto& r = p.rows[p.visible[p.selected]];
    auto detail = group("card", r.name);
    field(detail, "Command", r.cmdline);
    if (auto it = p.inference.find(r.pid); it != p.inference.end()) {
      field(detail, it->second.engine, it->second.model);
      field(detail, "Generation", number(it->second.generation, "tok/s"));
    }
    if (auto it = p.history.find(r.key()); it != p.history.end()) {
      auto utilization = group("metric", r.gpuIndex ? "GPU usage" : "CPU usage");
      auto values = Json::array();
      for (auto v : it->second.utilization.values()) values.push_back(v / 100);
      utilization["plot"] = {{"values", values}};
      add(detail, std::move(utilization));
    }
    add(out, std::move(detail));
  }
  return out;
}

Json benchmarks(Json& header, const TuiState& state) {
  auto& b = state.benchmarks;
  std::lock_guard lock(b.mutex);
  if (b.detecting || state.hardware.refreshing) return group("card", "Detecting hardware and compute backends…");
  auto out = group();
  auto categories = group("toolbar");
  for (auto category : bench::categories) {
    if (category == BenchCategory::Projections) {
      add(out, std::move(categories));
      categories = group("toolbar");
    }
    std::string name = category == BenchCategory::Basic ? "Basic tests" :
                       category == BenchCategory::Inference ? "Inference shapes" :
                       category == BenchCategory::Projections ? "Projections" :
                       category == BenchCategory::Streaming ? "Streaming" :
                       category == BenchCategory::Attention ? "KV attention" :
                       category == BenchCategory::Blocks ? "Decoder blocks" :
                       "Memory scaling";
    tool(categories, (category == b.category ? "✓ " : "") + name, "category " + std::string(bench::categoryKey(category)));
  }
  if (!b.active) {
    tool(header, "Run suite", "suite");
    tool(header, b.details ? "Summary" : "Details", "details");
    if (b.canExport()) tool(header, "Export HTML", "report");
  } else {
    const auto& active = b.devices[b.active->device];
    header["status"] = active.label + "   " + active.tests[b.active->test].title + "   " +
                       std::to_string(b.completed) + "/" + std::to_string(b.total);
    tool(header, b.stopping ? "Stopping…" : "Stop", "stop");
  }
  if (!b.notice.empty()) header["message"] = utf8(b.notice);
  add(out, std::move(categories));
  const benchgrid::Table layout(b);
  if (layout.rows.empty()) add(out, group("card", "No tests available. Open Details to check backend availability."));
  for (const auto& row : layout.rows) {
    const auto& d = b.devices[row.device];
    const auto& columns = layout.columns[row.device];
    if (row.cells.empty()) {
      std::vector<std::string> names{"Test", "Unit"};
      for (auto spec : columns) names.push_back(spec->backend + (spec->version.empty() ? "" : " " + spec->version));
      auto grid = table(d.label + "   " + d.name, names);
      grid["folded"] = d.collapsed;
      grid["action"] = "collapse " + std::to_string(row.device);
      grid["selected"] = !b.categoryFocus && b.selected == BenchCursor{row.device, -1};
      add(out, std::move(grid));
      continue;
    }
    auto& grid = out["children"].back();
    const auto metric = d.tests[row.cells.front()].spec.metric;
    for (int direction = 0; direction <= bench::describe(metric).bidirectional(); ++direction) {
      auto measure = benchgrid::measurement(metric, direction, false);
      auto values = Json::array({utf8(measure.name), utf8(measure.unit)});
      auto actions = Json::array({"", ""});
      for (auto spec : columns) {
        auto it = std::find_if(row.cells.begin(), row.cells.end(), [&](int i) {
          return d.tests[i].spec.backend == spec->backend;
        });
        if (it == row.cells.end()) {
          values.push_back("—");
          actions.push_back("");
          continue;
        }
        auto& test = d.tests[*it];
        const BenchCursor cursor{row.device, *it};
        auto text = utf8(benchgrid::valueText(test, measure.divisor, direction));
        if (test.available && !test.result) text = b.active == cursor ? "Running…" : "Run";
        if (!b.categoryFocus && b.selected == cursor) {
          text = "› " + text;
          grid["highlight"] = grid["rows"].size();
        }
        values.push_back(text);
        actions.push_back(test.available && !b.active ? "run " + std::to_string(row.device) + " " + std::to_string(*it) : "");
        if (!direction && (b.details || (test.result && !test.result->ok))) {
          auto info = test.result ? test.result->summary : test.unavailableReason;
          if (!info.empty()) field(grid, test.title, info);
        }
      }
      grid["rows"].push_back(std::move(values));
      grid["links"].push_back(std::move(actions));
    }
  }
  if (layout.emulated) field(out, "*", "Emulated precision");
  return out;
}

Json settings(Json& header, const TuiState& s) {
  tool(header, "Cancel", "back");
  tool(header, "Defaults", "defaults");
  tool(header, "Save", "save");
  if (s.screen == Screen::Config) tool(header, "Copy AI prompt", "copy");
  if (s.settingsSaveFailed) header["message"] = "Could not save " + Config::path();
  auto out = group();
  auto rows = dashboard::settingsRows(s);
  std::wstring last;
  for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
    auto& r = rows[i];
    if (last != r.section || out["children"].empty()) {
      add(out, group("card", utf8(r.section)));
      last = r.section;
    }
    auto item = group("setting", utf8(r.name));
    item["value"] = r.available ? utf8(r.value) : "N/A";
    item["selected"] = i == s.configSel;
    if (r.textField >= 0) {
      item["action"] = "edit " + std::to_string(r.textField);
      item["editing"] = s.inferenceEditing && i == s.configSel;
      if (r.value == L"—") item["value"] = "";
    } else if (r.available) {
      item["action"] = "change " + std::to_string(i);
      if (r.value.starts_with(L"[")) item["value"] = utf8(r.value.substr(4));
      else tool(item, "−", "decrease " + std::to_string(i));
    }
    add(out["children"].back(), std::move(item));
  }
  return out;
}

Json help(int width) {
  auto out = group(width > 880 ? "row" : "column");
  auto keys = group("card", "AI-Z " AIZ_VERSION " (Experimental)");
  field(keys, "1 – 4, 6, 7", "Open a dashboard");
  field(keys, "5", "Cycle custom views");
  field(keys, "Tab", "Cycle GPUs on supported pages");
  field(keys, "V", "Configure this view");
  field(keys, "S / Esc", "Save / cancel changes");
  field(keys, "Space", "Pause or resume the active view");
  field(keys, "T / M", "Cycle presets / CPU meters");
  field(keys, "← →", "Inspect a paused timeline or switch servers");
  field(keys, "[  ]  0", "Zoom out, zoom in or reset");
  field(keys, "+ / −", "Change the sampling rate");
  field(keys, "F5   /", "Open Processes, then search");
  field(keys, "G / P", "Filter GPU processes / pin selection");
  field(keys, "F3   1 / 2", "Run suite / export HTML in Benchmarks");
  field(keys, "F10 / Q", "Quit AI-Z");
  add(out, std::move(keys));
  auto cli = group("card", "Terminal commands");
  for (auto p : cli::params) field(cli, "ai-z " + std::string(p.syntax), std::string(p.hint));
  for (auto p : cli::reports) field(cli, "ai-z " + std::string(p.syntax), std::string(p.hint));
  add(out, std::move(cli));
  return out;
}
}  // namespace

Json page(const TuiState& s, const Config& cfg, int width) {
  using S = Screen;
  static const std::map<S, const char*> keys = {
    {S::Overview,"1"}, {S::Timelines,"2"}, {S::Dmon,"3"}, {S::Custom,"4"}, {S::CustomPreview,"4"},
    {S::CustomPicker,"4"}, {S::Llm,"6"}, {S::MemoryMap,"7"}, {S::Processes,"F5"}, {S::Config,"F4"},
    {S::ViewSettings,"settings"}, {S::Help,"F1"}, {S::Hardware,"F2"}, {S::Benchmarks,"F3"}};
  const auto id = keys.at(s.screen);
  const bool custom = s.screen == S::Custom || s.screen == S::CustomPreview;
  Json header{{"page",id}, {"tick",s.tick}, {"configure", s.screen == S::Overview ||
        s.screen == S::Timelines || s.screen == S::Dmon || s.screen == S::Custom || isInferenceDashboard(s.screen)}};
  if ((s.screen == S::Overview || s.screen == S::Timelines || s.screen == S::Dmon ||
       s.screen == S::Processes || isInferenceDashboard(s.screen) || isBarsView(s, cfg)) && s.gpuDeviceNames.size() > 1) {
    header["gpus"] = s.gpuDeviceNames;
    header["gpu"] = s.processes.device.value_or(-1) + 1;
  }
  if (custom) {
    tool(header, "Custom views", "menu");
    tool(header, "Next view", "5");
  }
  Json body;
  if (s.editingSettings()) body = settings(header, s);
  else if (s.screen == S::Timelines || isBarsView(s, cfg)) body = monitoring(header, s, cfg, width);
  else if (isCustomDashboard(s.screen)) body = dashboardView(header, s, cfg, width);
  else if (isInferenceDashboard(s.screen)) body = inferenceView(header, s, cfg, width);
  else if (s.screen == S::Processes) body = processes(header, s.processes);
  else if (s.screen == S::Benchmarks) body = benchmarks(header, s);
  else if (s.screen == S::Hardware) body = hardware(header, s.hardware, width);
  else if (s.screen == S::CustomPicker) {
    tool(header, "Refresh", "refresh");
    tool(header, "Copy AI prompt", "copy");
    body = group();
    header["picker"] = true;
    for (int i = 0; i < static_cast<int>(s.customViews.size()); ++i) {
      const auto& v = s.customViews[i];
      auto item = group("card", v.title);
      item["detail"] = !v.available() ? v.error : v.bundled ? "Bundled" : "User dashboard";
      item["selected"] = i == s.customViewSel;
      if (v.available()) tool(item, "Open", "choose " + std::to_string(i));
      add(body, std::move(item));
    }
    if (s.customImportPending) header["status"] = "Importing dashboard…";
  } else body = help(width);
  header["root"] = std::move(body);
  return header;
}
}  // namespace aiz::desktop
