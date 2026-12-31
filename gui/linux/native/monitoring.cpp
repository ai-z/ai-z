// SPDX-License-Identifier: MIT
#include "model.h"
#include "dmon_columns.h"

#include <algorithm>
#include <cmath>

namespace aiz::desktop {
namespace {
using dashboard::Binding;
using M = ViewMetric;
using W = ViewWidget;

const char* color(M metric) {
  static const auto colors = [] { Config c; c.colorTheme = ColorTheme::Colorful; return c; }();
  switch (metricAccent(colors, metric)) {
    case Style::Incoming: return "read";
    case Style::Outgoing: return "write";
    case Style::Inference: return "gen";
    case Style::Cpu: return "cpu";
    case Style::Memory: return "memory";
    case Style::Thermal: return "hot";
    default: return "gpu";
  }
}

Json chart(const history::Window& window, const Config& cfg, const DashboardSeries& series,
           double scale, const DashboardSeries* overlay = nullptr) {
  const auto p = history::project(window, series, cfg.timelineAgg, overlay);
  const auto scaled = [scale](const std::vector<history::Column>& columns) {
    auto values = Json::array();
    for (auto& c : columns) {
      if (std::isfinite(c.value)) values.push_back(std::clamp(c.value / scale, 0., 1.));
      else values.push_back(nullptr);
    }
    return values;
  };
  Json result{{"values", scaled(p.columns)}, {"upper", scaled(p.upper)}};
  if (!window.ticks.empty()) result["cursor"] = window.ticks[window.cursor].last;
  if (p.count) {
    result["summary"] = "Average " + number(p.sum / p.count) + "    Scale 0–" + number(scale);
    if (cfg.showPeakValues) result["summary"] = result["summary"].get<std::string>() + "    Peak " + number(p.peak);
  }
  return result;
}

Json meter(Value used, double total) {
  return {{"bar", true}, {"values", Json::array({used && total > 0 ? Json(*used / total) : Json(nullptr)})}};
}

std::string amount(Value used, Value total) {
  return number(used) + " / " + number(total) + " GiB";
}

Json dmonTable(const TuiState& state, const Config& cfg, const ViewNode& node) {
  const bool overview = state.screen == Screen::Overview;
  const auto focus = state.dmonFocus();
  const auto& samples = state.dmon.samples;
  const int count = focus ? 1 : static_cast<int>(state.customGpuCount);
  auto result = table("DMON", {"Time", "GPU"});
  if (!count || samples.empty()) {
    result["detail"] = count ? "Waiting for GPU samples" : "No GPUs detected";
    return result;
  }
  const int limit = overview ? 16 : state.screen == Screen::Dmon ? dmonRows : node.height;
  const int total = static_cast<int>(samples.size()) * count;
  const int end = std::clamp(total - state.dmon.rowsBack, std::min(total, limit), total);
  std::vector<int> indices;
  auto fields = dmon::dashboardColumns(node.dmonGroups, {}, cfg.fahrenheit);
  for (int i = 0; i < static_cast<int>(fields.size()); ++i) {
    if ((!node.dmonVisible.empty() && !node.dmonVisible[i]) || !state.dmon.available(fields[i].name, focus)) continue;
    indices.push_back(i);
    auto name = std::string(fields[i].name);
    if (fields[i].unit != "-") name += "\n" + std::string(fields[i].unit);
    result["columns"].push_back(name);
  }
  if (indices.empty()) {
    result["detail"] = "No readings for the selected metrics";
    return result;
  }
  for (int r = std::max(0, end - limit); r < end; ++r) {
    const auto& poll = samples[r / count];
    const auto id = focus.value_or(r % count);
    if (id >= poll.gpus.size()) continue;
    auto row = Json::array({poll.time, std::to_string(id)});
    auto values = dmon::dashboardColumns(node.dmonGroups, poll.gpus[id], cfg.fahrenheit);
    for (int i : indices) row.push_back(values[i].value);
    result["rows"].push_back(std::move(row));
  }
  result["recent"] = end == total ? count : 0;
  if (overview) {
    result["action"] = "3";
    const auto& times = state.customHistory.gpuTimes;
    if (!times.empty()) result["detail"] = std::to_string(times.back().interval.count()) + " ms";
  }
  else result["detail"] = std::to_string(end) + " / " + std::to_string(total) + " rows";
  return result;
}

Json topProcesses(const TuiState& state, const ViewNode& node) {
  const int limit = node.processRows ? node.processRows : 4;
  if (node.type == W::ProcessTable) {
    auto out = table(node.label, {"Process", "PID", "CPU %", "RAM MiB"});
    const auto& list = node.sortByRam ? state.customRamProcesses : state.customCpuProcesses;
    for (const auto& p : list) {
      out["rows"].push_back({p.name, std::to_string(p.pid), number(p.cpuPct), number(p.ramBytes / 1048576.)});
      if (static_cast<int>(out["rows"].size()) >= limit) break;
    }
    return out;
  }
  auto out = table(node.label, {"GPU", "PID", "GPU % ↓", "VRAM MiB", "Process"});
  out["action"] = "F5";
  auto focus = state.screen == Screen::Overview ? state.selectedGpu() : std::nullopt;
  std::vector<const ProcessEntry*> rows;
  for (const auto& p : state.customGpuProcesses)
    if (p.gpuIndex && (!focus || *p.gpuIndex == static_cast<int>(*focus))) rows.push_back(&p);
  const auto end = rows.begin() + std::min<std::size_t>(limit, rows.size());
  std::partial_sort(rows.begin(), end, rows.end(), [](auto a, auto b) {
    if (a->gpuUtilPct != b->gpuUtilPct) return a->gpuUtilPct > b->gpuUtilPct;
    if (a->vramUsedGiB != b->vramUsedGiB) return a->vramUsedGiB > b->vramUsedGiB;
    return a->key() < b->key();
  });
  for (auto it = rows.begin(); it != end; ++it) {
    const auto& p = **it;
    out["rows"].push_back({std::to_string(*p.gpuIndex), std::to_string(p.pid), number(p.gpuUtilPct),
                           p.vramUsedGiB ? number(*p.vramUsedGiB * 1024, {}, 0) : "—", p.name});
  }
  if (rows.empty()) out["detail"] = "No GPU processes reported";
  return out;
}

// Walk the configured dashboard, including repeat bindings. The built-in
// Overview and DMON are definitions from the same library as imported views.
struct Dashboard {
  const TuiState& s;
  const Config& cfg;
  bool overview;
  history::Window window;

  int overviewHeight(M metric) const {
    const int count = s.selectedGpu() ? 1 : static_cast<int>(s.customGpuCount);
    if (metric == M::DiskRead || metric == M::DiskWrite) return count > 2 ? 25 : 46;
    if (metric == M::CpuUsage) return count > 2 ? 42 : 76;
    return count > 2 ? 28 : count == 2 ? 68 : 110;
  }

  Json render(const ViewNode& node, int width, Binding b = {}) const {
    const auto& live = s.latest;
    const auto& history = s.customHistory;
    if (node.type == W::Row || node.type == W::Column) {
      bool row = node.type == W::Row && width >= (overview ? 920 : node.stackBelow * 9);
      auto result = group(row ? "row" : "column", node.label);
      bool inReadings = false;
      for (const auto& child : node.children) {
        auto item = render(child, row ? width / static_cast<int>(node.children.size()) : width, b);
        if (item["kind"] == "column" && item["children"].empty() && item["title"] == "") continue;
        // Present consecutive host readings as one panel in the Overview.
        if (overview && node.type == W::Column && (child.type == W::Timeline || child.type == W::Value)) {
          if (!inReadings) add(result, group("card"));
          item["kind"] = "reading";
          add(result["children"].back(), std::move(item));
          inReadings = true;
        } else {
          add(result, std::move(item));
          inReadings = false;
        }
      }
      return result;
    }
    if (node.type == W::Repeat) {
      auto result = group();
      if (node.children.empty()) return result;
      auto gpu = node.repeat == ViewRepeat::Gpus, server = node.repeat == ViewRepeat::Inference;
      auto count = gpu ? s.customGpuCount : server ? live.inference.size() : live.cpuCores.size();
      if (overview && gpu && count) result["kind"] = "card";
      int cols = std::clamp(width / std::max(1, node.minItemWidth * 9), 1, node.maxColumns);
      int index = 0;
      for (std::size_t i = 0; i < count; ++i) {
        if (overview && gpu && s.selectedGpu() && i != s.selectedGpu()) continue;
        (gpu ? b.gpu : server ? b.llm : b.core) = i;
        auto item = render(node.children.front(), width / cols, b);
        if (overview && gpu) item["kind"] = "reading";
        if (cols == 1) add(result, std::move(item));
        else {
          if (index++ % cols == 0) add(result, group("row"));
          add(result["children"].back(), std::move(item));
        }
      }
      return result;
    }
    if (node.type == W::Dmon) return dmonTable(s, cfg, node);
    if (node.type == W::GpuProcessTable || node.type == W::ProcessTable) return topProcesses(s, node);
    if (node.type == W::InferencePanel) {
      auto servers = group();
      for (const auto& server : live.inference) {
        auto card = group("card", "LLM");
        card["action"] = "6";
        card["detail"] = server.engine + "   " + server.model + (server.pid ? "   PID " + std::to_string(server.pid) : "");
        card["value"] = number(server.generation, "tok/s");
        card["color"] = "gen";
        auto it = history.inference.find(server.id);
        if (it != history.inference.end() && (server.generation || it->second.generation.maximumSeen)) {
          const auto& rate = it->second.generation;
          card["plot"] = chart(window, cfg, rate, dashboardRateScale(rate.maximumSeen));
        }
        field(card, "Active " + number(server.active, {}, 0) + "    Queued " + number(server.queued, {}, 0),
              "Last " + number(server.lastGeneration, "tok/s"));
        if (server.contextSize) field(card, "Context", number(server.contextUsed, {}, 0) + " / " + number(server.contextSize, {}, 0));
        add(servers, std::move(card));
      }
      return servers;
    }
    const auto* gpu = b.gpu < live.gpus.size() ? &live.gpus[b.gpu] : nullptr;
    if (node.type == W::GpuVideoBars) {
      auto bars = group();
      const auto bar = [&](std::string label, M metric) {
        add(bars, render(ViewNode{.type = W::Bar, .label = label, .metric = metric}, width, b));
      };
      if (gpu && gpu->hasCombinedVideoOnly()) bar(intelMediaSource(*gpu) ? "Media" : "Video (VCN)", M::GpuVideo);
      else { bar("Encoder", M::GpuEncoderUsage); bar("Decoder", M::GpuDecoderUsage); }
      return bars;
    }
    auto card = group("card", node.label);
    if (node.type == W::Text) return card;
    M metric = node.metric;
    const DashboardSeries* upper = nullptr;
    if (overview && metric == M::GpuUsage) {
      const auto* h = b.gpu < history.gpus.size() ? &history.gpus[b.gpu] : nullptr;
      auto name = "GPU " + std::to_string(b.gpu);
      if (gpu && showClientActivity(*gpu, h)) {
        metric = M::GpuClientBusy;
        name += " clients";
      } else if (h && cfg.showPcieOverlay) upper = &h->pcieLoad;
      card["title"] = name;
      if (b.gpu < s.gpuDeviceNames.size()) card["detail"] = s.gpuDeviceNames[b.gpu];
      if (gpu) {
        auto free = gpu->vramPercent() ? number(*gpu->vramTotalGiB - *gpu->vramUsedGiB, "GiB free") : "—";
        field(card, "VRAM   " + amount(gpu->vramUsedGiB, gpu->vramTotalGiB), free);
      }
    }
    if (overview && metric == M::CpuUsage && cfg.showCpuHot) {
      upper = &history.hottestCore;
      card["extra"] = "Hottest core  " + utf8(busiestCpu(live));
    }
    auto v = dashboard::readMetric(s, metric, b);
    if (overview && metric == M::RamSummary && live.ram) v.text = ramAmount(live.ram->usedGiB, live.ram->totalGiB, 60);
    if (cfg.fahrenheit && v.unit == "°C" && v.number) {
      v.number = displayTemperature(*v.number, cfg);
      v.unit = "°F";
    }
    card["color"] = color(metric);
    card["value"] = v.text.empty() ? number(v.number, v.unit) : v.text;
    if (node.type == W::Bar) card["plot"] = meter(v.number, 100);
    if (node.type == W::Timeline) {
      if (auto series = dashboard::timelineFor(s, metric, b)) {
        auto scale = isPercentViewMetric(metric) ? 100. : dashboardRateScale(series->maximumSeen);
        if (overview && (metric == M::DiskRead || metric == M::DiskWrite))
          scale = dashboardRateScale(std::max(history.diskRead.maximumSeen, history.diskWrite.maximumSeen));
        card["plot"] = chart(window, cfg, *series, scale, upper);
        card["plot"]["height"] = overview ? overviewHeight(metric)
                                         : std::clamp(node.height * 13, 24, 240);
      }
    }
    return card;
  }
};
}  // namespace

Json dashboardView(Json& header, const TuiState& s, const Config& cfg, int width) {
  auto view = activeCustomView(s, cfg);
  if (!view) return group("card", "Dashboard unavailable");
  const bool overview = s.screen == Screen::Overview;
  if (s.screen == Screen::Dmon) {
    tool(header, "Older", "pgup");
    tool(header, "Newer", "pgdn");
    tool(header, s.dmon.rowsBack ? "Follow live" : "Live", "live");
  }
  if (s.screen == Screen::Custom || s.screen == Screen::CustomPreview) header["title"] = view->title;
  Dashboard d{s, cfg, overview, history::Window(s.customHistory, cfg, std::clamp(width / 4, 120, 600))};
  auto result = d.render(view->layout, width);
  if (s.screen == Screen::Dmon) {
    std::string names;
    for (std::size_t i = 0; i < s.gpuDeviceNames.size(); ++i)
      if (!s.selectedGpu() || s.selectedGpu() == i) names += "GPU " + std::to_string(i) + "   " + s.gpuDeviceNames[i] + "     ";
    result["title"] = names;
  }
  return result;
}

Json monitoring(Json& header, const TuiState& s, const Config& cfg, int width) {
  const bool bars = isBarsView(s, cfg);
  const bool paused = !bars && s.frozen.has_value();
  const auto& data = sampleFor(s);
  const auto& history = data.customHistory;
  const history::Window window(s, cfg, std::clamp(width / 3, 120, 800));
  header["preset"] = static_cast<int>(s.preset);
  if (bars) {
    header["title"] = "H. Bars";
    tool(header, "CPU meters", "meters");
  } else {
    tool(header, paused ? "Resume" : "Pause", "space");
    if (paused) {
      tool(header, "←", "left");
      tool(header, "→", "right");
      if (!window.ticks.empty()) header["status"] = "−" + number(window.ticks[window.cursor].age, "s", 2);
    }
    tool(header, "−", "out");
    tool(header, number(window.seconds, "s", 0), "reset");
    tool(header, "+", "in");
  }
  auto result = group();
  std::map<std::string, std::size_t> devices;
  const auto selected = [&](const DashboardSeries& series, Value live) { return paused ? window.selected(series) : live; };
  for (const auto& panel : dashboard::panelsFor(s, cfg)) {
    const auto& device = panel.device;
    if (!devices.contains(device.id)) {
      auto node = group("device", device.id.starts_with("llm:") ? "LLM" : device.id);
      node["detail"] = device.title;
      node["action"] = "fold " + device.id;
      node["folded"] = s.foldedTimelines.contains(device.id);
      node["selected"] = device.id == s.timelineDevice;
      if (device.gpu && *device.gpu < history.gpus.size()) {
        const auto& gpu = data.latest.gpus[*device.gpu];
        const auto& h = history.gpus[*device.gpu];
        auto pct = selected(h.vram, gpu.vramPercent());
        if (gpu.vramTotalGiB && pct) field(node, "VRAM", amount(*pct * *gpu.vramTotalGiB / 100, gpu.vramTotalGiB));
        auto gen = selected(h.pcieGen, gpu.pcieLinkGen), lanes = selected(h.pcieWidth, gpu.pcieLinkWidth);
        if (gen && lanes) field(node, "PCIe", "Gen " + number(gen, {}, 0) + " ×" + number(lanes, {}, 0));
        if (auto rx = selected(h.pcieRx, gpu.pcieRxMBps)) field(node, "RX", number(rx, "MiB/s"));
        if (auto tx = selected(h.pcieTx, gpu.pcieTxMBps)) field(node, "TX", number(tx, "MiB/s"));
      } else if (device.id == "CPU" && data.latest.ram) {
        const auto& ram = *data.latest.ram;
        auto used = selected(history.ramUsedGiB, ram.usedGiB), total = selected(history.ramTotalGiB, ram.totalGiB);
        if (used && total) field(node, "RAM", ramAmount(*used, *total, 30));
      }
      devices[device.id] = result["children"].size();
      add(result, std::move(node));
    }
    auto& node = result["children"][devices[device.id]];
    if (s.foldedTimelines.contains(device.id)) continue;
    auto metric = group("metric", panel.title);
    auto value = panel.series ? selected(*panel.series, panel.value) : panel.value;
    if (value && panel.unit == "F") value = displayTemperature(*value, cfg);
    metric["value"] = value ? number(value, panel.unit) : panel.missing;
    metric["color"] = panel.title == "SM" ? "read" : color(panel.metric);
    metric["detail"] = panel.note.empty() ? (paused ? "" : panel.context) : panel.note;
    auto scale = dashboard::chartMaximum(panel);
    if (bars) {
      metric["plot"] = meter(panel.value, scale);
      metric["extra"] = "Scale " + number(scale, panel.unit);
    } else if (panel.series) {
      metric["plot"] = chart(window, cfg, *panel.series, scale, panel.overlay);
      metric["plot"]["inspect"] = true;
      metric["plot"]["height"] = cfg.compactGraphs ? 24 : 50;
      if (panel.overlay) {
        bool cpu = panel.metric == M::CpuUsage;
        bool estimate = paused && panel.overlayEstimates ? window.selected(*panel.overlayEstimates).value_or(0) > 0 : panel.overlayEstimated;
        auto v = selected(*panel.overlay, panel.overlayValue);
        metric["extra"] = (cpu ? "Hottest core  "s : "PCIe  "s) + (estimate ? "~" : "") + number(v, "%");
      }
    }
    add(node, std::move(metric));
  }
  if (bars && cfg.showCpuBars && s.cpuMeters != CpuMeters::Compact && devices.contains("CPU")) {
    auto& cpu = result["children"][devices["CPU"]];
    auto cores = s.latest.cpuCores;
    if (s.cpuMeters == CpuMeters::Busiest && cores.size() > 4) {
      std::stable_sort(cores.begin(), cores.end(), [](auto& a, auto& b) { return a.busyPct > b.busyPct; });
      cores.resize(4);
    }
    if (!s.foldedTimelines.contains("CPU")) {
      int perRow = std::clamp(width / 220, 1, 6);
      for (std::size_t i = 0; i < cores.size(); ++i) {
        if (i % perRow == 0) add(cpu, group("row"));
        add(cpu["children"].back(), {{"kind","metric"}, {"title","#" + std::to_string(cores[i].index)},
            {"color","cpu"}, {"value",number(cores[i].busyPct, "%", 0)}, {"plot",meter(cores[i].busyPct, 100)}});
      }
    }
  }
  if (devices.empty()) add(result, group("card", "No readings available for this preset"));
  return result;
}

namespace {
void memoryDetails(Json& out, const ModelMemory& mem) {
  using Kind = ModelMemory::Kind;
  if (!mem.models.empty()) {
    auto models = table("Model memory", {"Model", "Status", "VRAM / GPU", "Host weights", "Loads", "Unloads"});
    for (const auto& m : mem.models) {
      std::string status = m.parked.value_or(false) ? "Parked" : !m.serving ? "—" : *m.serving ? "Serving" : "Inactive";
      models["rows"].push_back({m.name, status, number(m.vramPerGpuGiB, "GiB"), number(m.hostWeightsGiB, "GiB"),
                               number(m.loads, {}, 0), number(m.unloads, {}, 0)});
    }
    add(out, std::move(models));
  }
  if (!mem.buffers.empty()) {
    auto buffers = table("Model buffers", {"Backend", "Weights", "KV cache", "Compute", "Output"});
    for (const auto& [name, parts] : mem.buffers) {
      auto row = Json::array({name});
      for (auto kind : {Kind::Weights, Kind::Kv, Kind::Compute, Kind::Output})
        row.push_back(parts.contains(kind) ? number(parts.at(kind), "GiB", 3) : "—");
      buffers["rows"].push_back(std::move(row));
    }
    add(out, std::move(buffers));
  }
  if (mem.offloaded || !mem.layers.empty()) {
    auto layers = group("card", "Layer placement");
    if (mem.offloaded) layers["detail"] = std::to_string(mem.offloaded->first) + " / " +
        std::to_string(mem.offloaded->second) + " offloaded";
    for (auto it = mem.layers.begin(); it != mem.layers.end();) {
      auto [start, name] = *it;
      auto last = start;
      while (++it != mem.layers.end() && it->first == last + 1 && it->second == name) ++last;
      field(layers, name, std::to_string(start) + (start == last ? "" : "–" + std::to_string(last)));
    }
    add(out, std::move(layers));
  }
  if (!mem.events.empty()) {
    static constexpr const char* labels[] = {"Weights", "KV cache", "Compute", "Output", "Loading", "Ready", "Unloaded"};
    auto events = group("card", "Memory reports");
    for (auto it = mem.events.rbegin(); it != mem.events.rend(); ++it)
      field(events, it->backend + "  " + labels[static_cast<int>(it->kind)], it->gib ? number(it->gib, "GiB", 3) : "");
    add(out, std::move(events));
  }
}
}  // namespace

Json inferenceView(Json& header, const TuiState& s, const Config& cfg, int width) {
  const auto& data = s.llmFrozen ? *s.llmFrozen : static_cast<const DashboardSample&>(s);
  const auto& live = data.latest;
  const auto& h = data.customHistory;
  const auto& servers = live.inference;
  const bool memory = s.screen == Screen::MemoryMap;
  const history::Window window(h, cfg, std::clamp(width / 4, 100, 600));
  auto out = group();
  if (servers.size() > 1) {
    tool(header, "← Server", "left");
    tool(header, "Server →", "right");
  }
  if (memory || !servers.empty()) tool(header, s.llmFrozen ? "Resume" : "Pause", "space");
  const InferenceTelemetry* selected = servers.empty() ? nullptr : &servers.front();
  for (const auto& server : servers) if (server.id == s.llmServer) selected = &server;
  const ServerMemoryUsage* pid = nullptr;
  if (selected) {
    const auto& server = *selected;
    auto it = data.serverMemory.find({server.pid, server.startTicks});
    if (it != data.serverMemory.end()) pid = &it->second;
    auto title = group("card", server.engine);
    title["detail"] = server.model;
    title["value"] = server.pid ? "PID " + std::to_string(server.pid) : server.address;
    add(out, std::move(title));
    const auto rates = h.inference.find(server.id);
    const auto series = rates == h.inference.end() ? nullptr : &rates->second;
    const auto row = width > 740 ? "row" : "column";
    if (!memory) {
      auto throughput = group(row);
      const auto rate = [&](std::string label, Value now, Value last, const DashboardSeries* history) {
        auto card = group("card", label);
        card["value"] = number(now, "tok/s");
        card["color"] = "gen";
        if (history) {
          card["plot"] = chart(window, cfg, *history, dashboardRateScale(history->maximumSeen));
          card["plot"]["height"] = 92;
        }
        field(card, "Last", number(last, "tok/s"));
        add(throughput, std::move(card));
      };
      rate("Generation", server.generation, server.lastGeneration, series ? &series->generation : nullptr);
      rate("Prefill", server.prompt, server.lastPrompt, series ? &series->prompt : nullptr);
      add(out, std::move(throughput));
    }
    auto stats = group(row);
    auto cache = group("card", "KV cache");
    cache["detail"] = server.kvType;
    cache["value"] = number(server.kvPct, "%");
    cache["color"] = "memory";
    if (server.kvPct) cache["plot"] = meter(server.kvPct, 100);
    if (server.contextSize) field(cache, "Context", number(server.contextUsed, {}, 0) + " / " + number(server.contextSize, {}, 0));
    if (server.modelLimit) field(cache, "Context limit", number(server.modelLimit, "tokens", 0));
    if (server.kvMaxGiB) field(cache, "KV capacity per GPU", number(server.kvMaxGiB, "GiB"));
    if (server.kvMaxTokens) field(cache, "KV capacity", number(server.kvMaxTokens, "tokens", 0));
    if (!memory) {
      field(cache, "Prefix hits", number(server.prefixHitPct, "%"));
      field(cache, "Draft accepted", number(server.draftAcceptedPct, "%"));
    }
    add(stats, std::move(cache));
    if (!memory) {
      auto latency = group("card", "Mean latency");
      field(latency, "First token", number(server.meanFirstMs, "ms"));
      field(latency, "Inter-token", number(server.meanTokenMs, "ms"));
      field(latency, "Queue wait", number(server.meanQueueMs, "ms"));
      field(latency, "Request", number(server.meanRequestMs, "ms"));
      if (server.ttftMs) field(latency, "Latest first token", number(server.ttftMs, "ms"));
      add(stats, std::move(latency));
      auto totals = group("card", "Requests");
      field(totals, "Active / queued", number(server.active, {}, 0) + " / " + number(server.queued, {}, 0));
      field(totals, "Completed", number(server.requests, {}, 0));
      field(totals, "Preemptions", number(server.preemptions, {}, 0));
      field(totals, "Input / output tokens", number(server.promptTokens, {}, 0) + " / " + number(server.outputTokens, {}, 0));
      add(stats, std::move(totals));
    }
    add(out, std::move(stats));
  } else {
    auto empty = group("card", cfg.inference.enabled ? "No inference server detected" : "Inference monitoring is disabled");
    field(empty, "Start a local server or configure an inference endpoint.", "");
    tool(empty, "Inference settings", "configure");
    add(out, std::move(empty));
  }
  auto local = group("card", memory ? "Local RAM and VRAM" : "Local GPUs");
  const auto localRow = [&](std::string label, Value used, Value total, Value process,
                            Value activity, const DashboardSeries* series, std::string tone) {
    auto node = group("metric", label);
    node["color"] = tone;
    node["value"] = memory ? amount(used, total) : number(activity, "%");
    if (memory && used && total && *total >= *used) node["detail"] = number(*total - *used, "GiB free");
    if (memory && selected && selected->pid)
      node["extra"] = "PID " + std::to_string(selected->pid) + "   " + number(process, "GiB");
    if (!memory) node["detail"] = "VRAM   " + amount(used, total);
    if (series) node["plot"] = chart(window, cfg, *series, 100);
    add(local, std::move(node));
  };
  if (memory && live.ram)
    localRow("RAM", live.ram->usedGiB, live.ram->totalGiB, pid ? Value(pid->ramGiB) : Value{}, {}, &h.ram, "cpu");
  for (std::size_t i = 0; i < live.gpus.size(); ++i) {
    if (s.selectedGpu() && s.selectedGpu() != i) continue;
    const auto& g = live.gpus[i];
    Value used;
    if (pid && pid->vramGiB.contains(i)) used = pid->vramGiB.at(i);
    auto name = "GPU " + std::to_string(i);
    if (i < s.gpuDeviceNames.size()) name += "   " + s.gpuDeviceNames[i];
    localRow(name, g.vramUsedGiB, g.vramTotalGiB, used, g.utilPct,
             i < h.gpus.size() ? (memory ? &h.gpus[i].vram : &h.gpus[i].usage) : nullptr, "gpu");
  }
  if (!local["children"].empty()) add(out, std::move(local));
  if (memory && selected) memoryDetails(out, selected->memory);
  return out;
}
}  // namespace aiz::desktop
