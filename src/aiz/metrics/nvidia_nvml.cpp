#include <aiz/metrics/nvidia_nvml.h>

#include <aiz/platform/dynlib.h>
#include "../hw/nvidia_specs.h"
#include "telemetry_readings.h"
#include "nvidia_gpm.h"

#if defined(AI_Z_PLATFORM_LINUX)
#include "../platform/linux/metrics/probe_pipe.h"
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <chrono>
#include <limits>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace aiz {
namespace {

// NVML can sometimes hang inside the driver stack. To keep the UI responsive while
// still using NVML, execute NVML queries in a child process we can time out + kill.
// This keeps NVML mandatory without relying on external tooling.
constexpr std::chrono::milliseconds kNvmlCallTimeout{700};

#if defined(AI_Z_PLATFORM_LINUX)
// Forking while another thread is inside NVML can leave the child with a
// driver lock whose owner exists only in the parent. Allow in-process calls
// to overlap each other, but take an exclusive lock for the fork itself.
static std::shared_timed_mutex nvmlForkMutex;
#endif

static std::shared_lock<std::shared_timed_mutex> inProcessNvmlCall() {
#if defined(AI_Z_PLATFORM_LINUX)
  return std::shared_lock(nvmlForkMutex);
#else
  return {};
#endif
}

#if defined(AI_Z_PLATFORM_LINUX)

struct OptU32Msg {
  std::uint8_t has = 0;
  std::uint32_t v = 0;
};

struct OptPcieThroughputMsg {
  std::uint8_t has = 0;
  NvmlPcieThroughput t{};
};

struct OptPcieLinkMsg {
  std::uint8_t has = 0;
  NvmlPcieLink l{};
};

struct OptStringMsg {
  std::uint8_t has = 0;
  std::uint16_t len = 0;
  char buf[192]{};
};

static bool readExact(int fd, void* out, std::size_t n) {
  std::uint8_t* p = reinterpret_cast<std::uint8_t*>(out);
  std::size_t got = 0;
  while (got < n) {
    const ssize_t r = ::read(fd, p + got, n - got);
    if (r == 0) return false;
    if (r < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    got += static_cast<std::size_t>(r);
  }
  return true;
}

static bool writeExact(int fd, const void* data, std::size_t n) {
  const std::uint8_t* p = reinterpret_cast<const std::uint8_t*>(data);
  std::size_t sent = 0;
  while (sent < n) {
    const ssize_t r = ::write(fd, p + sent, n - sent);
    if (r < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    sent += static_cast<std::size_t>(r);
  }
  return true;
}

template <typename MsgT, typename Fn>
static std::optional<MsgT> callWithTimeout(Fn&& fn, std::chrono::milliseconds timeout) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  std::unique_lock forkLock(nvmlForkMutex, deadline);
  if (!forkLock) return std::nullopt;
  int fds[2] = {-1, -1};
  if (::pipe(fds) != 0) return std::nullopt;

  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(fds[0]);
    ::close(fds[1]);
    return std::nullopt;
  }

  if (pid == 0) {
    // The child only runs the isolated query and exits without touching
    // the parent's synchronization objects.
    ::close(fds[0]);
    MsgT msg{};
    fn(msg);
    (void)writeExact(fds[1], &msg, sizeof(MsgT));
    ::close(fds[1]);
    _exit(0);
  }

  // Parent
  forkLock.unlock();
  ::close(fds[1]);

  if (!platform::waitForProbePipe(fds[0], deadline)) {
    // Timeout or error.
    ::kill(pid, SIGKILL);
    (void)::waitpid(pid, nullptr, 0);
    ::close(fds[0]);
    return std::nullopt;
  }

  MsgT msg{};
  const bool ok = readExact(fds[0], &msg, sizeof(MsgT));
  ::close(fds[0]);
  (void)::waitpid(pid, nullptr, 0);
  if (!ok) return std::nullopt;
  return msg;
}
#else
template <typename MsgT, typename Fn>
static std::optional<MsgT> callWithTimeout(Fn&& fn, std::chrono::milliseconds) {
  MsgT msg{};
  fn(msg);
  return msg;
}
#endif

// Minimal NVML ABI surface (avoid depending on nvml.h).
using nvmlReturn_t = int;
using nvmlDevice_t = nvml::Device;

constexpr nvmlReturn_t NVML_SUCCESS = 0;
constexpr unsigned int NVML_TEMPERATURE_GPU = 0;

struct nvmlUtilization_t {
  unsigned int gpu;
  unsigned int memory;
};

// nvmlDeviceGetPciInfo_v3 uses the extended, domain-qualified bus ID.
struct nvmlPciInfo_t {
  char busIdLegacy[16];
  unsigned int domain, bus, device, pciDeviceId, pciSubSystemId;
  char busId[32];
};

struct nvmlMemory_t {
  std::uint64_t total;
  std::uint64_t free;
  std::uint64_t used;
};

// The unversioned ABI predates the two MIG identifiers. Its array stride
// differs even when callers only need the first two fields.
struct nvmlProcessInfo_v1_t {
  unsigned int pid;
  unsigned long long usedGpuMemory;
};

struct nvmlProcessInfo_t {
  unsigned int pid;
  unsigned long long usedGpuMemory;
  unsigned int gpuInstanceId;
  unsigned int computeInstanceId;
};

using nvmlProcessUtilizationSample_t = nvml::ProcessUtilizationSample;

using nvmlInit_v2_t = nvmlReturn_t (*)();
using nvmlShutdown_t = nvmlReturn_t (*)();
using nvmlDeviceGetCount_v2_t = nvmlReturn_t (*)(unsigned int*);
using nvmlDeviceGetHandleByIndex_v2_t = nvmlReturn_t (*)(unsigned int, nvmlDevice_t*);
using nvmlDeviceGetUtilizationRates_t = nvmlReturn_t (*)(nvmlDevice_t, nvmlUtilization_t*);
using nvmlDeviceGetMemoryInfo_t = nvmlReturn_t (*)(nvmlDevice_t, nvmlMemory_t*);
using nvmlDeviceGetPowerUsage_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*mW*/);
using nvmlDeviceGetTemperature_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int /*sensor*/, unsigned int* /*temp*/);
using nvmlDeviceGetPowerState_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*pstate*/);
using nvmlDeviceGetPcieThroughput_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int /*counter*/, unsigned int* /*valueKBps*/);
using nvmlDeviceGetCurrPcieLinkGeneration_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*gen*/);
using nvmlDeviceGetCurrPcieLinkWidth_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*width*/);
using nvmlDeviceGetPciInfo_v3_t = nvmlReturn_t (*)(nvmlDevice_t, nvmlPciInfo_t*);
using nvmlDeviceGetName_t = nvmlReturn_t (*)(nvmlDevice_t, char* /*name*/, unsigned int /*length*/);
using nvmlSystemGetNVMLVersion_t = nvmlReturn_t (*)(char* /*version*/, unsigned int /*length*/);
using nvmlSystemGetDriverVersion_t = nvmlReturn_t (*)(char* /*version*/, unsigned int /*length*/);
using nvmlDeviceGetClockInfo_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int /*clockType*/, unsigned int* /*clockMHz*/);
using nvmlDeviceGetMaxClockInfo_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int /*clockType*/, unsigned int* /*clockMHz*/);
using nvmlDeviceGetSupportedMemoryClocks_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*count*/, unsigned int* /*clocksMHz*/);
using nvmlDeviceGetSupportedGraphicsClocks_t = nvmlReturn_t (*) (
  nvmlDevice_t, unsigned int /*memoryClockMHz*/, unsigned int* /*count*/, unsigned int* /*clocksMHz*/);
// NVML uses a versioned structure for this query, even on older drivers.
struct nvmlDevicePerfModes_v1_t {
  unsigned version;
  char str[2048];
};
using nvmlDeviceGetPerformanceModes_t = nvmlReturn_t (*)(nvmlDevice_t, nvmlDevicePerfModes_v1_t*);
using nvmlDeviceGetCudaComputeCapability_t = nvmlReturn_t (*)(nvmlDevice_t, int* /*major*/, int* /*minor*/);
using nvmlDeviceGetPowerManagementLimitConstraints_t = nvmlReturn_t (*)(
  nvmlDevice_t, unsigned int* /*minLimitMilliWatts*/, unsigned int* /*maxLimitMilliWatts*/);
using nvmlDeviceGetMemoryBusWidth_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*busWidthBits*/);
using nvmlDeviceGetMultiProcessorCount_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*count*/);
using nvmlDeviceGetEncoderUtilization_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*util*/, unsigned int* /*samplingPeriodUs*/);
using nvmlDeviceGetDecoderUtilization_t = nvmlReturn_t (*)(nvmlDevice_t, unsigned int* /*util*/, unsigned int* /*samplingPeriodUs*/);
template<class Info>
using ProcessQuery = nvmlReturn_t (*)(nvmlDevice_t, unsigned int*, Info*);
using nvmlDeviceGetProcessUtilization_t = nvmlReturn_t (*) (
  nvmlDevice_t, nvmlProcessUtilizationSample_t* /*samples*/, unsigned int* /*count*/, unsigned long long /*lastSeen*/);

struct NvmlApi {
  std::unique_ptr<platform::DynamicLibrary> lib;
  nvml::CounterApi counters;
  nvmlInit_v2_t nvmlInit_v2 = nullptr;
  nvmlShutdown_t nvmlShutdown = nullptr;
  nvmlDeviceGetCount_v2_t nvmlDeviceGetCount_v2 = nullptr;
  nvmlDeviceGetHandleByIndex_v2_t nvmlDeviceGetHandleByIndex_v2 = nullptr;
  nvmlDeviceGetUtilizationRates_t nvmlDeviceGetUtilizationRates = nullptr;
  nvmlDeviceGetMemoryInfo_t nvmlDeviceGetMemoryInfo = nullptr;
  nvmlDeviceGetPowerUsage_t nvmlDeviceGetPowerUsage = nullptr;
  nvmlDeviceGetTemperature_t nvmlDeviceGetTemperature = nullptr;
  nvmlDeviceGetPowerState_t nvmlDeviceGetPowerState = nullptr;
  nvmlDeviceGetPcieThroughput_t nvmlDeviceGetPcieThroughput = nullptr;
  nvmlDeviceGetCurrPcieLinkGeneration_t nvmlDeviceGetCurrPcieLinkGeneration = nullptr;
  nvmlDeviceGetCurrPcieLinkWidth_t nvmlDeviceGetCurrPcieLinkWidth = nullptr;
  nvmlDeviceGetPciInfo_v3_t nvmlDeviceGetPciInfo_v3 = nullptr;
  nvmlDeviceGetName_t nvmlDeviceGetName = nullptr;
  nvmlSystemGetNVMLVersion_t nvmlSystemGetNVMLVersion = nullptr;
  nvmlSystemGetDriverVersion_t nvmlSystemGetDriverVersion = nullptr;

  // Optional extras.
  nvmlDeviceGetClockInfo_t nvmlDeviceGetClockInfo = nullptr;
  nvmlDeviceGetMaxClockInfo_t nvmlDeviceGetMaxClockInfo = nullptr;
  nvmlDeviceGetSupportedMemoryClocks_t nvmlDeviceGetSupportedMemoryClocks = nullptr;
  nvmlDeviceGetSupportedGraphicsClocks_t nvmlDeviceGetSupportedGraphicsClocks = nullptr;
  nvmlDeviceGetPerformanceModes_t nvmlDeviceGetPerformanceModes = nullptr;
  nvmlDeviceGetCudaComputeCapability_t nvmlDeviceGetCudaComputeCapability = nullptr;
  nvmlDeviceGetPowerManagementLimitConstraints_t nvmlDeviceGetPowerManagementLimitConstraints = nullptr;
  nvmlDeviceGetMemoryBusWidth_t nvmlDeviceGetMemoryBusWidth = nullptr;
  nvmlDeviceGetMultiProcessorCount_t nvmlDeviceGetMultiProcessorCount = nullptr;
  nvmlDeviceGetEncoderUtilization_t nvmlDeviceGetEncoderUtilization = nullptr;
  nvmlDeviceGetDecoderUtilization_t nvmlDeviceGetDecoderUtilization = nullptr;
  ProcessQuery<nvmlProcessInfo_v1_t> nvmlDeviceGetGraphicsRunningProcesses = nullptr;
  ProcessQuery<nvmlProcessInfo_t> nvmlDeviceGetGraphicsRunningProcesses_v2 = nullptr;
  ProcessQuery<nvmlProcessInfo_t> nvmlDeviceGetGraphicsRunningProcesses_v3 = nullptr;
  ProcessQuery<nvmlProcessInfo_v1_t> nvmlDeviceGetComputeRunningProcesses = nullptr;
  ProcessQuery<nvmlProcessInfo_t> nvmlDeviceGetComputeRunningProcesses_v2 = nullptr;
  ProcessQuery<nvmlProcessInfo_t> nvmlDeviceGetComputeRunningProcesses_v3 = nullptr;
  nvmlDeviceGetProcessUtilization_t nvmlDeviceGetProcessUtilization = nullptr;

  bool ok() const {
    return lib && nvmlInit_v2 && nvmlShutdown && nvmlDeviceGetCount_v2 && nvmlDeviceGetHandleByIndex_v2;
  }
};

// Enum values from nvml.h (nvmlClockType_t).
constexpr unsigned int NVML_CLOCK_GRAPHICS = 0;
constexpr unsigned int NVML_CLOCK_MEM = 2;

// Counter values from nvml.h (nvmlPcieUtilCounter_t). Keep as integers to avoid including the header.
constexpr unsigned int NVML_PCIE_UTIL_TX_BYTES = 0;
constexpr unsigned int NVML_PCIE_UTIL_RX_BYTES = 1;

static void* loadSym(platform::DynamicLibrary* lib, const char* name) {
  return lib ? lib->getSymbol(name) : nullptr;
}

static NvmlApi loadNvmlApi() {
  NvmlApi a;

#if !defined(AI_Z_ENABLE_NVML)
  return a;
#else
  std::vector<const char*> candidates;
  candidates.push_back(platform::nvmlLibraryName());
#if defined(AI_Z_PLATFORM_LINUX)
  candidates.push_back("libnvidia-ml.so");
#endif

  a.lib = platform::loadLibrary(candidates, nullptr);
  if (!a.lib || !a.lib->isValid()) return a;

  a.nvmlInit_v2 = reinterpret_cast<nvmlInit_v2_t>(loadSym(a.lib.get(), "nvmlInit_v2"));
  a.nvmlShutdown = reinterpret_cast<nvmlShutdown_t>(loadSym(a.lib.get(), "nvmlShutdown"));
  a.nvmlDeviceGetCount_v2 = reinterpret_cast<nvmlDeviceGetCount_v2_t>(loadSym(a.lib.get(), "nvmlDeviceGetCount_v2"));
  a.nvmlDeviceGetHandleByIndex_v2 = reinterpret_cast<nvmlDeviceGetHandleByIndex_v2_t>(loadSym(a.lib.get(), "nvmlDeviceGetHandleByIndex_v2"));
  a.nvmlDeviceGetUtilizationRates = reinterpret_cast<nvmlDeviceGetUtilizationRates_t>(loadSym(a.lib.get(), "nvmlDeviceGetUtilizationRates"));
  a.nvmlDeviceGetMemoryInfo = reinterpret_cast<nvmlDeviceGetMemoryInfo_t>(loadSym(a.lib.get(), "nvmlDeviceGetMemoryInfo"));
  a.nvmlDeviceGetPowerUsage = reinterpret_cast<nvmlDeviceGetPowerUsage_t>(loadSym(a.lib.get(), "nvmlDeviceGetPowerUsage"));
  a.nvmlDeviceGetTemperature = reinterpret_cast<nvmlDeviceGetTemperature_t>(loadSym(a.lib.get(), "nvmlDeviceGetTemperature"));
  if (!a.lib->loadSymbol("nvmlDeviceGetPerformanceState", a.nvmlDeviceGetPowerState))
    a.lib->loadSymbol("nvmlDeviceGetPowerState", a.nvmlDeviceGetPowerState);
  a.nvmlDeviceGetPcieThroughput = reinterpret_cast<nvmlDeviceGetPcieThroughput_t>(loadSym(a.lib.get(), "nvmlDeviceGetPcieThroughput"));
  a.nvmlDeviceGetPciInfo_v3 = reinterpret_cast<nvmlDeviceGetPciInfo_v3_t>(loadSym(a.lib.get(), "nvmlDeviceGetPciInfo_v3"));
  a.nvmlDeviceGetName = reinterpret_cast<nvmlDeviceGetName_t>(loadSym(a.lib.get(), "nvmlDeviceGetName"));

  // Optional extras (best-effort).
  a.nvmlDeviceGetClockInfo = reinterpret_cast<nvmlDeviceGetClockInfo_t>(loadSym(a.lib.get(), "nvmlDeviceGetClockInfo"));
  a.counters.clock = a.nvmlDeviceGetClockInfo;
  a.lib->loadSymbol("nvmlDeviceGetFieldValues", a.counters.fields);
  a.lib->loadSymbol("nvmlDeviceGetJpgUtilization", a.counters.jpeg);
  a.lib->loadSymbol("nvmlDeviceGetOfaUtilization", a.counters.ofa);
  a.lib->loadSymbol("nvmlDeviceGetFanSpeed", a.counters.fanSpeed);
  a.lib->loadSymbol("nvmlDeviceGetFanSpeedRPM", a.counters.fanRpm);
  a.lib->loadSymbol("nvmlDeviceGetBAR1MemoryInfo", a.counters.bar1);
  if (!a.lib->loadSymbol("nvmlDeviceGetCurrentClocksEventReasons", a.counters.clockEvents))
    a.lib->loadSymbol("nvmlDeviceGetCurrentClocksThrottleReasons", a.counters.clockEvents);
  a.lib->loadSymbol("nvmlDeviceGetEnforcedPowerLimit", a.counters.powerLimit);
  a.lib->loadSymbol("nvmlDeviceGetTotalEnergyConsumption", a.counters.energy);
  a.lib->loadSymbol("nvmlDeviceGetPcieReplayCounter", a.counters.pcieReplays);
  a.nvmlDeviceGetMaxClockInfo = reinterpret_cast<nvmlDeviceGetMaxClockInfo_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetMaxClockInfo"));
  a.nvmlDeviceGetSupportedMemoryClocks = reinterpret_cast<nvmlDeviceGetSupportedMemoryClocks_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetSupportedMemoryClocks"));
  a.nvmlDeviceGetSupportedGraphicsClocks = reinterpret_cast<nvmlDeviceGetSupportedGraphicsClocks_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetSupportedGraphicsClocks"));
  a.nvmlDeviceGetPerformanceModes = reinterpret_cast<nvmlDeviceGetPerformanceModes_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetPerformanceModes"));
  a.nvmlDeviceGetCudaComputeCapability = reinterpret_cast<nvmlDeviceGetCudaComputeCapability_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetCudaComputeCapability"));
  a.nvmlDeviceGetMultiProcessorCount = reinterpret_cast<nvmlDeviceGetMultiProcessorCount_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetMultiProcessorCount"));
  a.nvmlDeviceGetPowerManagementLimitConstraints = reinterpret_cast<nvmlDeviceGetPowerManagementLimitConstraints_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetPowerManagementLimitConstraints"));
  a.nvmlDeviceGetMemoryBusWidth = reinterpret_cast<nvmlDeviceGetMemoryBusWidth_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetMemoryBusWidth"));
  a.nvmlDeviceGetEncoderUtilization = reinterpret_cast<nvmlDeviceGetEncoderUtilization_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetEncoderUtilization"));
  a.nvmlDeviceGetDecoderUtilization = reinterpret_cast<nvmlDeviceGetDecoderUtilization_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetDecoderUtilization"));
    a.nvmlDeviceGetGraphicsRunningProcesses_v3 = reinterpret_cast<ProcessQuery<nvmlProcessInfo_t>>(
      loadSym(a.lib.get(), "nvmlDeviceGetGraphicsRunningProcesses_v3"));
    a.nvmlDeviceGetGraphicsRunningProcesses_v2 = reinterpret_cast<ProcessQuery<nvmlProcessInfo_t>>(
      loadSym(a.lib.get(), "nvmlDeviceGetGraphicsRunningProcesses_v2"));
    a.nvmlDeviceGetGraphicsRunningProcesses = reinterpret_cast<ProcessQuery<nvmlProcessInfo_v1_t>>(
      loadSym(a.lib.get(), "nvmlDeviceGetGraphicsRunningProcesses"));
    a.nvmlDeviceGetComputeRunningProcesses_v3 = reinterpret_cast<ProcessQuery<nvmlProcessInfo_t>>(
      loadSym(a.lib.get(), "nvmlDeviceGetComputeRunningProcesses_v3"));
    a.nvmlDeviceGetComputeRunningProcesses_v2 = reinterpret_cast<ProcessQuery<nvmlProcessInfo_t>>(
      loadSym(a.lib.get(), "nvmlDeviceGetComputeRunningProcesses_v2"));
    a.nvmlDeviceGetComputeRunningProcesses = reinterpret_cast<ProcessQuery<nvmlProcessInfo_v1_t>>(
      loadSym(a.lib.get(), "nvmlDeviceGetComputeRunningProcesses"));
    a.nvmlDeviceGetProcessUtilization = reinterpret_cast<nvmlDeviceGetProcessUtilization_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetProcessUtilization"));

  // Optional system queries.
    a.nvmlSystemGetNVMLVersion = reinterpret_cast<nvmlSystemGetNVMLVersion_t>(
      loadSym(a.lib.get(), "nvmlSystemGetNVMLVersion"));
    a.nvmlSystemGetDriverVersion = reinterpret_cast<nvmlSystemGetDriverVersion_t>(
      loadSym(a.lib.get(), "nvmlSystemGetDriverVersion"));

  // Optional (not required for a.ok()).
    a.nvmlDeviceGetCurrPcieLinkGeneration = reinterpret_cast<nvmlDeviceGetCurrPcieLinkGeneration_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetCurrPcieLinkGeneration"));
    a.nvmlDeviceGetCurrPcieLinkWidth = reinterpret_cast<nvmlDeviceGetCurrPcieLinkWidth_t>(
      loadSym(a.lib.get(), "nvmlDeviceGetCurrPcieLinkWidth"));

  return a;
#endif
}

static NvmlApi& api() {
  // A hardware refresh and the sampler can request their first session concurrently.
  static NvmlApi instance = loadNvmlApi();
  return instance;
}

struct NvmlSession {
  NvmlSession() {
    NvmlApi& a = api();
    if (!a.ok()) return;
    inited = (a.nvmlInit_v2() == NVML_SUCCESS);
  }

  ~NvmlSession() {
    NvmlApi& a = api();
    if (!inited || !a.ok()) return;
    (void)a.nvmlShutdown();
  }

  bool inited = false;
};

static std::optional<std::string> readNvmlGpuNameForGpuUnsafe(unsigned int index) {
  NvmlApi& a = api();
  if (!a.ok() || !a.nvmlDeviceGetName) return std::nullopt;

  NvmlSession sess;
  if (!sess.inited) return std::nullopt;

  nvmlDevice_t dev{};
  if (a.nvmlDeviceGetHandleByIndex_v2(index, &dev) != NVML_SUCCESS) return std::nullopt;

  char buf[128]{};
  if (a.nvmlDeviceGetName(dev, buf, static_cast<unsigned int>(sizeof(buf))) != NVML_SUCCESS) return std::nullopt;
  const std::string s(buf);
  if (s.empty()) return std::nullopt;
  return s;
}

static double bytesToGiB(std::uint64_t b) {
  return static_cast<double>(b) / (1024.0 * 1024.0 * 1024.0);
}

static std::optional<unsigned int> maxSupportedMemoryClockMHz(nvmlDevice_t dev, NvmlApi& a) {
  if (!a.nvmlDeviceGetSupportedMemoryClocks) return std::nullopt;

  unsigned int count = 0;
  (void)a.nvmlDeviceGetSupportedMemoryClocks(dev, &count, nullptr);
  if (count == 0) return std::nullopt;

  std::vector<unsigned int> clocks(count);
  if (a.nvmlDeviceGetSupportedMemoryClocks(dev, &count, clocks.data()) != NVML_SUCCESS || count == 0) return std::nullopt;

  unsigned int best = 0;
  for (unsigned int i = 0; i < count; ++i) best = std::max(best, clocks[i]);
  return (best > 0) ? std::optional<unsigned int>(best) : std::nullopt;
}

static std::optional<unsigned int> maxSupportedGraphicsClockMHz(nvmlDevice_t dev, NvmlApi& a) {
  if (!a.nvmlDeviceGetSupportedMemoryClocks || !a.nvmlDeviceGetSupportedGraphicsClocks) return std::nullopt;

  unsigned int memCount = 0;
  (void)a.nvmlDeviceGetSupportedMemoryClocks(dev, &memCount, nullptr);
  if (memCount == 0) return std::nullopt;

  std::vector<unsigned int> memClocks(memCount);
  if (a.nvmlDeviceGetSupportedMemoryClocks(dev, &memCount, memClocks.data()) != NVML_SUCCESS || memCount == 0) return std::nullopt;

  unsigned int best = 0;
  for (unsigned int i = 0; i < memCount; ++i) {
    const unsigned int memClock = memClocks[i];
    if (memClock == 0) continue;

    unsigned int gfxCount = 0;
    (void)a.nvmlDeviceGetSupportedGraphicsClocks(dev, memClock, &gfxCount, nullptr);
    if (gfxCount == 0) continue;

    std::vector<unsigned int> gfxClocks(gfxCount);
    if (a.nvmlDeviceGetSupportedGraphicsClocks(dev, memClock, &gfxCount, gfxClocks.data()) != NVML_SUCCESS || gfxCount == 0) {
      continue;
    }

    for (unsigned int j = 0; j < gfxCount; ++j) best = std::max(best, gfxClocks[j]);
  }

  return (best > 0) ? std::optional<unsigned int>(best) : std::nullopt;
}

static unsigned maxClockMHz(nvmlDevice_t device, NvmlApi& a, unsigned type) {
  unsigned mhz = 0;
  if (a.nvmlDeviceGetMaxClockInfo &&
      a.nvmlDeviceGetMaxClockInfo(device, type, &mhz) == NVML_SUCCESS && mhz) return mhz;
  return (type == NVML_CLOCK_MEM ? maxSupportedMemoryClockMHz(device, a)
                                 : maxSupportedGraphicsClockMHz(device, a)).value_or(0);
}

static unsigned maxMemoryTransferRateMTs(nvmlDevice_t dev, NvmlApi& a) {
  if (!a.nvmlDeviceGetPerformanceModes) return 0;
  nvmlDevicePerfModes_v1_t modes{};
  modes.version = sizeof(modes) | (1u << 24);  // NVML_STRUCT_VERSION(DevicePerfModes, 1)
  if (a.nvmlDeviceGetPerformanceModes(dev, &modes) != NVML_SUCCESS) return 0;
  modes.str[sizeof(modes.str) - 1] = 0;
  return hw::maxTransferRateMTs(modes.str);
}

// No owning pointers cross the Linux probe boundary. Keep presence on the
// wire, including successful zero readings. Only the legacy API needs a
// complete record and the extra hardware specifications.
struct NvmlReading : GpuDeviceCounters {
  unsigned devices = 1;
  std::optional<double> gpuUtilPct, memUtilPct, memUsedGiB, memTotalGiB, powerWatts, tempC;
  std::optional<double> encoderUtilPct, decoderUtilPct;
  std::optional<unsigned> pstate, gpuClockMHz, memClockMHz;
  std::optional<NvmlPcieThroughput> traffic;
  unsigned memTransferRateMHz = 0, smMajor = 0, smMinor = 0, multiprocessorCount = 0;
  double maxPowerLimitWatts = 0, maxMemBandwidthGBps = 0;
  unsigned memBusWidthBits = 0;

  bool complete() const {
    return gpuUtilPct && memUtilPct && memUsedGiB && memTotalGiB && powerWatts && tempC;
  }
};
using OptReading = std::optional<NvmlReading>;
static_assert(std::is_trivially_copyable_v<OptReading>);

static NvmlReading readNvmlTelemetryWithSession(nvmlDevice_t dev, NvmlApi& a, bool specs) {
  NvmlReading t;
  nvmlUtilization_t util{};
  nvmlMemory_t mem{};
  unsigned mw = 0, tc = 0, ps = 0;
  if (a.nvmlDeviceGetUtilizationRates && a.nvmlDeviceGetUtilizationRates(dev, &util) == NVML_SUCCESS) {
    t.gpuUtilPct = util.gpu;
    t.memUtilPct = util.memory;
  }
  if (a.nvmlDeviceGetMemoryInfo && a.nvmlDeviceGetMemoryInfo(dev, &mem) == NVML_SUCCESS) {
    t.memUsedGiB = bytesToGiB(mem.used);
    t.memTotalGiB = bytesToGiB(mem.total);
  }
  if (a.nvmlDeviceGetPowerUsage && a.nvmlDeviceGetPowerUsage(dev, &mw) == NVML_SUCCESS)
    t.powerWatts = mw / 1000.0;
  if (a.nvmlDeviceGetTemperature && a.nvmlDeviceGetTemperature(dev, NVML_TEMPERATURE_GPU, &tc) == NVML_SUCCESS)
    t.tempC = tc;
  // NVML_PSTATE_UNKNOWN (32) is outside the valid P0 through P15 range.
  if (a.nvmlDeviceGetPowerState && a.nvmlDeviceGetPowerState(dev, &ps) == NVML_SUCCESS && ps <= 15)
    t.pstate = ps;
  if (a.nvmlDeviceGetEncoderUtilization) {
    unsigned int utilEnc = 0;
    unsigned int periodUs = 0;
    if (a.nvmlDeviceGetEncoderUtilization(dev, &utilEnc, &periodUs) == NVML_SUCCESS) {
      t.encoderUtilPct = static_cast<double>(utilEnc);
    }
  }
  if (a.nvmlDeviceGetDecoderUtilization) {
    unsigned int utilDec = 0;
    unsigned int periodUs = 0;
    if (a.nvmlDeviceGetDecoderUtilization(dev, &utilDec, &periodUs) == NVML_SUCCESS) {
      t.decoderUtilPct = static_cast<double>(utilDec);
    }
  }

  // Report CURRENT clocks when available.
  if (a.nvmlDeviceGetClockInfo) {
    unsigned int mhz = 0;
    if (a.nvmlDeviceGetClockInfo(dev, NVML_CLOCK_GRAPHICS, &mhz) == NVML_SUCCESS && mhz > 0) {
      t.gpuClockMHz = mhz;
    }
    mhz = 0;
    if (a.nvmlDeviceGetClockInfo(dev, NVML_CLOCK_MEM, &mhz) == NVML_SUCCESS && mhz > 0) {
      t.memClockMHz = mhz;
    }
  }

  if (!specs) return t;
  t.memTransferRateMHz = maxMemoryTransferRateMTs(dev, a);

  if (a.nvmlDeviceGetCudaComputeCapability) {
    int major = 0;
    int minor = 0;
    if (a.nvmlDeviceGetCudaComputeCapability(dev, &major, &minor) == NVML_SUCCESS && major > 0 && minor >= 0) {
      t.smMajor = static_cast<unsigned int>(major);
      t.smMinor = static_cast<unsigned int>(minor);
    }
  }

  if (a.nvmlDeviceGetMultiProcessorCount) {
    unsigned int count = 0;
    if (a.nvmlDeviceGetMultiProcessorCount(dev, &count) == NVML_SUCCESS && count > 0) {
      t.multiprocessorCount = count;
    }
  }

  // Max power limit (W) via constraints.
  if (a.nvmlDeviceGetPowerManagementLimitConstraints) {
    unsigned int minMw = 0;
    unsigned int maxMw = 0;
    if (a.nvmlDeviceGetPowerManagementLimitConstraints(dev, &minMw, &maxMw) == NVML_SUCCESS && maxMw > 0) {
      t.maxPowerLimitWatts = static_cast<double>(maxMw) / 1000.0;
    }
  }

  // Max memory bandwidth (GB/s) derived from max memory clock and bus width.
  if (a.nvmlDeviceGetMemoryBusWidth) {
    unsigned int bits = 0;
    if (a.nvmlDeviceGetMemoryBusWidth(dev, &bits) == NVML_SUCCESS && bits > 0) {
      t.memBusWidthBits = bits;
    }
  }

  if (t.memBusWidthBits > 0) {
    // Never use the live clock to estimate a hardware limit.
    const auto rate = t.memTransferRateMHz ? t.memTransferRateMHz : 2.0 * maxClockMHz(dev, a, NVML_CLOCK_MEM);
    t.maxMemBandwidthGBps = rate * t.memBusWidthBits / 8000;
  }

  return t;
}

// Forward declarations for helpers defined later in this file.
static std::optional<NvmlPcieThroughput> readNvmlPcieThroughputWithSession(nvmlDevice_t dev, NvmlApi& a);
static std::optional<NvmlPcieLink> readNvmlPcieLinkWithSession(nvmlDevice_t dev, NvmlApi& a);

// ---- Unsafe (in-process) implementations ----
static std::optional<unsigned int> nvmlGpuCountUnsafe() {
  NvmlApi& a = api();
  if (!a.ok()) return std::nullopt;

  NvmlSession sess;
  if (!sess.inited) return std::nullopt;

  unsigned int count = 0;
  if (a.nvmlDeviceGetCount_v2(&count) != NVML_SUCCESS) return std::nullopt;
  return count;
}

static OptReading readNvmlTelemetryForGpuUnsafe(unsigned index, nvml::CounterSelection selected,
                                                bool traffic, bool specs) {
  NvmlApi& a = api();
  if (!a.ok()) return std::nullopt;

  NvmlSession sess;
  if (!sess.inited) return std::nullopt;

  unsigned int count = 0;
  if (a.nvmlDeviceGetCount_v2(&count) != NVML_SUCCESS) return std::nullopt;
  if (count == 0 || index >= count) return std::nullopt;

  nvmlDevice_t dev{};
  if (a.nvmlDeviceGetHandleByIndex_v2(index, &dev) != NVML_SUCCESS) return std::nullopt;
  auto telemetry = readNvmlTelemetryWithSession(dev, a, specs);
  static_cast<GpuDeviceCounters&>(telemetry) = nvml::readCounters(dev, a.counters, selected);
  if (selected.pcieLink) {
    if (const auto link = readNvmlPcieLinkWithSession(dev, a)) {
      telemetry.pcieLinkGen = link->generation;
      telemetry.pcieLinkWidth = link->width;
    }
  }
  if (traffic) telemetry.traffic = readNvmlPcieThroughputWithSession(dev, a);
  return telemetry;
}

static OptReading readNvmlTelemetryUnsafe() {
  NvmlApi& a = api();
  if (!a.ok()) return std::nullopt;

  NvmlSession sess;
  if (!sess.inited) return std::nullopt;

  unsigned int count = 0;
  if (a.nvmlDeviceGetCount_v2(&count) != NVML_SUCCESS) return std::nullopt;
  if (count == 0) return std::nullopt;

  NvmlReading agg;
  agg.devices = count;
  // Partial sums would make a missing board appear to have zero capacity
  // or power. Maxima can still use the available readings.
  unsigned memoryCount = 0, powerCount = 0;
  for (unsigned int i = 0; i < count; ++i) {
    nvmlDevice_t dev{};
    if (a.nvmlDeviceGetHandleByIndex_v2(i, &dev) != NVML_SUCCESS) continue;
    const auto t = readNvmlTelemetryWithSession(dev, a, false);
    agg.gpuUtilPct = std::max(agg.gpuUtilPct, t.gpuUtilPct);
    agg.memUtilPct = std::max(agg.memUtilPct, t.memUtilPct);
    if (t.memUsedGiB && t.memTotalGiB) {
      ++memoryCount;
      agg.memUsedGiB = agg.memUsedGiB.value_or(0) + *t.memUsedGiB;
      agg.memTotalGiB = agg.memTotalGiB.value_or(0) + *t.memTotalGiB;
    }
    if (t.powerWatts) {
      ++powerCount;
      agg.powerWatts = agg.powerWatts.value_or(0) + *t.powerWatts;
    }
    agg.tempC = std::max(agg.tempC, t.tempC);
    if (t.pstate && (!agg.pstate || t.pstate < agg.pstate)) agg.pstate = t.pstate;
  }
  if (memoryCount != count) agg.memUsedGiB = agg.memTotalGiB = std::nullopt;
  if (powerCount != count) agg.powerWatts.reset();
  return agg;
}

static std::optional<NvmlPcieThroughput> readNvmlPcieThroughputForGpuUnsafe(unsigned int index) {
  NvmlApi& a = api();
  if (!a.ok()) return std::nullopt;

  NvmlSession sess;
  if (!sess.inited) return std::nullopt;

  unsigned int count = 0;
  if (a.nvmlDeviceGetCount_v2(&count) != NVML_SUCCESS) return std::nullopt;
  if (count == 0 || index >= count) return std::nullopt;

  nvmlDevice_t dev{};
  if (a.nvmlDeviceGetHandleByIndex_v2(index, &dev) != NVML_SUCCESS) return std::nullopt;
  return readNvmlPcieThroughputWithSession(dev, a);
}

static std::optional<NvmlPcieLink> readNvmlPcieLinkForGpuUnsafe(unsigned int index) {
  NvmlApi& a = api();
  if (!a.ok()) return std::nullopt;

  NvmlSession sess;
  if (!sess.inited) return std::nullopt;

  unsigned int count = 0;
  if (a.nvmlDeviceGetCount_v2(&count) != NVML_SUCCESS) return std::nullopt;
  if (count == 0 || index >= count) return std::nullopt;

  nvmlDevice_t dev{};
  if (a.nvmlDeviceGetHandleByIndex_v2(index, &dev) != NVML_SUCCESS) return std::nullopt;
  return readNvmlPcieLinkWithSession(dev, a);
}

static std::optional<NvmlPcieThroughput> readNvmlPcieThroughputUnsafe() {
  NvmlApi& a = api();
  if (!a.ok()) return std::nullopt;

  NvmlSession sess;
  if (!sess.inited) return std::nullopt;

  unsigned int count = 0;
  if (a.nvmlDeviceGetCount_v2(&count) != NVML_SUCCESS) return std::nullopt;
  if (count == 0) return std::nullopt;

  NvmlPcieThroughput agg;
  bool any = false;
  for (unsigned int i = 0; i < count; ++i) {
    nvmlDevice_t dev{};
    if (a.nvmlDeviceGetHandleByIndex_v2(i, &dev) != NVML_SUCCESS) continue;
    const auto t = readNvmlPcieThroughputWithSession(dev, a);
    if (!t) continue;
    agg.rxMBps += t->rxMBps;
    agg.txMBps += t->txMBps;
    any = true;
  }
  if (!any) return std::nullopt;
  return agg;
}

static std::optional<std::string> readNvmlSystemStringUnsafe(nvmlReturn_t (*fn)(char*, unsigned int)) {
  if (!fn) return std::nullopt;

  NvmlApi& a = api();
  if (!a.ok()) return std::nullopt;

  NvmlSession sess;
  if (!sess.inited) return std::nullopt;

  std::array<char, 128> buf{};
  if (fn(buf.data(), static_cast<unsigned int>(buf.size())) != NVML_SUCCESS) return std::nullopt;
  buf.back() = '\0';

  const std::string s(buf.data());
  if (s.empty()) return std::nullopt;
  return s;
}

static std::optional<NvmlPcieThroughput> readNvmlPcieThroughputWithSession(nvmlDevice_t dev, NvmlApi& a) {
  if (!a.nvmlDeviceGetPcieThroughput) return std::nullopt;

  unsigned int rxKBps = 0;
  unsigned int txKBps = 0;

  if (a.nvmlDeviceGetPcieThroughput(dev, NVML_PCIE_UTIL_RX_BYTES, &rxKBps) != NVML_SUCCESS) return std::nullopt;
  if (a.nvmlDeviceGetPcieThroughput(dev, NVML_PCIE_UTIL_TX_BYTES, &txKBps) != NVML_SUCCESS) return std::nullopt;

  NvmlPcieThroughput t;
  t.rxMBps = static_cast<double>(rxKBps) / 1024.0;
  t.txMBps = static_cast<double>(txKBps) / 1024.0;
  return t;
}

static std::optional<NvmlPcieLink> readNvmlPcieLinkWithSession(nvmlDevice_t dev, NvmlApi& a) {
  if (!a.nvmlDeviceGetCurrPcieLinkGeneration || !a.nvmlDeviceGetCurrPcieLinkWidth) return std::nullopt;

  unsigned int gen = 0;
  unsigned int width = 0;

  if (a.nvmlDeviceGetCurrPcieLinkGeneration(dev, &gen) != NVML_SUCCESS) return std::nullopt;
  if (a.nvmlDeviceGetCurrPcieLinkWidth(dev, &width) != NVML_SUCCESS) return std::nullopt;

  if (gen == 0 || width == 0) return std::nullopt;

  NvmlPcieLink l;
  l.generation = gen;
  l.width = width;
  return l;
}

// NVML GPM v1 ABI. SM utilization measures busy streaming multiprocessors,
// independently of the time during which any GPU kernel was running.
using GpmSample = struct nvmlGpmSample_st*;
struct GpmSupport {
  unsigned int version = 1;
  unsigned int supported = 0;
};
struct GpmMetric {
  unsigned int id;
  nvmlReturn_t status;
  double value;
  char *shortName, *longName, *unit;
};
struct GpmRequest {
  unsigned int version = 1;
  unsigned int count = 1;
  GpmSample previous, current;
  GpmMetric metrics[477];  // NVML_GPM_METRIC_MAX in nvml.h (GPM v1).
};

struct SmCounter {
  std::optional<NvmlSession> session;
  nvmlDevice_t device = nullptr;
  GpmSample previous = nullptr;
  GpmSample current = nullptr;
  bool primed = false;
  nvmlReturn_t (*release)(GpmSample) = nullptr;
  nvmlReturn_t (*sample)(nvmlDevice_t, GpmSample) = nullptr;
  nvmlReturn_t (*metrics)(GpmRequest*) = nullptr;

  ~SmCounter() {
    auto guard = inProcessNvmlCall();
    if (previous) release(previous);
    if (current) release(current);
    session.reset();
  }

  std::optional<double> read() {
    auto guard = inProcessNvmlCall();
    // Use consecutive 500 ms GPU polls. GPM requires more than 100 ms
    // between samples. A failed read breaks the interval.
    if (sample(device, current) != NVML_SUCCESS) {
      primed = false;
      return std::nullopt;
    }
    GpmRequest request{};
    request.previous = previous;
    request.current = current;
    std::swap(previous, current);
    if (!std::exchange(primed, true)) return std::nullopt;
    constexpr unsigned int smUtil = 2;  // NVML_GPM_METRIC_SM_UTIL
    auto& metric = request.metrics[0];
    metric.id = smUtil;
    if (metrics(&request) != NVML_SUCCESS || metric.status != NVML_SUCCESS ||
        !std::isfinite(metric.value) || metric.value < 0 || metric.value > 100)
      return std::nullopt;
    return metric.value;
  }
};

}  // namespace

NvmlSmSampler makeNvmlSmSampler(unsigned int index) {
  // Release the call guard before destroying a partially initialized counter.
  auto counter = std::make_shared<SmCounter>();
  auto guard = inProcessNvmlCall();
  auto& a = api();
  auto* lib = a.lib.get();
  using Query = nvmlReturn_t (*)(nvmlDevice_t, GpmSupport*);
  using Allocate = nvmlReturn_t (*)(GpmSample*);
  const auto query = reinterpret_cast<Query>(loadSym(lib, "nvmlGpmQueryDeviceSupport"));
  if (!query) return {};
  GpmSupport support;
  if (!counter->session.emplace().inited ||
      a.nvmlDeviceGetHandleByIndex_v2(index, &counter->device) != NVML_SUCCESS ||
      query(counter->device, &support) != NVML_SUCCESS || !support.supported)
    return {};

  const auto allocate = reinterpret_cast<Allocate>(loadSym(lib, "nvmlGpmSampleAlloc"));
  counter->release = reinterpret_cast<decltype(counter->release)>(loadSym(lib, "nvmlGpmSampleFree"));
  counter->sample = reinterpret_cast<decltype(counter->sample)>(loadSym(lib, "nvmlGpmSampleGet"));
  counter->metrics = reinterpret_cast<decltype(counter->metrics)>(loadSym(lib, "nvmlGpmMetricsGet"));
  if (!allocate || !counter->release || !counter->sample || !counter->metrics ||
      allocate(&counter->previous) != NVML_SUCCESS || allocate(&counter->current) != NVML_SUCCESS)
    return {};
  return [counter] { return counter->read(); };
}

unsigned hw::maxTransferRateMTs(std::string_view modes) {
  // Drivers use both memTransferRatemax and lowercase spellings. Read only
  // complete numeric fields across all performance states.
  unsigned best = 0;
  while (!modes.empty()) {
    const auto sep = modes.find_first_of(",; \t\r\n");
    const auto token = modes.substr(0, sep);
    modes.remove_prefix(sep == modes.npos ? modes.size() : sep + 1);
    const auto eq = token.find('=');
    if (eq == token.npos) continue;
    const auto key = token.substr(0, eq);
    if (key != "memTransferRatemax" && key != "memTransferRate" &&
        key != "memtransferratemax" && key != "memtransferrate") continue;
    const char* end = token.data() + token.size();
    unsigned rate = 0;
    const auto [ptr, error] = std::from_chars(token.data() + eq + 1, end, rate);
    if (error == std::errc{} && ptr == end) best = std::max(best, rate);
  }
  return best;
}

// One session per board, independent of the live utilization, temperature and
// power counters. A failed optional query must not hide the other properties.
std::optional<hw::NvidiaSpecs> hw::readNvmlSpecs(unsigned index) {
  struct Message {
    bool valid = false;
    NvidiaSpecs specs;
  };
  static_assert(std::is_trivially_copyable_v<Message>);
  const auto msg = callWithTimeout<Message>([&](Message& out) {
    auto& a = api();
    NvmlSession session;
    nvmlDevice_t device{};
    if (!session.inited || a.nvmlDeviceGetHandleByIndex_v2(index, &device) != NVML_SUCCESS) return;
    out.valid = true;
    auto& s = out.specs;
    auto scalar = [&](const char* symbol) {
      nvmlReturn_t (*get)(nvmlDevice_t, unsigned*) = nullptr;
      unsigned value = 0;
      return a.lib->loadSymbol(symbol, get) && get(device, &value) == NVML_SUCCESS ? value : 0u;
    };
    auto string = [&](const char* symbol, auto& buffer) {
      nvmlDeviceGetName_t get = nullptr;
      if (a.lib->loadSymbol(symbol, get) && get(device, buffer, sizeof(buffer)) != NVML_SUCCESS)
        buffer[0] = 0;
      buffer[sizeof(buffer) - 1] = 0;
    };
    string("nvmlDeviceGetName", s.name);
    string("nvmlDeviceGetVbiosVersion", s.vbios);
    nvmlPciInfo_t pci{};
    if (a.nvmlDeviceGetPciInfo_v3 && a.nvmlDeviceGetPciInfo_v3(device, &pci) == NVML_SUCCESS)
      std::memcpy(s.pci, pci.busId, sizeof(s.pci) - 1);
    nvmlMemory_t memory{};
    if (a.nvmlDeviceGetMemoryInfo && a.nvmlDeviceGetMemoryInfo(device, &memory) == NVML_SUCCESS)
      s.memoryBytes = memory.total;
    s.architecture = scalar("nvmlDeviceGetArchitecture");
    s.cores = scalar("nvmlDeviceGetNumGpuCores");
    s.busBits = scalar("nvmlDeviceGetMemoryBusWidth");
    s.powerLimitMw = scalar("nvmlDeviceGetPowerManagementLimit");
    s.maxLinkGen = scalar("nvmlDeviceGetMaxPcieLinkGeneration");
    s.maxLinkWidth = scalar("nvmlDeviceGetMaxPcieLinkWidth");
    if (const auto link = readNvmlPcieLinkWithSession(device, a)) {
      s.linkWidth = link->width;
      s.linkGen = link->generation;
    }
    int major = 0, minor = 0;
    if (a.nvmlDeviceGetCudaComputeCapability &&
        a.nvmlDeviceGetCudaComputeCapability(device, &major, &minor) == NVML_SUCCESS && major > 0 && minor >= 0) {
      s.major = major;
      s.minor = minor;
    }
    unsigned low = 0, high = 0;
    if (a.nvmlDeviceGetPowerManagementLimitConstraints &&
        a.nvmlDeviceGetPowerManagementLimitConstraints(device, &low, &high) == NVML_SUCCESS) {
      s.minPowerMw = low;
      s.maxPowerMw = high;
    }
    s.graphicsMaxMHz = maxClockMHz(device, a, NVML_CLOCK_GRAPHICS);
    s.memoryMaxMHz = maxClockMHz(device, a, NVML_CLOCK_MEM);
    s.transferMaxMTs = maxMemoryTransferRateMTs(device, a);
  }, kNvmlCallTimeout);
  if (!msg || !msg->valid) return std::nullopt;
  return msg->specs;
}

std::optional<unsigned int> nvmlGpuCount() {
#if defined(AI_Z_PLATFORM_LINUX)
  const auto msg = callWithTimeout<OptU32Msg>(
      [&](OptU32Msg& out) {
        if (const auto r = nvmlGpuCountUnsafe()) {
          out.has = 1;
          out.v = static_cast<std::uint32_t>(*r);
        }
      },
      kNvmlCallTimeout);
  if (!msg || msg->has == 0) return std::nullopt;
  return static_cast<unsigned int>(msg->v);
#else
  return nvmlGpuCountUnsafe();
#endif
}

std::optional<unsigned int> nvmlGpuCountNoFork() {
  auto guard = inProcessNvmlCall();
  return nvmlGpuCountUnsafe();
}

static OptReading readDevice(unsigned index, nvml::CounterSelection selected, bool traffic, bool specs) {
  const auto msg = callWithTimeout<OptReading>([&](OptReading& out) {
    out = readNvmlTelemetryForGpuUnsafe(index, selected, traffic, specs);
  }, kNvmlCallTimeout);
  return msg.value_or(std::nullopt);
}

std::optional<metrics::GpuTelemetry> metrics::readNvmlGpuTelemetry(
    unsigned index, nvml::CounterSelection selected, bool traffic) {
  const auto nv = readDevice(index, selected, traffic, false);
  if (!nv) return std::nullopt;
  GpuTelemetry t;
  static_cast<GpuDeviceCounters&>(t) = *nv;
  t.source = "nvml";
  t.utilPct = nv->gpuUtilPct;
  t.memUtilPct = t.memActivityPct = nv->memUtilPct;
  t.vramUsedGiB = nv->memUsedGiB;
  t.vramTotalGiB = nv->memTotalGiB;
  t.watts = nv->powerWatts;
  t.tempC = nv->tempC;
  if (nv->pstate) t.pstate = "P" + std::to_string(*nv->pstate);
  t.gpuClockMHz = nv->gpuClockMHz;
  t.memClockMHz = nv->memClockMHz;
  t.encoderUtilPct = nv->encoderUtilPct;
  t.decoderUtilPct = nv->decoderUtilPct;
  if (nv->traffic) {
    t.pcieRxMBps = nv->traffic->rxMBps;
    t.pcieTxMBps = nv->traffic->txMBps;
  }
  return t;
}

static std::optional<NvmlTelemetry> completeRecord(const OptReading& r) {
  if (!r || !r->complete()) return std::nullopt;
  NvmlTelemetry t;
  static_cast<GpuDeviceCounters&>(t) = *r;
  t.gpuUtilPct = *r->gpuUtilPct;
  t.memUtilPct = *r->memUtilPct;
  t.memUsedGiB = *r->memUsedGiB;
  t.memTotalGiB = *r->memTotalGiB;
  t.powerWatts = *r->powerWatts;
  t.tempC = *r->tempC;
  if (r->pstate) t.pstate = "P" + std::to_string(*r->pstate);
  t.encoderUtilPct = r->encoderUtilPct.value_or(-1);
  t.decoderUtilPct = r->decoderUtilPct.value_or(-1);
  t.gpuClockMHz = r->gpuClockMHz.value_or(0);
  t.memClockMHz = r->memClockMHz.value_or(0);
  t.memTransferRateMHz = r->memTransferRateMHz;
  t.smMajor = r->smMajor;
  t.smMinor = r->smMinor;
  t.multiprocessorCount = r->multiprocessorCount;
  t.maxPowerLimitWatts = r->maxPowerLimitWatts;
  t.memBusWidthBits = r->memBusWidthBits;
  t.maxMemBandwidthGBps = r->maxMemBandwidthGBps;
  return t;
}

std::optional<NvmlTelemetry> readNvmlTelemetryForGpu(unsigned int index) {
  return completeRecord(readDevice(index, {}, false, true));
}

static OptReading readAggregate() {
  const auto msg = callWithTimeout<OptReading>([](OptReading& out) {
    out = readNvmlTelemetryUnsafe();
  }, kNvmlCallTimeout);
  return msg.value_or(std::nullopt);
}

std::optional<NvmlTelemetry> readNvmlTelemetry() {
  return completeRecord(readAggregate());
}

std::optional<nvml::Summary> nvml::summary() {
  const auto r = readAggregate();
  if (!r) return {};
  return Summary{r->devices, r->gpuUtilPct, r->memUtilPct, r->memTotalGiB};
}

std::optional<NvmlPcieThroughput> readNvmlPcieThroughputForGpu(unsigned int index) {
#if defined(AI_Z_PLATFORM_LINUX)
  const auto msg = callWithTimeout<OptPcieThroughputMsg>(
      [&](OptPcieThroughputMsg& out) {
        if (const auto r = readNvmlPcieThroughputForGpuUnsafe(index)) {
          out.has = 1;
          out.t = *r;
        }
      },
      kNvmlCallTimeout);
  if (!msg || msg->has == 0) return std::nullopt;
  return msg->t;
#else
  return readNvmlPcieThroughputForGpuUnsafe(index);
#endif
}

std::optional<NvmlPcieLink> readNvmlPcieLinkForGpu(unsigned int index) {
#if defined(AI_Z_PLATFORM_LINUX)
  const auto msg = callWithTimeout<OptPcieLinkMsg>(
      [&](OptPcieLinkMsg& out) {
        if (const auto r = readNvmlPcieLinkForGpuUnsafe(index)) {
          out.has = 1;
          out.l = *r;
        }
      },
      kNvmlCallTimeout);
  if (!msg || msg->has == 0) return std::nullopt;
  return msg->l;
#else
  return readNvmlPcieLinkForGpuUnsafe(index);
#endif
}

std::optional<NvmlPcieThroughput> readNvmlPcieThroughput() {
#if defined(AI_Z_PLATFORM_LINUX)
  const auto msg = callWithTimeout<OptPcieThroughputMsg>(
      [&](OptPcieThroughputMsg& out) {
        if (const auto r = readNvmlPcieThroughputUnsafe()) {
          out.has = 1;
          out.t = *r;
        }
      },
      kNvmlCallTimeout);
  if (!msg || msg->has == 0) return std::nullopt;
  return msg->t;
#else
  return readNvmlPcieThroughputUnsafe();
#endif
}

std::optional<std::string> readNvmlPciBusIdForGpu(unsigned int index) {
  const auto pci = callWithTimeout<nvmlPciInfo_t>([&](nvmlPciInfo_t& out) {
    auto& a = api();
    if (!a.ok() || !a.nvmlDeviceGetPciInfo_v3) return;
    NvmlSession session;
    nvmlDevice_t device{};
    if (!session.inited || a.nvmlDeviceGetHandleByIndex_v2(index, &device) != NVML_SUCCESS) return;
    if (a.nvmlDeviceGetPciInfo_v3(device, &out) != NVML_SUCCESS) out = {};
  }, kNvmlCallTimeout);
  if (!pci || !pci->busId[0]) return std::nullopt;
  return std::string(pci->busId);
}

std::optional<std::string> readNvmlGpuNameForGpu(unsigned int index) {
#if defined(AI_Z_PLATFORM_LINUX)
  const auto msg = callWithTimeout<OptStringMsg>(
      [&](OptStringMsg& out) {
        if (const auto r = readNvmlGpuNameForGpuUnsafe(index)) {
          out.has = 1;
          const std::size_t n = std::min<std::size_t>(r->size(), sizeof(out.buf) - 1);
          std::memcpy(out.buf, r->data(), n);
          out.buf[n] = '\0';
          out.len = static_cast<std::uint16_t>(n);
        }
      },
      kNvmlCallTimeout);
  if (!msg || msg->has == 0) return std::nullopt;
  return std::string(msg->buf, msg->buf + msg->len);
#else
  return readNvmlGpuNameForGpuUnsafe(index);
#endif
}

std::optional<std::string> readNvmlGpuNameForGpuNoFork(unsigned int index) {
  auto guard = inProcessNvmlCall();
  return readNvmlGpuNameForGpuUnsafe(index);
}

static std::unordered_map<unsigned int, double> readNvmlProcessUtilMap(const NvmlApi& a, nvmlDevice_t dev) {
  if (!a.nvmlDeviceGetProcessUtilization) return {};

  unsigned int count = 0;
  a.nvmlDeviceGetProcessUtilization(dev, nullptr, &count, 0);
  if (count == 0) return {};

  std::vector<nvmlProcessUtilizationSample_t> samples(count);
  if (a.nvmlDeviceGetProcessUtilization(dev, samples.data(), &count, 0) != NVML_SUCCESS || count > samples.size())
    return {};
  return nvml::latestProcessUtilization({samples.data(), count});
}

std::vector<NvmlProcessInfo> readNvmlProcessInfo() {
  auto guard = inProcessNvmlCall();
  std::vector<NvmlProcessInfo> out;
  NvmlApi& a = api();
  if (!a.ok()) return out;

  NvmlSession sess;
  if (!sess.inited) return out;

  unsigned int gpuCount = 0;
  if (a.nvmlDeviceGetCount_v2(&gpuCount) != NVML_SUCCESS || gpuCount == 0) return out;

  for (unsigned int gi = 0; gi < gpuCount; ++gi) {
    nvmlDevice_t dev{};
    if (a.nvmlDeviceGetHandleByIndex_v2(gi, &dev) != NVML_SUCCESS) continue;

    const auto utilMap = readNvmlProcessUtilMap(a, dev);

    // Graphics and compute can report the same PID on this device. A PID
    // using two devices must retain both sets of utilization and VRAM readings.
    std::unordered_map<unsigned int, NvmlProcessInfo> merged;
    auto addProcesses = [&]<class Info>(ProcessQuery<Info> fn) {
      if (!fn) return;
      unsigned int count = 0;
      constexpr nvmlReturn_t insufficientSize = 7;
      auto status = fn(dev, &count, nullptr);
      if ((status != NVML_SUCCESS && status != insufficientSize) || !count) return;
      std::vector<Info> infos(count);
      status = fn(dev, &count, infos.data());
      if (status == insufficientSize && count > infos.size()) {
        // The list can grow between the size query and the read.
        infos.resize(count);
        status = fn(dev, &count, infos.data());
      }
      if (status != NVML_SUCCESS || count > infos.size()) return;
      for (unsigned int i = 0; i < count; ++i) {
        const auto& info = infos[i];
        if (info.pid == 0) continue;
        auto& entry = merged[info.pid];
        entry.pid = info.pid;
        entry.gpuIndex = gi;
        if (info.usedGpuMemory != std::numeric_limits<unsigned long long>::max()) {
          const auto gib = static_cast<double>(info.usedGpuMemory) / (1024.0 * 1024.0 * 1024.0);
          entry.vramReported = true;
          entry.vramUsedGiB = std::max(entry.vramUsedGiB, gib);
        }
        if (const auto it = utilMap.find(info.pid); it != utilMap.end()) entry.gpuUtilPct = it->second;
      }
    };
    auto query = [&](auto v3, auto v2, auto legacy) {
      if (v3 || v2) addProcesses(v3 ? v3 : v2);
      else addProcesses(legacy);
    };
    query(a.nvmlDeviceGetGraphicsRunningProcesses_v3, a.nvmlDeviceGetGraphicsRunningProcesses_v2,
          a.nvmlDeviceGetGraphicsRunningProcesses);
    query(a.nvmlDeviceGetComputeRunningProcesses_v3, a.nvmlDeviceGetComputeRunningProcesses_v2,
          a.nvmlDeviceGetComputeRunningProcesses);
    for (const auto& kv : merged) out.push_back(kv.second);
  }
  return out;
}

std::optional<std::string> readNvmlLibraryVersion() {
#if defined(AI_Z_PLATFORM_LINUX)
  const auto msg = callWithTimeout<OptStringMsg>(
      [&](OptStringMsg& out) {
        if (const auto r = readNvmlSystemStringUnsafe(api().nvmlSystemGetNVMLVersion)) {
          out.has = 1;
          const std::size_t n = std::min<std::size_t>(r->size(), sizeof(out.buf) - 1);
          std::memcpy(out.buf, r->data(), n);
          out.buf[n] = '\0';
          out.len = static_cast<std::uint16_t>(n);
        }
      },
      kNvmlCallTimeout);
  if (!msg || msg->has == 0) return std::nullopt;
  return std::string(msg->buf, msg->buf + msg->len);
#else
  NvmlApi& a = api();
  return readNvmlSystemStringUnsafe(a.nvmlSystemGetNVMLVersion);
#endif
}

std::optional<std::string> readNvmlDriverVersion() {
#if defined(AI_Z_PLATFORM_LINUX)
  const auto msg = callWithTimeout<OptStringMsg>(
      [&](OptStringMsg& out) {
        if (const auto r = readNvmlSystemStringUnsafe(api().nvmlSystemGetDriverVersion)) {
          out.has = 1;
          const std::size_t n = std::min<std::size_t>(r->size(), sizeof(out.buf) - 1);
          std::memcpy(out.buf, r->data(), n);
          out.buf[n] = '\0';
          out.len = static_cast<std::uint16_t>(n);
        }
      },
      kNvmlCallTimeout);
  if (!msg || msg->has == 0) return std::nullopt;
  return std::string(msg->buf, msg->buf + msg->len);
#else
  NvmlApi& a = api();
  return readNvmlSystemStringUnsafe(a.nvmlSystemGetDriverVersion);
#endif
}

}  // namespace aiz
