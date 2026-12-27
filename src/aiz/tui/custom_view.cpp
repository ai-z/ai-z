#include <aiz/tui/custom_view.h>
#include "../dmon_columns.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <utility>

namespace aiz {
namespace {

using Json = nlohmann::json;
constexpr int kMaxJsonDepth = 32;
constexpr int kMaxLayoutDepth = 10;
constexpr int kMaxNodes = 128;

struct MetricInfo {
  std::string_view name;
  ViewMetric metric;
  bool percent = false;
  bool history = false;
  ViewRepeat scope = ViewRepeat::None;
};

constexpr MetricInfo kMetrics[] = {
  {"llm.engine", ViewMetric::LlmEngine},
  {"llm.model", ViewMetric::LlmModel},
  {"llm.source", ViewMetric::LlmSource},
  {"llm.generation", ViewMetric::LlmGeneration, false, true},
  {"llm.prompt", ViewMetric::LlmPrompt, false, true},
  {"llm.lastGeneration", ViewMetric::LlmLastGeneration},
  {"llm.lastPrompt", ViewMetric::LlmLastPrompt},
  {"llm.active", ViewMetric::LlmActive},
  {"llm.queued", ViewMetric::LlmQueued},
  {"llm.kv.usage", ViewMetric::LlmKv, true},
  {"llm.ttft", ViewMetric::LlmTtft},
  {"llm.context.used", ViewMetric::LlmContextUsed},
  {"llm.context.size", ViewMetric::LlmContextSize},
  {"cpu.usage", ViewMetric::CpuUsage, true, true},
  {"cpu.hottestCore", ViewMetric::CpuHottestCore, true, true},
  {"cpu.core.usage", ViewMetric::CpuCoreUsage, true, false, ViewRepeat::CpuCores},
  {"cpu.core.id", ViewMetric::CpuCoreId, false, false, ViewRepeat::CpuCores},
  {"cpu.name", ViewMetric::CpuName},
  {"cpu.temperature", ViewMetric::CpuTemperature},
  {"ram.usage", ViewMetric::RamUsage, true, true},
  {"ram.summary", ViewMetric::RamSummary},
  {"gpu.usage", ViewMetric::GpuUsage, true, true},
  {"gpu.power", ViewMetric::GpuPower, false, true},
  {"gpu.vram.usage", ViewMetric::GpuVramUsage, true},
  {"gpu.vram.used", ViewMetric::GpuVramUsed},
  {"gpu.vram.total", ViewMetric::GpuVramTotal},
  {"gpu.index", ViewMetric::GpuIndex, false, false, ViewRepeat::Gpus},
  {"gpu.name", ViewMetric::GpuName},
  {"gpu.temperature", ViewMetric::GpuTemperature},
  {"gpu.clock", ViewMetric::GpuClock},
  {"gpu.memory.activity", ViewMetric::GpuMemoryActivity, true, true},
  {"gpu.encoder.usage", ViewMetric::GpuEncoderUsage, true, true},
  {"gpu.decoder.usage", ViewMetric::GpuDecoderUsage, true, true},
  {"gpu.memory.clock", ViewMetric::GpuMemoryClock, false, true},
  {"gpu.temperature.hotspot", ViewMetric::GpuHotspot, false, true},
  {"gpu.temperature.memory", ViewMetric::GpuMemTemp, false, true},
  {"gpu.power.limit", ViewMetric::GpuPowerLimit},
  {"gpu.voltage", ViewMetric::GpuVoltage, false, true},
  {"gpu.fan.rpm", ViewMetric::GpuFanRpm, false, true},
  {"gpu.fan.usage", ViewMetric::GpuFanPct, true, true},
  {"gpu.gtt.used", ViewMetric::GpuGttUsed, false, true},
  {"gpu.gtt.total", ViewMetric::GpuGttTotal},
  {"gpu.video.activity", ViewMetric::GpuVideo, true, true},
  {"gpu.compute.usage", ViewMetric::GpuCompute, true, true},
  {"gpu.clients.usage", ViewMetric::GpuClientBusy, true, true},
  {"gpu.render.usage", ViewMetric::GpuRender, true, true},
  {"gpu.copy.usage", ViewMetric::GpuCopy, true, true},
  {"gpu.media.enhancement", ViewMetric::GpuMediaEnhancement, true, true},
  {"gpu.3d.usage", ViewMetric::GpuThreeD, true, true},
  {"gpu.eu.active", ViewMetric::GpuEuActive, true, true},
  {"gpu.eu.stall", ViewMetric::GpuEuStall, true, true},
  {"gpu.eu.idle", ViewMetric::GpuEuIdle, true, true},
  {"gpu.memory.read", ViewMetric::GpuMemoryRead, false, true},
  {"gpu.memory.write", ViewMetric::GpuMemoryWrite, false, true},
  {"gpu.memory.bandwidth", ViewMetric::GpuMemoryBandwidth, true, true},
  {"gpu.xelink.rx", ViewMetric::GpuXeRx, false, true},
  {"gpu.xelink.tx", ViewMetric::GpuXeTx, false, true},
  {"gpu.power.package", ViewMetric::GpuPackagePower, false, true},
  {"gpu.energy.package", ViewMetric::GpuPackageEnergy},
  {"gpu.power.burst", ViewMetric::GpuBurst},
  {"gpu.power.peak", ViewMetric::GpuPeak},
  {"gpu.power.max_limit", ViewMetric::GpuMaxLimit},
  {"gpu.vram.free", ViewMetric::GpuVramFree},
  {"gpu.temperature.board", ViewMetric::GpuBoardTemp, false, true},
  {"gpu.temperature.regulator", ViewMetric::GpuRegulatorTemp, false, true},
  {"gpu.throttle.reason", ViewMetric::GpuThrottleReason},
  {"gpu.memory.offline", ViewMetric::GpuOfflinePages},
  {"gpu.ecc.enabled", ViewMetric::GpuEccEnabled},
  {"gpu.health", ViewMetric::GpuHealth},
  {"gpu.throttled", ViewMetric::GpuThrottled},
  {"gpu.ecc.correctable", ViewMetric::GpuEccCorrected},
  {"gpu.ecc.uncorrectable", ViewMetric::GpuEccUncorrected},
  {"gpu.ecc.deferred", ViewMetric::GpuEccDeferred},
  {"gpu.pcie.rx", ViewMetric::GpuPcieRx, false, true},
  {"gpu.pcie.tx", ViewMetric::GpuPcieTx, false, true},
  {"gpu.pcie.link", ViewMetric::GpuPcieLink},
  {"gpu.pcie.capacity", ViewMetric::GpuPcieCapacity},
  {"gpu.pcie.total", ViewMetric::GpuPcieTotal, false, true},
  {"gpu.pcie.status", ViewMetric::GpuPcieStatus},
  {"disk.read", ViewMetric::DiskRead, false, true},
  {"disk.write", ViewMetric::DiskWrite, false, true},
  {"network.rx", ViewMetric::NetworkRx, false, true},
  {"network.tx", ViewMetric::NetworkTx, false, true},
};

#include "view_presets.inc"

[[noreturn]] void invalid(const std::string& path, std::string_view detail) {
  throw std::invalid_argument(path + ": " + std::string(detail));
}

void fields(const Json& object, const std::string& path, std::initializer_list<std::string_view> allowed) {
  if (!object.is_object()) invalid(path, "expected an object");
  for (auto it = object.begin(); it != object.end(); ++it) {
    if (std::find(allowed.begin(), allowed.end(), it.key()) == allowed.end()) {
      invalid(path, "unknown field " + Json(it.key()).dump());
    }
  }
}

const Json& required(const Json& object, const std::string& path, const char* key) {
  const auto it = object.find(key);
  if (it == object.end()) invalid(path + "." + key, "required field");
  return *it;
}

std::string checkedText(const Json& value, const std::string& path, std::size_t maxChars) {
  if (!value.is_string()) invalid(path, "expected a string");
  const auto& text = value.get_ref<const std::string&>();
  std::size_t count = 0;
  for (unsigned char ch : text) {
    if (ch < 32 || ch == 127) invalid(path, "control characters are not allowed");
    if ((ch & 0xC0) != 0x80) ++count;
  }
  if (count == 0 || count > maxChars) invalid(path, "invalid string length");
  return text;
}

std::string textField(const Json& object, const std::string& path, const char* key, std::size_t maxChars = 80) {
  return checkedText(required(object, path, key), path + "." + key, maxChars);
}

int integer(const Json& value, const std::string& path, int min, int max) {
  if (value.is_number()) {
    const double n = value.get<double>();
    if (n >= min && n <= max && std::floor(n) == n) return static_cast<int>(n);
  }
  invalid(path, "expected an integer from " + std::to_string(min) + " to " + std::to_string(max));
}

int intField(const Json& object, const std::string& path, const char* key, int fallback, int min, int max) {
  const auto it = object.find(key);
  return it == object.end() ? fallback : integer(*it, path + "." + key, min, max);
}

ViewMetric metricField(const Json& object, const std::string& path, ViewWidget type, ViewRepeat scope) {
  const auto id = textField(object, path, "metric");
  for (const auto& metric : kMetrics) {
    if (metric.name != id) continue;
    if (metric.scope != ViewRepeat::None && metric.scope != scope) {
      invalid(path + ".metric", "metric requires a matching repeat source");
    }
    if ((type == ViewWidget::Bar && !metric.percent) || (type == ViewWidget::Timeline && !metric.history)) {
      invalid(path + ".metric", "metric is not supported by this widget");
    }
    return metric.metric;
  }
  invalid(path + ".metric", "unknown metric");
}

ViewNode parseNode(const Json& object, const std::string& path, ViewDefinition& view,
                   ViewRepeat scope, int depth, int& count) {
  if (depth > kMaxLayoutDepth || ++count > kMaxNodes) invalid(path, "layout is too large");
  if (!object.is_object()) invalid(path, "expected an object");
  const auto type = textField(object, path, "type");
  ViewNode node;
  if (type == "row" || type == "column") {
    node.type = type == "row" ? ViewWidget::Row : ViewWidget::Column;
    if (node.type == ViewWidget::Row) {
      fields(object, path, {"type", "title", "children", "stackBelow"});
      node.stackBelow = intField(object, path, "stackBelow", 60, 20, 240);
    } else {
      fields(object, path, {"type", "title", "children"});
    }
    if (object.contains("title")) node.label = textField(object, path, "title");
    const auto& children = required(object, path, "children");
    if (!children.is_array() || children.empty() || children.size() > 16) {
      invalid(path + ".children", "expected an array with 1 to 16 widgets");
    }
    for (std::size_t i = 0; i < children.size(); ++i) {
      node.children.push_back(parseNode(children[i], path + ".children[" + std::to_string(i) + "]",
                                        view, scope, depth + 1, count));
    }
  } else if (type == "repeat") {
    fields(object, path, {"type", "source", "maxColumns", "minItemWidth", "item"});
    if (scope != ViewRepeat::None) invalid(path, "repeats cannot be nested");
    node.type = ViewWidget::Repeat;
    const auto source = textField(object, path, "source");
    if (source == "gpus") node.repeat = ViewRepeat::Gpus;
    else if (source == "cpu.cores") node.repeat = ViewRepeat::CpuCores;
    else if (source == "llms") node.repeat = ViewRepeat::Inference;
    else invalid(path + ".source", "expected gpus, cpu.cores or llms");
    node.maxColumns = intField(object, path, "maxColumns", 1, 1, 8);
    node.minItemWidth = intField(object, path, "minItemWidth", 24, 12, 120);
    node.children.push_back(parseNode(required(object, path, "item"), path + ".item",
                                      view, node.repeat, depth + 1, count));
  } else if (type == "timeline" || type == "bar" || type == "value") {
    if (type == "timeline") {
      node.type = ViewWidget::Timeline;
      fields(object, path, {"type", "label", "metric", "style", "height"});
      node.height = intField(object, path, "height", 5, 2, 24);
      if (object.contains("style")) {
        const auto style = textField(object, path, "style");
        if (style == "block") node.graphStyle = TimelineGraphStyle::Block;
        else if (style == "braille") node.graphStyle = TimelineGraphStyle::Braille;
        else if (style == "smooth") node.graphStyle = TimelineGraphStyle::Smooth;
        else invalid(path + ".style", "expected block, braille, or smooth");
      }
    } else if (type == "bar") {
      node.type = ViewWidget::Bar;
      fields(object, path, {"type", "label", "metric", "style"});
      if (object.contains("style")) {
        const auto style = textField(object, path, "style");
        if (style != "segmented" && style != "solid") invalid(path + ".style", "expected solid or segmented");
        node.segmented = style == "segmented";
      }
    } else {
      node.type = ViewWidget::Value;
      fields(object, path, {"type", "label", "metric"});
    }
    node.label = textField(object, path, "label");
    node.metric = metricField(object, path, node.type, scope);
  } else if (type == "text") {
    fields(object, path, {"type", "text"});
    node.label = textField(object, path, "text", 240);
  } else if (type == "dmon") {
    fields(object, path, {"type", "groups"});
    if (scope != ViewRepeat::None) invalid(path, "dmon already includes all GPUs");
    node.type = ViewWidget::Dmon;
    const auto groups = object.contains("groups") ? textField(object, path, "groups") : "all";
    for (char group : groups == "all" ? dmon::groups : std::string_view(groups)) {
      if (dmon::groups.find(group) == std::string_view::npos)
        invalid(path + ".groups", "unknown DMON metric group");
      if (node.dmonGroups.find(group) == std::string::npos) node.dmonGroups += group;
    }
  } else if (type == "inferencePanel") {
    fields(object, path, {"type"});
    if (scope != ViewRepeat::None) invalid(path, "inferencePanel already includes all servers");
    node.type = ViewWidget::InferencePanel;
  } else if (type == "gpuVideoBars") {
    fields(object, path, {"type"});
    node.type = ViewWidget::GpuVideoBars;
  } else if (type == "processTable") {
    fields(object, path, {"type", "label", "sortBy", "rows"});
    node.type = ViewWidget::ProcessTable;
    node.label = textField(object, path, "label");
    node.processRows = intField(object, path, "rows", 8, 1, 32);
    if (object.contains("sortBy")) {
      const auto sort = textField(object, path, "sortBy");
      if (sort == "gpu") {
        node.type = ViewWidget::GpuProcessTable;
        view.gpuProcesses = true;
        return node;
      }
      if (sort != "ram" && sort != "cpu") invalid(path + ".sortBy", "expected cpu, ram or gpu");
      node.sortByRam = sort == "ram";
    }
    auto& rows = node.sortByRam ? view.ramProcessRows : view.cpuProcessRows;
    rows = std::max(rows, node.processRows);
  } else {
    invalid(path + ".type", "unknown widget");
  }
  return node;
}

}  // namespace

bool isPercentViewMetric(ViewMetric metric) {
  for (const auto& info : kMetrics) {
    if (info.metric == metric) return info.percent;
  }
  return false;
}

std::optional<ViewDefinition> parseCustomView(std::string_view text, std::string& error) {
  error.clear();
  try {
    if (text.size() > kMaxCustomViewBytes) invalid("$", "file exceeds 128 KiB");
    std::array<std::vector<std::string>, kMaxJsonDepth + 1> keys;
    const auto root = Json::parse(text, [&](int depth, Json::parse_event_t event, Json& value) {
      if (depth > kMaxJsonDepth) invalid("$", "JSON is nested too deeply");
      if (event == Json::parse_event_t::object_start && depth < kMaxJsonDepth) keys[depth + 1].clear();
      if (event == Json::parse_event_t::key) {
        const auto& key = value.get_ref<const std::string&>();
        auto& seen = keys[depth];
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) {
          invalid("$", "duplicate key " + value.dump());
        }
        if (seen.size() >= 16) invalid("$", "too many keys in an object");
        seen.push_back(key);
      }
      return true;
    });
    fields(root, "$", {"$schema", "version", "title", "layout"});
    if (root.contains("$schema") && !root["$schema"].is_string()) invalid("$.$schema", "expected a string");
    const auto& version = required(root, "$", "version");
    if (version != 1) invalid("$.version", "unsupported version; expected 1");
    ViewDefinition view;
    view.title = textField(root, "$", "title");
    int count = 0;
    view.layout = parseNode(required(root, "$", "layout"), "$.layout", view, ViewRepeat::None, 0, count);
    return view;
  } catch (const std::invalid_argument& e) {
    error = e.what();
  } catch (const Json::parse_error& e) {
    error = "invalid JSON at byte " + std::to_string(e.byte);
  } catch (const Json::exception& e) {
    error = e.what();
  }
  return std::nullopt;
}

std::optional<ViewDefinition> loadCustomView(const std::filesystem::path& path, std::string& error,
                                            std::string* source) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    error = "not a readable regular file";
    return std::nullopt;
  }
  std::ifstream in(path, std::ios::binary);
  std::string text(kMaxCustomViewBytes + 1, '\0');
  in.read(text.data(), static_cast<std::streamsize>(text.size()));
  if (!in.is_open() || in.bad()) {
    error = "could not read file";
    return std::nullopt;
  }
  text.resize(static_cast<std::size_t>(in.gcount()));
  auto definition = parseCustomView(text, error);
  if (definition && source) *source = std::move(text);
  return definition;
}

static ViewEntry bundledView(std::string_view id, std::string_view text) {
  std::string error;
  auto definition = parseCustomView(text, error);
  auto title = definition ? definition->title : std::string(id);
  return {std::string(id), std::move(title), std::move(definition), std::move(error), true};
}

const ViewEntry& systemOverview() {
  static const auto overview = bundledView(kSystemOverview, kOverviewJson);
  return overview;
}

const ViewEntry& dmonView() {
  static const auto dmon = bundledView(kDmonView, kDmonJson);
  return dmon;
}

ViewEntry horizontalBars() {
  return {kBarsView, "H. Bars", std::nullopt, {}, true};
}

std::vector<ViewEntry> loadCustomViews(const std::filesystem::path& userDirectory) {
  std::vector<ViewEntry> entries{horizontalBars()};

  std::vector<std::filesystem::path> paths;
  std::error_code ec;
  const std::filesystem::directory_iterator end;
  for (std::filesystem::directory_iterator it(userDirectory, ec); !ec && it != end; it.increment(ec)) {
    if (it->path().extension() == ".json" && it->path().filename() != "view.schema.json") {
      paths.push_back(it->path());
      if (paths.size() >= kMaxUserCustomViews) break;
    }
  }
  std::sort(paths.begin(), paths.end());
  for (const auto& path : paths) {
    const auto utf8 = path.filename().u8string();
    const std::string name(utf8.begin(), utf8.end());
    if (std::any_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 32 || ch == 127; })) continue;
    std::string error;
    auto definition = loadCustomView(path, error);
    auto title = definition ? definition->title : name;
    entries.push_back({"user:" + name, std::move(title), std::move(definition), std::move(error), false});
  }
  return entries;
}

}  // namespace aiz
