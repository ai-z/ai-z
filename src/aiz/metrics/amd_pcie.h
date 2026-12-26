#pragma once

#include <aiz/metrics/amd_adlx.h>
#include "amd_smi.h"

#include <filesystem>
#include <future>
#include <optional>
#include <string_view>

namespace aiz {

struct AmdPcieRates {
  double rxMBps;
  double txMBps;
};

struct AmdPcieReading {
  std::optional<AmdPcieLink> link;
  std::optional<AmdPcieRates> estimated;
  std::optional<double> combinedGBps;
  bool permissionDenied = false;
  bool sampling = false;
  bool readFailed = false;
};

std::optional<AmdPcieLink> amdLinkFromSpeed(std::uint64_t speedTenths, std::uint64_t width);
std::optional<AmdPcieLink> readSysfsPcieLink(const std::filesystem::path& path, bool maximum);
std::optional<AmdPcieRates> parseAmdPcieBw(std::string_view line);

// One instance per DRM device. A pcie_bw read measures a full second in the kernel.
class AmdPcieSampler {
public:
  enum class Traffic { Async, Wait, Skip };
  AmdPcieReading sample(const std::filesystem::path& device, AmdSmiTelemetry* sensors = nullptr,
                        Traffic traffic = Traffic::Async);

private:
  std::future<std::optional<AmdPcieRates>> pending_;
  std::optional<AmdPcieRates> last_;
  bool readFailed_ = false;
};

// Streaming callers own the asynchronous sampler. A single-shot caller can
// request a complete measurement by passing nullptr.
LinuxGpuTelemetry sampleAmdGpu(const LinuxGpuDevice& device, AmdPcieSampler* sampler, bool traffic = true);

}  // namespace aiz
