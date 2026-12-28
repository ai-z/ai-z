#pragma once

#include <aiz/metrics/nvidia_nvml.h>
#include <span>
#include <unordered_map>
#include <vector>

namespace aiz::nvml {

// The public per-device sampler requests all counters. Streaming callers can
// skip optional probes for groups they do not display.
struct CounterSelection {
  bool power = true;
  bool durations = true;
  bool pcieLink = true;
  bool media = true;
  bool fan = true;
  bool throttling = true;
};

struct Identity {
  char name[128]{};
  char pci[32]{};
};
std::vector<Identity> identities();

struct Summary {
  unsigned devices;
  std::optional<double> utilization, memoryActivity, totalGiB;
};

std::optional<Summary> summary();

// Minimal nvml.h ABI for optional queries. These entry points can be missing
// independently, even on drivers that implement the regular utilization API.
using Device = struct nvmlDevice_st*;
struct Bar1Memory {
  unsigned long long total, free, used;
};
struct FanSpeed {
  unsigned version, fan, rpm;
};

struct ProcessUtilizationSample {
  unsigned pid;
  unsigned long long timeStamp;
  unsigned smUtil, memUtil, encUtil, decUtil;
};

std::unordered_map<unsigned, double> latestProcessUtilization(std::span<const ProcessUtilizationSample> samples);

struct FieldValue {
  unsigned fieldId, scopeId;
  long long timestamp, latencyUsec;
  int valueType, status;
  union {
    unsigned ui;
    unsigned long ul;
    unsigned long long ull;
  } value;
};

struct CounterApi {
  int (*fields)(Device, int, FieldValue*) = nullptr;
  int (*jpeg)(Device, unsigned*, unsigned*) = nullptr;
  int (*ofa)(Device, unsigned*, unsigned*) = nullptr;
  int (*fanSpeed)(Device, unsigned*) = nullptr;
  int (*fanRpm)(Device, FanSpeed*) = nullptr;
  int (*bar1)(Device, Bar1Memory*) = nullptr;
  int (*clockEvents)(Device, unsigned long long*) = nullptr;
  int (*powerLimit)(Device, unsigned*) = nullptr;
  int (*energy)(Device, unsigned long long*) = nullptr;
  int (*pcieReplays)(Device, unsigned*) = nullptr;
  int (*clock)(Device, unsigned, unsigned*) = nullptr;
};

GpuDeviceCounters readCounters(Device device, const CounterApi& api, CounterSelection selected = {});

}  // namespace aiz::nvml
