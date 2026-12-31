#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ABI v1, one engine per GUI process. Call destroy after all reads have ended.
typedef struct AizEngine AizEngine;
__declspec(dllexport) AizEngine* aiz_create(uint32_t abi_version);
__declspec(dllexport) void aiz_destroy(AizEngine* engine);
// Zero suspends sampling after an in-flight read. A positive interval resumes it.
__declspec(dllexport) void aiz_set_interval(AizEngine* engine, uint32_t milliseconds);

// Publishes UTF-8 JSON without a terminator. Zero means no newer generation.
// If capacity is insufficient, returns the required bytes and leaves generation
// unchanged. A successful copy updates generation. The caller owns its buffer.
__declspec(dllexport) uint32_t aiz_latest(AizEngine* engine, uint64_t* generation,
                                         char* buffer, uint32_t capacity);
// Independent background callers may read different pages concurrently. The
// caller releases each returned, null-terminated UTF-8 string with aiz_free.
__declspec(dllexport) char* aiz_dashboard(AizEngine* engine, const char* screen, int width, const char* command);
__declspec(dllexport) char* aiz_processes(AizEngine* engine);
__declspec(dllexport) uint32_t aiz_end_task(uint32_t pid, uint64_t creation);
__declspec(dllexport) char* aiz_hardware(void);
// Run in a dedicated worker process; writes an AI-Z HTML report.
__declspec(dllexport) int aiz_run_benchmarks(void);
__declspec(dllexport) int aiz_run_benchmark_category(const char* category);
__declspec(dllexport) char* aiz_inference(AizEngine* engine, const char* endpoint);
__declspec(dllexport) void aiz_free(char* text);
#ifdef __cplusplus
}
#endif
