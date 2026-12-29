#include "hardware_summary.h"
#include "../metrics/nvidia_counters.h"

#include <aiz/dyn/cuda.h>
#include <aiz/metrics/npu_info.h>
#include <aiz/metrics/nvidia_nvml.h>
#include <iomanip>
#include <sstream>

namespace aiz {

void hw::populateNvidiaVersions(HardwareInfo& info) {
  info.nvmlVersion = readNvmlLibraryVersion().value_or("--");
  info.cudaVersion = "--";
  // The loader initializes the driver and requires cuDriverGetVersion.
  const auto* cu = dyn::cuda::api(nullptr);
  int version = 0;
  if (cu && cu->cuDriverGetVersion(&version) == dyn::cuda::CUDA_SUCCESS && version > 0)
    info.cudaVersion = std::to_string(version / 1000) + "." + std::to_string((version % 1000) / 10);
}

std::string hw::nvmlVramSummary() {
  const auto totals = nvml::summary();
  if (!totals || totals->totalGiB.value_or(0) <= 0) return "--";
  std::ostringstream out;
  out << std::fixed << std::setprecision(1) << *totals->totalGiB << " GiB";
  if (totals->devices > 1) out << " (" << totals->devices << " GPUs)";
  return out.str();
}

void hw::populateNpus(HardwareInfo& info) {
  const auto npus = probeNpuDevices();
  info.perNpuLines.clear();
  info.npuSummary = "--";
  if (npus.status != NpuStatus::Available || npus.devices.empty()) return;

  info.npuSummary = npus.devices.front().name;
  if (npus.devices.size() > 1) info.npuSummary += " (+" + std::to_string(npus.devices.size() - 1) + " more)";
  auto& lines = info.perNpuLines;
  for (std::size_t i = 0; i < npus.devices.size(); ++i) {
    const auto& npu = npus.devices[i];
    lines.push_back("NPU" + std::to_string(i) + ": " + npu.name);
    lines.insert(lines.end(), npu.detailLines.begin(), npu.detailLines.end());
  }
}

std::vector<std::string> HardwareInfo::toLines() const {
  std::vector<std::string> lines;
  lines.reserve(48);
  auto field = [&](const char* label, const std::string& value) {
    lines.push_back(label + (value.empty() ? std::string("--") : value));
  };
  auto append = [&](const auto& details) { lines.insert(lines.end(), details.begin(), details.end()); };

  field("OS: ", osPretty);
  field("Kernel: ", kernelVersion);
  field("GPU Driver: ", gpuDriver);
  field("CUDA: ", cudaVersion);
  field("NVML: ", nvmlVersion);
  append(driverDetails);
  field("ROCm: ", rocmVersion);
  field("OpenCL platform: ", openclVersion);
  field("Vulkan loader: ", vulkanVersion);
  lines.emplace_back();

  field("CPU: ", cpuName);
  field(" Physical cores: ", cpuPhysicalCores);
  field(" Logical cores: ", cpuLogicalCores);
  if (!cpuSockets.empty()) field(" Sockets: ", cpuSockets);
  if (!cpuNumaNodes.empty()) field(" NUMA nodes: ", cpuNumaNodes);
  if (!cpuProcessorGroups.empty()) field(" Processor groups: ", cpuProcessorGroups);
  if (!cpuBaseClock.empty()) field(" Base clock: ", cpuBaseClock);
  if (!cpuVirtualization.empty()) field(" Virtualization: ", cpuVirtualization);
  field(" Cache L1: ", cpuCacheL1);
  field(" Cache L2: ", cpuCacheL2);
  field(" Cache L3: ", cpuCacheL3);
  field(" Instructions: ", cpuInstructions);
  field(" RAM: ", ramSummary);
  append(ramDetails);
  lines.emplace_back();

  if (perGpuLines.empty()) {
    field("GPU: ", gpuName);
    field("Memory: ", vramSummary);
  } else {
    append(perGpuLines);
  }
  if (!perNpuLines.empty()) {
    lines.emplace_back();
    append(perNpuLines);
  } else if (!npuSummary.empty() && npuSummary != "--") {
    lines.emplace_back();
    field("NPU: ", npuSummary);
  }
  if (!perNicLines.empty() || !perDiskLines.empty()) lines.emplace_back();
  append(perNicLines);
  append(perDiskLines);
  return lines;
}

}  // namespace aiz
