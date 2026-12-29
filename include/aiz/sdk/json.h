// SPDX-License-Identifier: MIT
#pragma once

#include <aiz/sdk/sampling.h>
#include <aiz/hw/hardware_info.h>
#include <aiz/metrics/nvidia_nvml.h>

namespace aiz {

// Numeric JSON using the Python field names. Conversion never polls hardware.
std::string toJson(const Sample& record);
std::string toJson(const RamUsage& record);
std::string toJson(const NvmlTelemetry& record);
std::string toJson(const LinuxGpuTelemetry& record);
std::string toJson(const LinuxGpuDevice& record);
std::string toJson(const GpuTelemetry& record);
std::string toJson(const HardwareInfo& record);
std::string toJson(const InferenceTelemetry& record);
std::string toJson(const ProcessGpuUsage& record);
std::string toJson(const UserProcess& record);
std::string toJson(const MetricsSample& record);
std::string metricsSnapshotJson();

}  // namespace aiz
