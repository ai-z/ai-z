// A small driver shared object. Only the isolated CTest processes load it.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <unistd.h>
#include <string_view>

namespace {
int status(std::string_view field) {
  char state[32]{};
  const char* failure = std::getenv("AI_Z_FIXTURE_FAIL");
  if (const auto* path = std::getenv("AI_Z_FIXTURE_CONTROL")) {
    if (auto* file = std::fopen(path, "r")) {
      if (std::fgets(state, sizeof(state), file)) failure = state;
      std::fclose(file);
    }
  }
  return failure && field == failure ? 3 : 0;
}
struct Utilization { unsigned gpu, memory; };
struct Memory { std::uint64_t total, free, used; };
struct Process {
  unsigned pid;
  unsigned long long bytes;
#if PROCESS_ABI >= 2
  unsigned gpuInstanceId, computeInstanceId;
#endif
};

int processes(unsigned* count, Process* out, bool graphics) {
  const auto capacity = *count;
  *count = 3;
  if (!out || capacity < *count) return 7;
  out[0].pid = 1111;
  out[0].bytes = graphics ? 1ull << 30 : 2ull << 30;
  out[1].pid = graphics ? 2222 : 3333;
  out[1].bytes = graphics ? 0 : 3ull << 30;
  out[2].pid = 4444;
  out[2].bytes = std::numeric_limits<unsigned long long>::max();
  return 0;
}
}  // namespace

extern "C" {
int nvmlInit_v2() {
  if (status("hang")) sleep(30);
  if (status("crash")) _exit(17);
  return status("init");
}
int nvmlShutdown() { return 0; }
int nvmlDeviceGetCount_v2(unsigned* count) { *count = 1; return status("count"); }
int nvmlDeviceGetHandleByIndex_v2(unsigned index, void** device) {
  if (index) return 6;
  *device = reinterpret_cast<void*>(1);
  return status("handle");
}
int nvmlDeviceGetName(void*, char* name, unsigned size) {
  if (const char* path = std::getenv("AI_Z_FIXTURE_NAMES")) {
    if (auto* file = std::fopen(path, "a")) {
      std::fputc('.', file);
      std::fclose(file);
    }
  }
  std::snprintf(name, size, "AI-Z fixture");
  return 0;
}

#ifndef OMIT_util
int nvmlDeviceGetUtilizationRates(void*, Utilization* value) {
  *value = {37, 8};
  return status("util");
}
#endif
#ifndef OMIT_memory
int nvmlDeviceGetMemoryInfo(void*, Memory* value) {
  *value = {8ull << 30, 6ull << 30, 2ull << 30};
  return status("memory");
}
#endif
#ifndef OMIT_power
int nvmlDeviceGetPowerUsage(void*, unsigned* value) {
  *value = status("zero") ? 0 : 75000;
  return status("power");
}
#endif
#ifndef OMIT_temp
int nvmlDeviceGetTemperature(void*, unsigned, unsigned* value) {
  *value = 60;
  return status("temp");
}
#endif
int nvmlDeviceGetFanSpeed(void*, unsigned* value) { *value = 15; return 0; }
int nvmlDeviceGetPcieThroughput(void*, unsigned counter, unsigned* value) {
  *value = counter == 1 ? 1048576 : 0;
  return status(counter == 1 ? "rx" : "tx");
}
int nvmlDeviceGetCurrPcieLinkGeneration(void*, unsigned* gen) { *gen = 4; return status("gen"); }
int nvmlDeviceGetCurrPcieLinkWidth(void*, unsigned* width) { *width = 8; return status("width"); }

#if PROCESS_ABI == 1
#define ENTRY(name) name
#elif PROCESS_ABI == 2
#define ENTRY(name) name##_v2
#else
#define ENTRY(name) name##_v3
#endif
int ENTRY(nvmlDeviceGetComputeRunningProcesses)(void*, unsigned* n, Process* out) {
  return processes(n, out, false);
}
int ENTRY(nvmlDeviceGetGraphicsRunningProcesses)(void*, unsigned* n, Process* out) {
  return processes(n, out, true);
}
}
