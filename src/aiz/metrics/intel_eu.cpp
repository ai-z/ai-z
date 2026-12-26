// SPDX-License-Identifier: MIT
#include "intel_gpu.h"
#include "../bench/gpu_identity.h"

#if INTPTR_MAX != INT64_MAX && !__has_include(<level_zero/zet_api.h>)
// A 32-bit Linux SDK can provide Sysman without the profiling headers.
namespace aiz {
std::unique_ptr<IntelEuStream> openIntelEuStream(std::shared_ptr<platform::DynamicLibrary>, std::string_view) {
  return {};
}
}  // namespace aiz
#else

#if INTPTR_MAX == INT64_MAX
#include "../../../third_party/level_zero/zet_api.h"
#else
#include <level_zero/zet_api.h>
#endif

#include <algorithm>
#include <cmath>
#include <utility>

namespace aiz {
namespace {

// Driver ordinals, handle types and lifetimes are independent of Sysman.
// Enumerate the compute devices and match the full PCI address again.
template<class T, class Function, class... Args>
bool enumerate(std::vector<T>& out, Function fn, Args... args) {
  uint32_t count = 0;
  if (fn(args..., &count, nullptr) != ZE_RESULT_SUCCESS || count > 65536) return false;
  out.resize(count);
  if (!count) return true;
  if (fn(args..., &count, out.data()) != ZE_RESULT_SUCCESS || count > out.size()) return false;
  out.resize(count);
  return true;
}

template<size_t N>
std::string normalized(const char (&value)[N]) {
  std::string name;
  for (char c : value) {
    if (!c) break;
    if (c != '_') name += (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
  }
  return name;
}

struct Layout {
  uint32_t count = 0;
  uint32_t active = UINT32_MAX, stall = UINT32_MAX, idle = UINT32_MAX, time = UINT32_MAX;
};

struct Percentages {
  double active = 0, stall = 0, idle = 0;
};

double number(const zet_typed_value_t& v) {
  switch (v.type) {
    case ZET_VALUE_TYPE_FLOAT32: return v.value.fp32;
    case ZET_VALUE_TYPE_FLOAT64: return v.value.fp64;
    case ZET_VALUE_TYPE_UINT32: return v.value.ui32 == UINT32_MAX ? -1.0 : v.value.ui32;
    case ZET_VALUE_TYPE_UINT64: return v.value.ui64 == UINT64_MAX ? -1.0 : static_cast<double>(v.value.ui64);
    default: return -1;
  }
}

// GpuTime measures the duration covered by a report, including when the
// sampling period varies. Groups without that metric get equal report weights.
std::optional<Percentages> average(const Layout& layout, const std::vector<zet_typed_value_t>& values) {
  Percentages sum;
  double duration = 0;
  for (size_t i = 0; i < values.size(); i += layout.count) {
    const auto value = [&](uint32_t col) { return number(values[i + col]); };
    const double weight = layout.time == UINT32_MAX ? 1 : value(layout.time);
    const double active = value(layout.active), stall = value(layout.stall);
    if (!(weight > 0 && std::isfinite(weight) && active >= 0 && active <= 100 && stall >= 0 && stall <= 100))
      continue;
    // Xe reports XVE_ACTIVE and XVE_STALL. Some earlier drivers also
    // supply idle directly. Allow rounding at the 100 percent boundary.
    if (active + stall > 100.01) continue;
    const double idle = layout.idle == UINT32_MAX ? std::max(0.0, 100 - active - stall) : value(layout.idle);
    if (!(idle >= 0 && idle <= 100)) continue;
    sum.active += weight * active;
    sum.stall += weight * stall;
    sum.idle += weight * idle;
    duration += weight;
  }
  if (!duration || !std::isfinite(duration)) return {};
  return Percentages{sum.active / duration, sum.stall / duration, sum.idle / duration};
}

class Stream final : public IntelEuStream {
  std::shared_ptr<platform::DynamicLibrary> lib;
  bool loaded = true;

  template<class F>
  F load(const char* name) {
    F fn{};
    if (!lib || !lib->isValid() || !lib->loadSymbol(name, fn)) loaded = false;
    return fn;
  }

#define REQUIRED(fn) decltype(&::fn) fn = load<decltype(&::fn)>(#fn)
  REQUIRED(zeInit);
  REQUIRED(zeDriverGet);
  REQUIRED(zeDeviceGet);
  REQUIRED(zeDeviceGetProperties);
  REQUIRED(zeDevicePciGetPropertiesExt);
  REQUIRED(zeDeviceGetSubDevices);
  REQUIRED(zeContextCreate);
  REQUIRED(zeContextDestroy);
  REQUIRED(zetMetricGroupGet);
  REQUIRED(zetMetricGroupGetProperties);
  REQUIRED(zetMetricGet);
  REQUIRED(zetMetricGetProperties);
  REQUIRED(zetContextActivateMetricGroups);
  REQUIRED(zetMetricStreamerOpen);
  REQUIRED(zetMetricStreamerReadData);
  REQUIRED(zetMetricGroupCalculateMetricValues);
  REQUIRED(zetMetricStreamerClose);
#undef REQUIRED

  struct Tile {
    ze_device_handle_t device{};
    zet_metric_group_handle_t group{};
    zet_metric_streamer_handle_t streamer{};
    Layout layout;
    bool activated = false;
  };
  ze_context_handle_t context{};
  std::vector<Tile> tiles;
  std::vector<uint8_t> raw;
  std::vector<zet_typed_value_t> values;

  bool selectGroup(Tile& tile) const {
    std::vector<zet_metric_group_handle_t> groups;
    if (!enumerate(groups, zetMetricGroupGet, tile.device)) return false;
    int best = 0;
    for (auto group : groups) {
      zet_metric_group_properties_t props{};
      props.stype = ZET_STRUCTURE_TYPE_METRIC_GROUP_PROPERTIES;
      if (zetMetricGroupGetProperties(group, &props) != ZE_RESULT_SUCCESS ||
          !(props.samplingType & ZET_METRIC_GROUP_SAMPLING_TYPE_FLAG_TIME_BASED)) continue;
      const auto name = normalized(props.name);
      const int priority = name == "computebasic" ? 3 : name == "renderbasic" ? 2 : 1;
      if (priority <= best) continue;
      std::vector<zet_metric_handle_t> metrics;
      if (!enumerate(metrics, zetMetricGet, group) || metrics.size() != props.metricCount) continue;
      Layout layout;
      layout.count = props.metricCount;
      for (uint32_t i = 0; i < layout.count; ++i) {
        zet_metric_properties_t m{};
        m.stype = ZET_STRUCTURE_TYPE_METRIC_PROPERTIES;
        if (zetMetricGetProperties(metrics[i], &m) != ZE_RESULT_SUCCESS) continue;
        const auto key = normalized(m.name);
        if (key == "gputime") layout.time = i;
        const auto units = normalized(m.resultUnits);
        if (units != "percent" && units != "%") continue;
        if (key == "euactive" || key == "xveactive") layout.active = i;
        if (key == "eustall" || key == "xvestall") layout.stall = i;
        if (key == "euidle" || key == "xveidle") layout.idle = i;
      }
      if (layout.active == UINT32_MAX || layout.stall == UINT32_MAX) continue;
      tile.group = group;
      tile.layout = layout;
      best = priority;
      if (priority == 3) break;
    }
    return tile.group != nullptr;
  }

  bool start(ze_driver_handle_t driver) {
    ze_context_desc_t desc{};
    desc.stype = ZE_STRUCTURE_TYPE_CONTEXT_DESC;
    ze_context_handle_t created{};
    if (zeContextCreate(driver, &desc, &created) != ZE_RESULT_SUCCESS || !created) return false;
    context = created;
    for (auto& tile : tiles) {
      if (!selectGroup(tile)) return false;
      if (zetContextActivateMetricGroups(context, tile.device, 1, &tile.group) != ZE_RESULT_SUCCESS) return false;
      tile.activated = true;
      zet_metric_streamer_desc_t config{};
      config.stype = ZET_STRUCTURE_TYPE_METRIC_STREAMER_DESC;
      config.samplingPeriod = 5'000'000;  // ns. Several reports fit in a 50 ms one-shot sample.
      config.notifyEveryNReports = 16;
      zet_metric_streamer_handle_t opened{};
      if (zetMetricStreamerOpen(context, tile.device, tile.group, &config, nullptr, &opened) != ZE_RESULT_SUCCESS ||
          !opened) return false;
      tile.streamer = opened;
    }
    raw.resize(1024 * 1024);
    return true;
  }

  std::optional<Percentages> readTile(const Tile& tile) {
    size_t bytes = raw.size();
    if (zetMetricStreamerReadData(tile.streamer, UINT32_MAX, &bytes, raw.data()) != ZE_RESULT_SUCCESS ||
        !bytes || bytes > raw.size()) return {};
    const auto calculate = [&](uint32_t& count, zet_typed_value_t* data) {
      return zetMetricGroupCalculateMetricValues(tile.group, ZET_METRIC_GROUP_CALCULATION_TYPE_METRIC_VALUES,
                                                bytes, raw.data(), &count, data) == ZE_RESULT_SUCCESS;
    };
    uint32_t count = 0;
    if (!calculate(count, nullptr) || !count || count > 1'048'576) return {};
    values.resize(count);
    if (!calculate(count, values.data()) || count > values.size() || count % tile.layout.count) return {};
    values.resize(count);
    return average(tile.layout, values);
  }

public:
  explicit Stream(std::shared_ptr<platform::DynamicLibrary> loader) : lib(std::move(loader)) {}

  ~Stream() override {
    for (const auto& tile : tiles) {
      if (tile.streamer) zetMetricStreamerClose(tile.streamer);
      if (tile.activated) zetContextActivateMetricGroups(context, tile.device, 0, nullptr);
    }
    if (context) zeContextDestroy(context);
  }

  bool open(const bench::PciAddress& address) {
    if (!loaded || zeInit(ZE_INIT_FLAG_GPU_ONLY) != ZE_RESULT_SUCCESS) return false;
    std::vector<ze_driver_handle_t> drivers;
    if (!enumerate(drivers, zeDriverGet)) return false;
    for (auto driver : drivers) {
      std::vector<ze_device_handle_t> devices;
      if (!enumerate(devices, zeDeviceGet, driver)) continue;
      for (auto device : devices) {
        ze_device_properties_t props{};
        props.stype = ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES;
        if (zeDeviceGetProperties(device, &props) != ZE_RESULT_SUCCESS ||
            props.vendorId != 0x8086 || props.type != ZE_DEVICE_TYPE_GPU) continue;
        ze_pci_ext_properties_t pci{};
        pci.stype = ZE_STRUCTURE_TYPE_PCI_EXT_PROPERTIES;
        if (zeDevicePciGetPropertiesExt(device, &pci) != ZE_RESULT_SUCCESS) continue;
        const auto& a = pci.address;
        if (address != bench::PciAddress{a.domain, a.bus, a.device, a.function}) continue;
        // Multi-tile root reports need a different decoder. Collect each tile
        // directly, including runtimes exposing tiles as separate devices.
        std::vector<ze_device_handle_t> subdevices;
        if (!enumerate(subdevices, zeDeviceGetSubDevices, device)) return false;
        if (subdevices.empty()) subdevices.push_back(device);
        for (auto handle : subdevices) {
          if (std::ranges::find(tiles, handle, &Tile::device) == tiles.end())
            tiles.emplace_back().device = handle;
        }
      }
      if (!tiles.empty()) return start(driver);
    }
    return false;
  }

  bool read(GpuSensors& t) override {
    Percentages sum;
    bool complete = true;
    for (const auto& tile : tiles) {
      auto sample = readTile(tile);
      if (!sample) {
        complete = false;
        continue;  // Drain the other streams to keep their intervals aligned.
      }
      sum.active += sample->active;
      sum.stall += sample->stall;
      sum.idle += sample->idle;
    }
    if (!complete) return false;
    t.euActivePct = sum.active / tiles.size();
    t.euStallPct = sum.stall / tiles.size();
    t.euIdlePct = sum.idle / tiles.size();
    return true;
  }
};
}  // namespace

std::unique_ptr<IntelEuStream> openIntelEuStream(std::shared_ptr<platform::DynamicLibrary> loader, std::string_view pci) {
  const auto address = bench::parsePciAddress(pci);
  if (!address) return {};
  auto stream = std::make_unique<Stream>(std::move(loader));
  if (!stream->open(*address)) return {};
  return stream;
}

}  // namespace aiz

#endif
