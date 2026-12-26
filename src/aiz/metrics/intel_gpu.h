#pragma once

#include <aiz/metrics/intel_level_zero.h>
#include <aiz/metrics/linux_gpu_sysfs.h>
#include <aiz/platform/dynlib.h>

#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <string_view>

namespace aiz {

struct IntelReadOptions {
  bool pcieTraffic = true;
  bool engines = true;
  bool bandwidth = true;
  bool ras = true;
  bool eu = true;
};

struct IntelEuStream {
  virtual ~IntelEuStream() = default;
  virtual bool read(GpuSensors& sensors) = 0;
};

// Each reader owns one sampler per adapter. Never use a wall clock for Sysman
// deltas or subtract timestamps taken from different handles.
struct IntelGpuSampler {
  struct Counter {
    std::uint64_t time, value, second = 0;
  };
  std::map<const void*, Counter> domains;
  std::map<std::string, Counter> sysfs;
  IntelLevelZeroPcieRateSampler pcie;
  std::unique_ptr<IntelEuStream> eu;
  bool triedEu = false;

  struct Drm {
    using Clock = std::chrono::steady_clock;
    std::map<std::pair<std::uint64_t, std::string>, Counter> clients;
    std::map<std::string, double> rates;
    Clock::time_point nextPoll{};
    void read(const std::string& pci, GpuSensors& t, Clock::time_point now = Clock::now(),
              const std::filesystem::path& proc = "/proc");
  } drm;
  bool primed() const { return !domains.empty() || !sysfs.empty() || hasPcie || !drm.clients.empty() || eu; }
  bool hasPcie = false;
  bool hasEngines = false;
};

#if defined(AI_Z_HAS_LEVEL_ZERO_SYSMAN)
std::unique_ptr<IntelEuStream> openIntelEuStream(std::shared_ptr<platform::DynamicLibrary> loader,
                                                 std::string_view pci);

class IntelSysman {
public:
  explicit IntelSysman(std::unique_ptr<platform::DynamicLibrary> loader);
  ~IntelSysman();
  void read(const std::string& pci, LinuxGpuTelemetry& t, IntelGpuSampler& sampler, IntelReadOptions options = {}) const;
  std::optional<IntelLevelZeroMemory> memory(const std::string& pci) const;
  IntelLevelZeroPcieReading pcie(const std::string& pci) const;
  std::string name(const std::string& pci) const;
  void appendSpecs(std::vector<std::string>& lines, const std::string& pci) const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
#endif

// Call only at CLI startup, before the first driver probe or sampling thread.
void configureIntelEuProfiling(bool enabled);
void fillIntelSysman(const std::string& pci, LinuxGpuTelemetry& t, IntelGpuSampler& sampler,
                     IntelReadOptions options);
std::string intelDeviceName(const std::string& pci);
void appendIntelSpecs(std::vector<std::string>& lines, const std::string& pci);
std::optional<LinuxGpuTelemetry> sampleIntelGpu(const LinuxGpuDevice& device, IntelGpuSampler* sampler,
                                                IntelReadOptions options = {});

#if defined(AI_Z_PLATFORM_WINDOWS)
std::string intelPciForLuid(std::uint64_t luid);
#endif

}  // namespace aiz
