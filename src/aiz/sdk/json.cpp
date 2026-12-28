// SPDX-License-Identifier: MIT
#include "record_fields.h"
#include <functional>
#include <nlohmann/json.hpp>

namespace aiz {
namespace {
using Json = nlohmann::json;

template<class T> Json value(const T& field) { return field; }
template<class T> Json value(const std::optional<T>& field) {
  return field ? Json(*field) : Json(nullptr);
}

const char* value(GpuVendor vendor) {
  switch (vendor) {
    case GpuVendor::Nvidia: return "Nvidia";
    case GpuVendor::Amd: return "Amd";
    case GpuVendor::Intel: return "Intel";
    default: return "Unknown";
  }
}

template<class T>
struct JsonFields {
  const T& row;
  Json object = Json::object();

  template<class Field> void read(const char* key, Field field) {
    object[key] = value(std::invoke(field, row));
  }
  template<class Field> void write(const char* key, Field field) { read(key, field); }
};

template<class T>
Json record(const T& row) {
  JsonFields<T> fields{row};
  if constexpr (std::is_base_of_v<GpuDeviceCounters, T>)
    sdk::describe(fields, std::type_identity<GpuDeviceCounters>{});
  if constexpr (std::is_base_of_v<GpuSensors, T>)
    sdk::describe(fields, std::type_identity<GpuSensors>{});
  sdk::describe(fields, std::type_identity<T>{});
  return std::move(fields.object);
}

Json record(const UserProcess& v) {
  Json j = Json::object();
  j["pid"] = value(v.cpu.pid);
  j["name"] = v.cpu.name;
  j["cmdline"] = v.cpu.cmdline;
  j["cpu_pct"] = value(v.cpu.cpuPct);
  j["ram_bytes"] = value(v.cpu.ramBytes);
  j["gpus"] = Json::array();
  for (const auto& gpu : v.gpus) j["gpus"].push_back(record(gpu));
  return j;
}

Json record(const MetricsSample& v) {
  Json j = {{"cpu_pct", value(v.cpuPct)}, {"cpu_max_core_pct", value(v.cpuMaxCorePct)},
            {"disk_read_mbps", value(v.diskReadMiBs)}, {"disk_write_mbps", value(v.diskWriteMiBs)},
            {"network_rx_mbps", value(v.networkRxMiBs)}, {"network_tx_mbps", value(v.networkTxMiBs)},
            {"ram", v.ram ? record(*v.ram) : Json(nullptr)}, {"gpus", Json::array()}};
  for (const auto& gpu : v.gpus) j["gpus"].push_back(record(gpu));
  return j;
}

template<class T> std::string encode(const T& v) {
  return record(v).dump(-1, ' ', false, Json::error_handler_t::replace);
}

}  // namespace

std::string toJson(const Sample& v) { return encode(v); }
std::string toJson(const RamUsage& v) { return encode(v); }
std::string toJson(const NvmlTelemetry& v) { return encode(v); }
std::string toJson(const LinuxGpuTelemetry& v) { return encode(v); }
std::string toJson(const LinuxGpuDevice& v) { return encode(v); }
std::string toJson(const GpuTelemetry& v) { return encode(v); }
std::string toJson(const HardwareInfo& v) { return encode(v); }
std::string toJson(const InferenceTelemetry& v) { return encode(v); }
std::string toJson(const ProcessGpuUsage& v) { return encode(v); }
std::string toJson(const UserProcess& v) { return encode(v); }
std::string toJson(const MetricsSample& v) { return encode(v); }

std::string metricsSnapshotJson() { return toJson(Metrics{}.sample()); }

}  // namespace aiz
