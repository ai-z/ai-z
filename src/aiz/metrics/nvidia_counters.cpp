#include "nvidia_counters.h"

#include <array>
#include <iterator>

namespace aiz::nvml {
namespace {

// NVML_FI_DEV_* field identifiers. Scope zero selects the GPU, not the module.
enum Field : unsigned {
  PowerCap = 74, Thermal = 75, Energy = 83, PcieReplays = 94,
  PowerAverage = 185, PowerInstant = 186, PowerCurrentLimit = 190,
  SwThermal = 269, HwThermal = 270, HwPowerBrake = 271
};

std::optional<std::uint64_t> unsignedValue(const FieldValue& field) {
  if (field.status != 0) return std::nullopt;
  // nvmlValueType_t varies by field. Do not read an unsupported union arm.
  switch (field.valueType) {
    case 1: return field.value.ui;
    case 2: return field.value.ul;
    case 3: return field.value.ull;
    default: return std::nullopt;
  }
}

void readFields(Device device, const CounterApi& api, CounterSelection selected, GpuDeviceCounters& out) {
  if (!api.fields) return;
  constexpr Field power[] = {Energy, PowerAverage, PowerInstant, PowerCurrentLimit};
  constexpr Field durations[] = {PowerCap, Thermal, SwThermal, HwThermal, HwPowerBrake};
  std::array<FieldValue, std::size(power) + std::size(durations) + 1> fields{};
  int count = 0;
  if (selected.power) {
    for (auto id : power) fields[count++].fieldId = id;
  }
  if (selected.durations) {
    for (auto id : durations) fields[count++].fieldId = id;
  }
  if (selected.pcieLink) fields[count++].fieldId = PcieReplays;
  if (!count || api.fields(device, count, fields.data()) != 0) return;

  // A successful batch may still contain individual errors. Keep the thermal
  // policy counter separate from the software and hardware reason counters.
  for (int i = 0; i < count; ++i) {
    const auto& field = fields[i];
    const auto value = unsignedValue(field);
    if (!value) continue;
    switch (field.fieldId) {
      case PowerCap: out.powerCapNs = *value; break;
      case Thermal: out.thermalThrottleNs = *value; break;
      case Energy: out.energyMilliJoules = *value; break;
      case PcieReplays: out.pcieReplayCount = *value; break;
      case PowerAverage: out.powerAverageWatts = *value / 1000.0; break;
      case PowerInstant: out.powerInstantWatts = *value / 1000.0; break;
      case PowerCurrentLimit: out.powerLimitWatts = *value / 1000.0; break;
      case SwThermal: out.swThermalSlowdownNs = *value; break;
      case HwThermal: out.hwThermalSlowdownNs = *value; break;
      case HwPowerBrake: out.hwPowerBrakeNs = *value; break;
    }
  }
}

}  // namespace

GpuDeviceCounters readCounters(Device device, const CounterApi& api, CounterSelection selected) {
  GpuDeviceCounters out;
  readFields(device, api, selected, out);

  // Fall back independently on drivers without the matching field queries.
  unsigned value = 0;
  unsigned long long counter = 0;
  if (selected.power) {
    if (!out.powerLimitWatts && api.powerLimit && api.powerLimit(device, &value) == 0)
      out.powerLimitWatts = value / 1000.0;
    if (!out.energyMilliJoules && api.energy && api.energy(device, &counter) == 0)
      out.energyMilliJoules = counter;
  }
  if (selected.pcieLink) {
    if (!out.pcieReplayCount && api.pcieReplays && api.pcieReplays(device, &value) == 0)
      out.pcieReplayCount = value;
    Bar1Memory bar{};
    if (api.bar1 && api.bar1(device, &bar) == 0) {
      out.bar1UsedBytes = bar.used;
      out.bar1TotalBytes = bar.total;
    }
  }
  if (selected.media) {
    unsigned period = 0;
    if (api.jpeg && api.jpeg(device, &value, &period) == 0) out.jpegUtilPct = value;
    if (api.ofa && api.ofa(device, &value, &period) == 0) out.ofaUtilPct = value;
    constexpr unsigned videoClock = 3;  // NVML_CLOCK_VIDEO
    if (api.clock && api.clock(device, videoClock, &value) == 0) out.videoClockMHz = value;
  }
  if (selected.fan) {
    if (api.fanSpeed && api.fanSpeed(device, &value) == 0) out.fanPct = value;
    FanSpeed fan{sizeof(FanSpeed) | (1u << 24), 0, 0};  // nvmlFanSpeedInfo_v1, first fan
    if (api.fanRpm && api.fanRpm(device, &fan) == 0) out.fanRpm = fan.rpm;
  }
  if (selected.throttling && api.clockEvents && api.clockEvents(device, &counter) == 0) {
    // Power cap, hardware slowdown, software/hardware thermal slowdown and
    // power brake. Idle, application clock settings and sync boost are normal.
    constexpr unsigned long long slowdown = 0x04 | 0x08 | 0x20 | 0x40 | 0x80;
    out.throttled = (counter & slowdown) != 0;
  }
  return out;
}

std::unordered_map<unsigned, double> latestProcessUtilization(std::span<const ProcessUtilizationSample> samples) {
  std::unordered_map<unsigned, const ProcessUtilizationSample*> latest;
  for (const auto& sample : samples) {
    auto& current = latest[sample.pid];
    if (!current || current->timeStamp < sample.timeStamp) current = &sample;
  }
  std::unordered_map<unsigned, double> result;
  for (const auto& [pid, sample] : latest) {
    if (sample->smUtil <= 100) result.emplace(pid, sample->smUtil);
  }
  return result;
}

}  // namespace aiz::nvml
