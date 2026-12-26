#include "ncurses_sampler.h"

#include <aiz/metrics/nvidia_nvml.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <pdh.h>
#include <pdhmsg.h>
#endif

#include <chrono>
#include <cstddef>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace aiz::ncurses {

#if defined(_WIN32)
namespace {

static bool windowsEnvFlagSet(const char* name) {
  if (!name) return false;
  if (const char* v = std::getenv(name)) {
    if (*v == '\0') return false;
    if (v[0] == '0' && v[1] == '\0') return false;
    return true;
  }
  return false;
}

struct PdhQueryState {
  HQUERY query = nullptr;
  HCOUNTER counter = nullptr;
  bool initialized = false;
  bool primed = false;
  std::wstring path;
};

std::optional<GpuPcieThroughput> readWindowsPcieThroughput() {
  if (windowsEnvFlagSet("AI_Z_DISABLE_PDH")) return std::nullopt;
  static PdhQueryState rxState;
  static PdhQueryState txState;

  auto initCounter = [](PdhQueryState& state, const std::vector<std::wstring>& paths) -> bool {
    if (state.initialized) return state.query && state.counter;
    state.initialized = true;
    for (const auto& path : paths) {
      if (PdhOpenQueryW(nullptr, 0, &state.query) != ERROR_SUCCESS) continue;
      if (PdhAddEnglishCounterW(state.query, path.c_str(), 0, &state.counter) == ERROR_SUCCESS) {
        state.path = path;
        return true;
      }
      PdhCloseQuery(state.query);
      state.query = nullptr;
      state.counter = nullptr;
    }
    return false;
  };

  const std::vector<std::wstring> rxPaths = {
    L"\\PCI Express(*)\\Bytes Received/sec",
    L"\\PCI Express Root Port(*)\\Bytes Received/sec"
  };
  const std::vector<std::wstring> txPaths = {
    L"\\PCI Express(*)\\Bytes Sent/sec",
    L"\\PCI Express Root Port(*)\\Bytes Sent/sec"
  };

  if (!initCounter(rxState, rxPaths)) return std::nullopt;
  if (!initCounter(txState, txPaths)) return std::nullopt;

  if (PdhCollectQueryData(rxState.query) != ERROR_SUCCESS) return std::nullopt;
  if (PdhCollectQueryData(txState.query) != ERROR_SUCCESS) return std::nullopt;

  if (!rxState.primed || !txState.primed) {
    rxState.primed = true;
    txState.primed = true;
    return std::nullopt;
  }

  auto readSum = [](PdhQueryState& state) -> std::optional<double> {
    DWORD bufferSize = 0;
    DWORD itemCount = 0;
    PDH_STATUS status = PdhGetFormattedCounterArrayW(state.counter, PDH_FMT_LARGE, &bufferSize, &itemCount, nullptr);
    if (status != PDH_MORE_DATA || bufferSize == 0 || itemCount == 0) return std::nullopt;

    const std::size_t words = (static_cast<std::size_t>(bufferSize) + sizeof(std::uint64_t) - 1) / sizeof(std::uint64_t);
    std::vector<std::uint64_t> buffer(words);
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
    DWORD alignedBytes = static_cast<DWORD>(buffer.size() * sizeof(std::uint64_t));
    DWORD itemCount2 = itemCount;
    status = PdhGetFormattedCounterArrayW(state.counter, PDH_FMT_LARGE, &alignedBytes, &itemCount2, items);
    if (status != ERROR_SUCCESS) return std::nullopt;

    double total = 0.0;
    for (DWORD i = 0; i < itemCount2; ++i) {
      total += static_cast<double>(items[i].FmtValue.largeValue);
    }
    return total;
  };

  const auto rxBytes = readSum(rxState);
  const auto txBytes = readSum(txState);
  if (!rxBytes || !txBytes) return std::nullopt;

  return GpuPcieThroughput{*rxBytes / (1024.0 * 1024.0), *txBytes / (1024.0 * 1024.0), "pdh"};
}

bool hasWindowsPcieCounters() {
  if (windowsEnvFlagSet("AI_Z_DISABLE_PDH")) return false;
  static std::optional<bool> cached;
  if (cached.has_value()) return *cached;

  const std::vector<std::wstring> rxPaths = {
    L"\\PCI Express(*)\\Bytes Received/sec",
    L"\\PCI Express Root Port(*)\\Bytes Received/sec"
  };
  const std::vector<std::wstring> txPaths = {
    L"\\PCI Express(*)\\Bytes Sent/sec",
    L"\\PCI Express Root Port(*)\\Bytes Sent/sec"
  };

  auto hasAny = [](const std::vector<std::wstring>& paths) -> bool {
    for (const auto& path : paths) {
      HQUERY query = nullptr;
      HCOUNTER counter = nullptr;
      if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS) continue;
      if (PdhAddEnglishCounterW(query, path.c_str(), 0, &counter) == ERROR_SUCCESS) {
        PdhCloseQuery(query);
        return true;
      }
      PdhCloseQuery(query);
    }
    return false;
  };

  const bool supported = hasAny(rxPaths) && hasAny(txPaths);
  cached = supported;
  return supported;
}

}  // namespace
#endif

GpuTelemetrySampler::GpuTelemetrySampler(unsigned int gpuCount, unsigned int nvmlCount,
                                         std::vector<LinuxGpuDevice> linuxGpus)
    : gpuCount_(gpuCount), nvmlCount_(nvmlCount), linuxGpus_(std::move(linuxGpus)) {
  cachedGpu_.resize(gpuCount_);
}

GpuTelemetrySampler::~GpuTelemetrySampler() {
  stop();
}

void GpuTelemetrySampler::start() {
  if (thread_.joinable()) return;
  stop_.store(false);
  thread_ = std::thread([this]() { run(); });
}

void GpuTelemetrySampler::stop() {
  stop_.store(true);
  if (thread_.joinable()) thread_.join();
}

void GpuTelemetrySampler::snapshot(std::vector<std::optional<GpuTelemetry>>& outGpu,
                                  std::optional<GpuPcieThroughput>& outPcie) const {
  std::lock_guard<std::mutex> lk(mu_);
  outGpu = cachedGpu_;
  outPcie = cachedPcie_;
}

bool GpuTelemetrySampler::isPcieThroughputSupported() {
#if defined(_WIN32)
  return hasWindowsPcieCounters();
#else
  return true;
#endif
}

GpuReader::GpuReader(unsigned int nvmlCount, const std::vector<LinuxGpuDevice>& devices, GpuReadOptions options)
    : devices_(devices), options_(options), smCounters_(nvmlCount) {
  intel_.resize(devices.size());
#if defined(AI_Z_PLATFORM_LINUX)
  amdPcie_.resize(devices.size());
#elif defined(AI_Z_PLATFORM_WINDOWS)
  coInited_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
#endif
}

GpuReader::~GpuReader() {
#if defined(AI_Z_PLATFORM_WINDOWS)
  if (coInited_) CoUninitialize();
#endif
}

std::optional<GpuTelemetry> GpuReader::read(unsigned int index) {
  if (index < smCounters_.size()) {
    auto gpu = readNvmlGpuTelemetry(index, options_.counters);
    if (options_.smActivity && gpu) {
      auto& counter = smCounters_[index];
      if (!counter) counter = makeNvmlSmSampler(index);
      if (*counter) gpu->smActivePct = (*counter)();
    }
    if (!options_.pcieTraffic) return gpu;
    if (const auto pcie = readNvmlPcieThroughputForGpu(index)) {
      if (!gpu) gpu.emplace().source = "nvml";
      gpu->pcieRxMBps = pcie->rxMBps;
      gpu->pcieTxMBps = pcie->txMBps;
    }
    return gpu;
  }

  const auto local = index - static_cast<unsigned int>(smCounters_.size());
  const IntelReadOptions intelOptions{.pcieTraffic = options_.pcieTraffic,
                                     .engines = options_.smActivity || options_.intelBandwidth,
                                     .bandwidth = options_.intelBandwidth, .ras = options_.intelRas,
                                     .eu = options_.intelEu};
#if defined(AI_Z_PLATFORM_LINUX)
  if (local >= devices_.size()) return std::nullopt;
  const auto& device = devices_[local];
  const bool amd = device.vendor == GpuVendor::Amd || device.driver == "amdgpu";
  const bool intel = device.vendor == GpuVendor::Intel || device.driver == "i915" || device.driver == "xe";
  std::optional<LinuxGpuTelemetry> reading;
  if (amd) reading = sampleAmdGpu(device, &amdPcie_[local], options_.pcieTraffic);
  else if (intel) reading = sampleIntelGpu(device, &intel_[local], intelOptions);
  else reading = readLinuxGpuTelemetry(devices_, local);
  std::optional<GpuTelemetry> gpu;
  if (reading) {
    auto& t = gpu.emplace();
    static_cast<GpuSensors&>(t) = *reading;
    t.memUtilPct = reading->memActivityPct;
    t.watts = reading->watts;
    t.source = reading->source;
    t.name = reading->name;
  }
  return gpu;
#elif defined(AI_Z_PLATFORM_WINDOWS)
  if (local >= devices_.size() || !devices_[local].luid) return std::nullopt;
  return readWindowsGpuTelemetry(index, devices_[local].luid, devices_[local].pciSlotName, &intel_[local], intelOptions);
#endif
}

void GpuTelemetrySampler::run() {
  GpuReader reader(nvmlCount_, linuxGpus_);
  while (!stop_.load()) {
    std::vector<std::optional<GpuTelemetry>> nextGpu(gpuCount_);
    std::optional<GpuPcieThroughput> nextPcie;
    for (unsigned int i = 0; i < gpuCount_; ++i) {
      auto& gpu = nextGpu[i];
      gpu = reader.read(i);
#if defined(AI_Z_PLATFORM_WINDOWS)
      // The dashboard can also start with only a count from probeGpuCountFast.
      if (!gpu && linuxGpus_.empty() && nvmlCount_ == 0) gpu = readWindowsGpuTelemetry(i, std::nullopt);
#endif
      if (!gpu || !gpu->pcieRxMBps || !gpu->pcieTxMBps) continue;
      const char* source = i < nvmlCount_ ? "nvml" : gpu->pcieEstimated ? "pcie_bw" : "level-zero";
      if (!nextPcie) nextPcie = GpuPcieThroughput{0.0, 0.0, source};
      else if (nextPcie->source != source) nextPcie->source = "mixed";
      nextPcie->rxMBps += *gpu->pcieRxMBps;
      nextPcie->txMBps += *gpu->pcieTxMBps;
    }

  #if defined(_WIN32)
    if (!nextPcie) nextPcie = readWindowsPcieThroughput();
  #endif

    {
      std::lock_guard<std::mutex> lk(mu_);
      cachedGpu_ = std::move(nextGpu);
      cachedPcie_ = nextPcie;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(500));
  }
}

}  // namespace aiz::ncurses
