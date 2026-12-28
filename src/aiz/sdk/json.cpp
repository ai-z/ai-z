// SPDX-License-Identifier: MIT
#include "record_fields.h"
#include <aiz/snapshot/json_writer.h>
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

// Python decodes /proc text with surrogateescape. Preserve each invalid
// filesystem byte as a JSON escape so json.loads can recover it losslessly.
std::string processText(const std::string& text) {
  const auto escaped = json::escape(text);
  std::string out = "\"";
  constexpr char hex[] = "0123456789abcdef";
  for (std::size_t i = 0; i < escaped.size();) {
    const auto lead = static_cast<unsigned char>(escaped[i]);
    if (lead < 0x80) {
      out += escaped[i++];
      continue;
    }
    unsigned length = 0;
    if (lead >= 0xc2 && lead <= 0xdf) length = 2;
    if (lead >= 0xe0 && lead <= 0xef) length = 3;
    if (lead >= 0xf0 && lead <= 0xf4) length = 4;
    bool valid = length && escaped.size() - i >= length;
    for (unsigned j = 1; valid && j < length; ++j) {
      const auto byte = static_cast<unsigned char>(escaped[i + j]);
      valid = (byte & 0xc0) == 0x80;
      if (j == 1) {
        // Exclude overlong sequences, surrogates and values above U+10FFFF.
        if (lead == 0xe0 || lead == 0xf0) valid &= byte >= (lead == 0xe0 ? 0xa0 : 0x90);
        if (lead == 0xed || lead == 0xf4) valid &= byte <= (lead == 0xed ? 0x9f : 0x8f);
      }
    }
    if (valid) {
      out.append(escaped, i, length);
      i += length;
    } else {
      out += "\\udc";
      out += hex[lead >> 4];
      out += hex[lead & 15];
      ++i;
    }
  }
  return out + '"';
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
std::string toJson(const UserProcess& v) {
  Json row = {{"pid", v.cpu.pid}, {"cpu_pct", v.cpu.cpuPct}, {"ram_bytes", v.cpu.ramBytes},
              {"gpus", Json::array()}};
  for (const auto& gpu : v.gpus) row["gpus"].push_back(record(gpu));
  auto text = row.dump();
  text.pop_back();
  return text + ",\"name\":" + processText(v.cpu.name) + ",\"cmdline\":" + processText(v.cpu.cmdline) + "}";
}
std::string toJson(const MetricsSample& v) { return encode(v); }

std::string metricsSnapshotJson() { return toJson(Metrics{}.sample()); }

}  // namespace aiz
