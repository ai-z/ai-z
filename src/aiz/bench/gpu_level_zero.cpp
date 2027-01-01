#include "gpu_benchmarks.h"
#include "gpu_identity.h"
#include "gpu_memory.h"
#include "gpu_matrix.h"
#include "level_zero_spv.h"
#include "llm_suites.h"
#include <map>
#include <stdexcept>
#include "native_inference.h"
#include "transfer_check.h"

#include <aiz/platform/dynlib.h>
#include "../../../third_party/level_zero/ze_api.h"

#include <chrono>
#include <span>
#include <stdexcept>

namespace aiz {
namespace {
namespace vram = bench::vram;
namespace matrix = bench::matrix;
namespace spv = bench::ze_spv;

// SPIR-V stores the minor in bits 8..15. Level Zero uses the low 16 bits.
constexpr uint32_t moduleVersion(std::span<const uint32_t> code) {
  const auto word = code[1];
  return (word & 0x00ff0000u) | ((word >> 8) & 0xffu);
}
static_assert(moduleVersion(spv::int8) == 0x10004 && moduleVersion(spv::dot8) == 0x10004);

// The core driver API and Sysman have separate entry points and handles.
struct Api {
#if defined(AI_Z_PLATFORM_WINDOWS)
  std::unique_ptr<platform::DynamicLibrary> lib = platform::loadLibrary({"ze_loader.dll"});
#else
  std::unique_ptr<platform::DynamicLibrary> lib = platform::loadLibrary({"libze_loader.so.1", "libze_loader.so"});
#endif
  std::string error;

  template <typename T>
  T load(const char* name, bool optional = false) {
    T fn{};
    if (lib && !lib->loadSymbol(name, fn) && !optional && error.empty())
      error = std::string("Missing Level Zero function ") + name;
    return fn;
  }

#define ZE_FN(name) decltype(&::ze##name) name = load<decltype(&::ze##name)>("ze" #name)
  ZE_FN(Init);
  ZE_FN(DriverGet);
  ZE_FN(DriverGetApiVersion);
  ZE_FN(DriverGetExtensionProperties);
  ZE_FN(DeviceGet);
  ZE_FN(DeviceGetProperties);
  ZE_FN(DeviceGetComputeProperties);
  ZE_FN(DeviceGetModuleProperties);
  ZE_FN(DeviceGetCommandQueueGroupProperties);
  ZE_FN(ContextCreate);
  ZE_FN(ContextDestroy);
  ZE_FN(CommandListCreateImmediate);
  ZE_FN(CommandQueueCreate);
  ZE_FN(CommandQueueSynchronize);
  ZE_FN(CommandQueueDestroy);
  ZE_FN(CommandQueueExecuteCommandLists);
  ZE_FN(CommandListCreate);
  ZE_FN(CommandListReset);
  ZE_FN(CommandListClose);
  ZE_FN(CommandListAppendBarrier);
  ZE_FN(CommandListDestroy);
  ZE_FN(CommandListAppendMemoryCopy);
  ZE_FN(CommandListAppendLaunchKernel);
  ZE_FN(MemAllocDevice);
  ZE_FN(MemAllocHost);
  ZE_FN(MemFree);
  ZE_FN(ModuleCreate);
  ZE_FN(ModuleDestroy);
  ZE_FN(ModuleBuildLogGetString);
  ZE_FN(ModuleBuildLogDestroy);
  ZE_FN(KernelCreate);
  ZE_FN(KernelDestroy);
  ZE_FN(KernelSetGroupSize);
  ZE_FN(KernelSetArgumentValue);
  ZE_FN(EventPoolCreate);
  ZE_FN(EventPoolDestroy);
  ZE_FN(EventCreate);
  ZE_FN(EventDestroy);
  ZE_FN(EventHostReset);
  ZE_FN(EventHostSignal);
  ZE_FN(EventQueryKernelTimestamp);
#undef ZE_FN
  decltype(&zeDevicePciGetPropertiesExt) pci =
      load<decltype(&zeDevicePciGetPropertiesExt)>("zeDevicePciGetPropertiesExt", true);
};

template<class T>
T zeInfo(ze_structure_type_t type) {
  T value{};
  value.stype = type;
  return value;
}

struct Device {
  ze_driver_handle_t driver{};
  ze_device_handle_t handle{};
  ze_device_properties_t properties{};
  std::string version{};
  unsigned compute = bench::noGpu, copy = bench::noGpu;
  bool fp16{}, fp64{}, dot{}, simd16{};
  uint32_t spirvVersion{};
  unsigned matrixWidth{};
};

struct Inventory {
  Api api;
  std::vector<Device> devices;
  std::vector<bench::GpuIdentity> identities;

  Inventory() {
    if (!api.lib) api.error = "Level Zero loader missing";
    if (!api.error.empty()) return;
    if (api.Init(ZE_INIT_FLAG_GPU_ONLY) != ZE_RESULT_SUCCESS) {
      api.error = "Cannot initialize Level Zero GPU driver";
      return;
    }
    uint32_t count = 0;
    if (api.DriverGet(&count, nullptr) || !count) return;
    std::vector<ze_driver_handle_t> drivers(count);
    if (api.DriverGet(&count, drivers.data())) return;
    for (auto driver : drivers) {
      ze_api_version_t version{};
      if (api.DriverGetApiVersion(driver, &version) || version < 0x10002) continue;
      uint32_t n = 0;
      if (api.DeviceGet(driver, &n, nullptr) || !n) continue;
      std::vector<ze_device_handle_t> handles(n);
      if (api.DeviceGet(driver, &n, handles.data())) continue;
      uint32_t size = 0;
      std::vector<ze_driver_extension_properties_t> extensions;
      if (!api.DriverGetExtensionProperties(driver, &size, nullptr) && size) {
        extensions.resize(size);
        if (api.DriverGetExtensionProperties(driver, &size, extensions.data())) extensions.clear();
      }
      auto supports = [&](std::string_view name) {
        return std::any_of(extensions.begin(), extensions.end(), [&](const auto& e) { return name == e.name; });
      };
      for (auto handle : handles) {
        Device device{driver, handle};
        device.version = std::to_string(version >> 16) + "." + std::to_string(version & 0xffff);
        auto& p = device.properties;
        p.stype = ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES_1_2;
        auto luid = zeInfo<ze_device_luid_ext_properties_t>(ZE_STRUCTURE_TYPE_DEVICE_LUID_EXT_PROPERTIES);
#if defined(AI_Z_PLATFORM_WINDOWS)
        if (supports("ZE_extension_device_luid")) p.pNext = &luid;
#endif
        if (api.DeviceGetProperties(handle, &p) || p.type != ZE_DEVICE_TYPE_GPU || p.vendorId != 0x8086) continue;
        p.pNext = nullptr;
        bench::GpuIdentity id{GpuVendor::Intel};
        if (luid.nodeMask) id.luid = bench::readLuid(luid.luid.id);
        auto pci = zeInfo<ze_pci_ext_properties_t>(ZE_STRUCTURE_TYPE_PCI_EXT_PROPERTIES);
        if (api.pci && supports("ZE_extension_pci_properties") && !api.pci(handle, &pci)) {
          const auto& a = pci.address;
          id.pci = bench::PciAddress{a.domain, a.bus, a.device, a.function};
        }
        uint32_t groups = 0;
        if (api.DeviceGetCommandQueueGroupProperties(handle, &groups, nullptr) || !groups) continue;
        std::vector props(groups, zeInfo<ze_command_queue_group_properties_t>(
            ZE_STRUCTURE_TYPE_COMMAND_QUEUE_GROUP_PROPERTIES));
        if (api.DeviceGetCommandQueueGroupProperties(handle, &groups, props.data())) continue;
        for (unsigned i = 0; i < groups; ++i) {
          if (!props[i].numQueues) continue;
          const auto flags = props[i].flags;
          if (flags & ZE_COMMAND_QUEUE_GROUP_PROPERTY_FLAG_COMPUTE) device.compute = i;
          else if (flags & ZE_COMMAND_QUEUE_GROUP_PROPERTY_FLAG_COPY) device.copy = i;
        }
        if (device.copy == bench::noGpu) device.copy = device.compute;
        // Intel's ze_intel_gpu.h module DP extension reports DP4A (bit 0)
        // and DPAS (bit 1). Never infer matrix support from FP16 alone.
        struct DotProperties { uint32_t stype; void* next; uint32_t flags; } dp{0x00030013, nullptr, 0};
        auto module = zeInfo<ze_device_module_properties_t>(ZE_STRUCTURE_TYPE_DEVICE_MODULE_PROPERTIES);
        if (supports("ZE_intel_experimental_device_module_dp_properties")) module.pNext = &dp;
        if (!api.DeviceGetModuleProperties(handle, &module)) {
          device.fp16 = module.flags & ZE_DEVICE_MODULE_FLAG_FP16;
          device.fp64 = module.flags & ZE_DEVICE_MODULE_FLAG_FP64;
          device.spirvVersion = module.spirvVersionSupported;
          device.dot = ((module.flags & ZE_DEVICE_MODULE_FLAG_DP4A) || (dp.flags & 1)) &&
                       device.spirvVersion >= moduleVersion(spv::dot8);
          auto compute = zeInfo<ze_device_compute_properties_t>(ZE_STRUCTURE_TYPE_DEVICE_COMPUTE_PROPERTIES);
          if (!api.DeviceGetComputeProperties(handle, &compute)) {
            // Xe-HPG uses SIMD8 DPAS. Xe-HPC and Xe2 use SIMD16.
            for (unsigned i = 0; i < compute.numSubGroupSizes; ++i) {
              const auto width = compute.subGroupSizes[i];
              if (width == 16 && compute.maxTotalGroupSize >= 128 && compute.maxGroupSizeX >= 128)
                device.simd16 = true;
              if (!(dp.flags & 2)) continue;
              if (width == 8 || (width == 16 && !device.matrixWidth)) device.matrixWidth = width;
            }
          }
        }
        identities.push_back(id);
        devices.push_back(device);
      }
    }
  }
};

void check(ze_result_t status, const char* operation) {
  if (status == ZE_RESULT_SUCCESS) return;
  std::ostringstream reason;
  reason << "Level Zero " << operation << " failed (0x" << std::hex << status << ")";
  throw std::runtime_error(reason.str());
}

using Code = std::span<const std::uint32_t>;
Code moduleFor(const Device& device, BenchMetric metric) {
  if (bench::advanced(bench::describe(metric).category)) return spv::llm;
  if (bench::fp16Prefill(metric)) metric = BenchMetric::GemmFp16;
  if (bench::inference(metric)) return spv::inference;
  switch (metric) {
    case BenchMetric::Fp16: return spv::fp16;
    case BenchMetric::Fp32: return spv::fp32;
    case BenchMetric::Fp64: return spv::fp64;
    case BenchMetric::Int8: return device.dot ? Code(spv::dot8) : Code(spv::int8);
    case BenchMetric::Int4: return spv::int4;
    case BenchMetric::GemmFp16: return device.matrixWidth == 8 ? Code(spv::gemm_fp16_8) : Code(spv::gemm_fp16_16);
    case BenchMetric::GemmBf16: return device.matrixWidth == 8 ? Code(spv::gemm_bf16_8) : Code(spv::gemm_bf16_16);
    case BenchMetric::GemmInt8: return device.matrixWidth == 8 ? Code(spv::gemm_int8_8) : Code(spv::gemm_int8_16);
    default: return spv::vram;
  }
}

// Copies use a synchronous immediate list. Submit each timed kernel batch
// as one regular list and read its two endpoint timestamps after completion.
struct Run {
  const Api& api;
  const Device& device;
  ze_context_handle_t context{};
  ze_command_list_handle_t list{};
  ze_command_list_handle_t batch{};
  ze_command_queue_handle_t batchQueue{};
  ze_module_handle_t module{};
  ze_kernel_handle_t kernel{};
  ze_event_pool_handle_t pool{};
  std::array<ze_event_handle_t, 2> events{};
  void *a{}, *b{}, *c{};
  bool nativeDot{};
  bench::InferenceBuffers buffers{};
  ze_kernel_handle_t combine{};
  ze_command_list_handle_t transfer{};
  ze_command_queue_handle_t transferQueue{};
  ze_event_pool_handle_t dependencies{};
  std::vector<ze_event_handle_t> fences{};

  ~Run() {
    if (transfer) api.CommandListDestroy(transfer);
    if (transferQueue) api.CommandQueueDestroy(transferQueue);
    if (batch) api.CommandListDestroy(batch);
    if (batchQueue) api.CommandQueueDestroy(batchQueue);
    if (list) api.CommandListDestroy(list);
    for (auto event : events) if (event) api.EventDestroy(event);
    if (pool) api.EventPoolDestroy(pool);
    for (auto event : fences) if (event) api.EventDestroy(event);
    if (dependencies) api.EventPoolDestroy(dependencies);
    if (combine) api.KernelDestroy(combine);
    if (kernel) api.KernelDestroy(kernel);
    if (module) api.ModuleDestroy(module);
    for (auto ptr : {a, b, c, buffers.input, buffers.weights, buffers.output, buffers.extra, buffers.pinned})
      if (ptr) api.MemFree(context, ptr);
    if (context) api.ContextDestroy(context);
  }

  bool loadModule(Code code, bool allowFallback = false) {
    auto binary = zeInfo<ze_module_desc_t>(ZE_STRUCTURE_TYPE_MODULE_DESC);
    binary.format = ZE_MODULE_FORMAT_IL_SPIRV;
    binary.inputSize = code.size_bytes();
    binary.pInputModule = reinterpret_cast<const uint8_t*>(code.data());
    ze_module_build_log_handle_t log{};
    const auto status = api.ModuleCreate(context, device.handle, &binary, &module, &log);
    const bool retry = allowFallback &&
        (status == ZE_RESULT_ERROR_MODULE_BUILD_FAILURE || status == ZE_RESULT_ERROR_UNSUPPORTED_FEATURE);
    if (log) {
      char message[4096]{};
      size_t size = sizeof(message);
      if (status && !retry) api.ModuleBuildLogGetString(log, &size, message);
      api.ModuleBuildLogDestroy(log);
      message[sizeof(message)-1] = 0;
      if (status && message[0]) throw std::runtime_error(std::string("Level Zero module: ") + message);
    }
    if (retry) return false;
    check(status, "module creation");
    return true;
  }

  void init(BenchMetric metric) {
    auto desc = zeInfo<ze_context_desc_t>(ZE_STRUCTURE_TYPE_CONTEXT_DESC);
    check(api.ContextCreate(device.driver, &desc, &context), "context");
    auto queue = zeInfo<ze_command_queue_desc_t>(ZE_STRUCTURE_TYPE_COMMAND_QUEUE_DESC);
    queue.ordinal = metric == BenchMetric::Pcie ? device.copy : device.compute;
    queue.mode = ZE_COMMAND_QUEUE_MODE_SYNCHRONOUS;
    check(api.CommandListCreateImmediate(context, device.handle, &queue, &list), "immediate queue");
    check(api.CommandQueueCreate(context, device.handle, &queue, &batchQueue), "batch queue");
    auto commands = zeInfo<ze_command_list_desc_t>(ZE_STRUCTURE_TYPE_COMMAND_LIST_DESC);
    commands.commandQueueGroupOrdinal = queue.ordinal;
    check(api.CommandListCreate(context, device.handle, &commands, &batch), "batch list");
    if (metric == BenchMetric::Pcie) return;
    nativeDot = metric == BenchMetric::Int8 && device.dot;
    if (!loadModule(moduleFor(device, metric), nativeDot)) {
      nativeDot = false;
      loadModule(spv::int8);
    }
    if (bench::advanced(bench::describe(metric).category)) return;
    auto entry = zeInfo<ze_kernel_desc_t>(ZE_STRUCTURE_TYPE_KERNEL_DESC);
    entry.pKernelName = matrix::isGemm(metric) ? "gemm" : vram::isMemory(metric) ? "bandwidth" : "compute";
    if (bench::inference(metric)) {
      if (bench::fp16Prefill(metric)) entry.pKernelName = "gemm";
      else if (bench::gemvBits(metric)) entry.pKernelName = "quantized";
      else if (bench::attentionTokens(metric)) entry.pKernelName = "attention";
      else entry.pKernelName = bench::prefill(metric) ? "prefill" : "decode";
    }
    check(api.KernelCreate(module, &entry, &kernel), "kernel creation");
    check(api.KernelSetGroupSize(kernel, 128, 1, 1), "group size");
    auto poolDesc = zeInfo<ze_event_pool_desc_t>(ZE_STRUCTURE_TYPE_EVENT_POOL_DESC);
    poolDesc.flags = ZE_EVENT_POOL_FLAG_HOST_VISIBLE | ZE_EVENT_POOL_FLAG_KERNEL_TIMESTAMP;
    poolDesc.count = events.size();
    auto handle = device.handle;
    check(api.EventPoolCreate(context, &poolDesc, 1, &handle, &pool), "timestamp pool");
    auto signal = zeInfo<ze_event_desc_t>(ZE_STRUCTURE_TYPE_EVENT_DESC);
    signal.signal = ZE_EVENT_SCOPE_FLAG_HOST;
    for (unsigned i = 0; i < events.size(); ++i) {
      signal.index = i;
      check(api.EventCreate(pool, &signal, &events[i]), "timestamp event");
    }
  }

  void alloc(void*& ptr, size_t bytes) {
    auto desc = zeInfo<ze_device_mem_alloc_desc_t>(ZE_STRUCTURE_TYPE_DEVICE_MEM_ALLOC_DESC);
    check(api.MemAllocDevice(context, &desc, bytes, 64, device.handle, &ptr), "device allocation");
  }

  void copy(void* dst, const void* src, size_t bytes) {
    check(api.CommandListAppendMemoryCopy(list, dst, src, bytes, nullptr, 0, nullptr), "copy");
  }

  void executeBatch() {
    check(api.CommandQueueExecuteCommandLists(batchQueue, 1, &batch, nullptr), "batch execution");
  }

  template <class T>
  void arg(unsigned index, const T& value) {
    check(api.KernelSetArgumentValue(kernel, index, sizeof(value), &value), "argument");
  }

  bench::KernelTiming measure(unsigned items, void* destination) {
    const ze_group_count_t groups{items / 128, 1, 1};
    const auto& p = device.properties;
    const auto mask = UINT64_MAX >> (64 - p.kernelTimestampValidBits);
    return bench::measureKernels([&](int dispatches) {
      check(api.CommandListReset(batch), "batch reset");
      for (int i = 0; i < dispatches; ++i) {
        if (i) check(api.CommandListAppendBarrier(batch, nullptr, 0, nullptr), "dispatch barrier");
        const auto event = i == 0 ? events.front() : i == dispatches - 1 ? events.back() : nullptr;
        check(api.CommandListAppendLaunchKernel(batch, kernel, &groups, event, 0, nullptr), "launch");
      }
      check(api.CommandListClose(batch), "batch close");
      executeBatch();
      ze_kernel_timestamp_result_t first{}, last{};
      check(api.EventQueryKernelTimestamp(events.front(), &first), "first timestamp");
      check(api.EventQueryKernelTimestamp(events.back(), &last), "last timestamp");
      for (auto event : events) check(api.EventHostReset(event), "event reset");
      const auto ticks = (last.global.kernelEnd - first.global.kernelStart) & mask;
      return static_cast<double>(ticks) / p.timerResolution;
    }, [&] {
      copy(destination, &bench::unwritten, sizeof(bench::unwritten));
    });
  }

  void pin(size_t bytes) {
    auto host = zeInfo<ze_host_mem_alloc_desc_t>(ZE_STRUCTURE_TYPE_HOST_MEM_ALLOC_DESC);
    check(api.MemAllocHost(context, &host, bytes, 4096, &buffers.pinned), "pinned allocation");
  }
  void upload(void* dst, const void* src, size_t bytes) { copy(dst, src, bytes); }
  void download(void* dst, const void* src, size_t bytes) { copy(dst, src, bytes); }

  unsigned subgroup(const bench::MatMulPlan& p) const { return p.fp16 ? device.matrixWidth : 16; }

  void barrier() { check(api.CommandListAppendBarrier(batch, nullptr, 0, nullptr), "inference barrier"); }

  void append(ze_kernel_handle_t fn, unsigned count, ze_event_handle_t done = nullptr,
              ze_event_handle_t ready = nullptr) {
    const ze_group_count_t groups{count, 1, 1};
    check(api.CommandListAppendLaunchKernel(batch, fn, &groups, done, ready ? 1 : 0, ready ? &ready : nullptr),
          "inference launch");
  }

  // Record the two lists once. Each upload and consumer has a separate event
  // so no event is reset while either engine can still reference it.
  void prepareTransfers(unsigned steps) {
    auto queue = zeInfo<ze_command_queue_desc_t>(ZE_STRUCTURE_TYPE_COMMAND_QUEUE_DESC);
    queue.ordinal = device.copy;
    queue.mode = ZE_COMMAND_QUEUE_MODE_ASYNCHRONOUS;
    check(api.CommandQueueCreate(context, device.handle, &queue, &transferQueue), "copy queue");
    auto commands = zeInfo<ze_command_list_desc_t>(ZE_STRUCTURE_TYPE_COMMAND_LIST_DESC);
    commands.commandQueueGroupOrdinal = device.copy;
    check(api.CommandListCreate(context, device.handle, &commands, &transfer), "copy list");
    auto desc = zeInfo<ze_event_pool_desc_t>(ZE_STRUCTURE_TYPE_EVENT_POOL_DESC);
    desc.flags = ZE_EVENT_POOL_FLAG_HOST_VISIBLE;
    desc.count = 2 * steps;
    auto handle = device.handle;
    check(api.EventPoolCreate(context, &desc, 1, &handle, &dependencies), "transfer event pool");
    auto signal = zeInfo<ze_event_desc_t>(ZE_STRUCTURE_TYPE_EVENT_DESC);
    signal.signal = signal.wait = ZE_EVENT_SCOPE_FLAG_DEVICE;
    fences.resize(desc.count);
    for (unsigned i = 0; i < desc.count; ++i) {
      signal.index = i;
      check(api.EventCreate(dependencies, &signal, &fences[i]), "transfer event");
    }
  }

  void resetPass() {
    for (auto event : fences) check(api.EventHostReset(event), "transfer event reset");
  }

  static unsigned projectionGroups(const bench::MatMulPlan& p) {
    if (p.rows == 1) return p.tileCols();
    return p.rows * p.tileCols() / (p.fp16 ? 64 : 8) / 128;
  }

  std::string prepareProjection(const bench::MatMulPlan& p) {
    if (p.uploads && device.copy != device.compute) prepareTransfers(p.steps());
    for (unsigned i = p.firstGpuStep(); i < p.steps(); ++i) {
      const bench::ProjectionStep step(buffers, p, i, p.fp16);
      arg(0, step.a);
      arg(1, step.b);
      arg(2, step.out);
      if (p.fp16) {
        // Reuse the packed XMX GEMM for each rectangular output tile.
        arg(3, p.tileCols());
        arg(4, p.depth / 16);
      } else {
        arg(3, p.depth);
        if (p.rows > 1) {
          arg(4, p.cols);
          arg(5, p.tileCols());
        }
      }
      if (p.steps() == 1) break;  // measure() records the device-timed batches.
      ze_event_handle_t ready{}, done{};
      if (transfer) {
        done = fences[2 * i + 1];
        if (step.upload) {
          ready = fences[2 * i];
          // Serial waits on the preceding consumer. Overlap only waits
          // for the last consumer of this particular staging slot.
          const unsigned slots = p.overlap ? 2 : 1;
          auto* wait = i >= slots ? &fences[2 * (i - slots) + 1] : nullptr;
          check(api.CommandListAppendMemoryCopy(transfer, step.b, step.upload, p.stepBytes(),
                                                ready, wait ? 1 : 0, wait), "weight upload");
        }
      } else {
        if (i > p.firstGpuStep() && p.layers > 1) barrier();
        if (step.upload) {
          if (p.layers == 1 && i) barrier();
          check(api.CommandListAppendMemoryCopy(batch, step.b, step.upload, p.stepBytes(), nullptr, 0, nullptr),
                "weight upload");
          barrier();
        }
      }
      append(kernel, projectionGroups(p), done, ready);
    }
    if (transfer) check(api.CommandListClose(transfer), "copy list close");
    if (p.steps() > 1) check(api.CommandListClose(batch), "projection list close");
    std::string method = p.fp16 ? "XMX DPAS SIMD" + std::to_string(device.matrixWidth)
                              : p.rows == 1 ? "SIMD16 reduction" : "SIMD16 8-row tiles";
    if (transfer) method += ", dedicated copy engine";
    return method;
  }

  bench::KernelTiming timeProjection(const bench::MatMulPlan& p) {
    return measure(projectionGroups(p) * 128, buffers.output);
  }

  void project(const bench::MatMulPlan&) {
    if (!transfer) return executeBatch();
    check(api.CommandQueueExecuteCommandLists(transferQueue, 1, &transfer, nullptr), "copy submission");
    const auto status = api.CommandQueueExecuteCommandLists(batchQueue, 1, &batch, nullptr);
    // If compute submission failed, unblock the already submitted copy list
    // before releasing pinned storage or destroying its events.
    if (status) {
      for (unsigned i = 1; i < fences.size(); i += 2) api.EventHostSignal(fences[i]);
    }
    check(api.CommandQueueSynchronize(transferQueue, UINT64_MAX), "copy completion");
    check(status, "projection execution");
  }

  void prepareGemv(unsigned bits) {
    arg(0, buffers.input);
    arg(1, buffers.weights);
    arg(2, buffers.output);
    arg(3, buffers.extra);
    arg(4, bits);
    append(kernel, bench::QuantizedGemv::width);
    check(api.CommandListClose(batch), "GEMV list close");
  }
  void gemv(unsigned) { executeBatch(); }

  void prepareAttention(unsigned tokens) {
    const auto chunks = tokens / 128;
    arg(0, buffers.input);
    arg(1, buffers.weights);
    arg(2, buffers.extra);
    arg(3, tokens);
    append(kernel, chunks);
    barrier();
    auto entry = zeInfo<ze_kernel_desc_t>(ZE_STRUCTURE_TYPE_KERNEL_DESC);
    entry.pKernelName = "combine";
    check(api.KernelCreate(module, &entry, &combine), "attention reduction");
    check(api.KernelSetGroupSize(combine, 128, 1, 1), "attention reduction group");
    check(api.KernelSetArgumentValue(combine, 0, sizeof(void*), &buffers.extra), "partials");
    check(api.KernelSetArgumentValue(combine, 1, sizeof(void*), &buffers.output), "output");
    check(api.KernelSetArgumentValue(combine, 2, sizeof(chunks), &chunks), "chunks");
    append(combine, bench::Attention::width);
    check(api.CommandListClose(batch), "attention list close");
  }
  void attention(unsigned) { executeBatch(); }

  BenchResult compute(BenchMetric metric) {
    alloc(a, bench::workItems * sizeof(uint32_t));
    arg(0, a);
    if (metric == BenchMetric::Fp16) {
      arg(1, 1u);
      arg(2, bench::halfProbeFactor);
      const ze_group_count_t groups{1, 1, 1};
      check(api.CommandListAppendLaunchKernel(list, kernel, &groups, nullptr, 0, nullptr), "FP16 probe");
      uint32_t bits{};
      copy(&bits, a, sizeof(bits));
      if (!bench::halfProbeVerified(bits)) return {false, "Level Zero FP16 rounding verification failed"};
    }
    arg(1, bench::iterations);
    arg(2, bench::multiplier(metric));
    const auto timing = measure(bench::workItems, a);
    bench::Sample samples{};
    for (unsigned i = 0; i < samples.size(); ++i)
      copy(&samples[i], static_cast<uint32_t*>(a) + bench::sampleId(i), sizeof(uint32_t));
    return bench::computeResult(metric, timing, samples,
                                metric == BenchMetric::Int4 || (metric == BenchMetric::Int8 && !nativeDot));
  }

  BenchResult memory(BenchMetric metric) {
    const vram::Plan plan(metric, device.properties.maxMemAllocSize);
    alloc(a, plan.bytes());
    alloc(b, plan.scratchBytes());
    arg(0, a);
    arg(1, b);
    arg(3, plan.passes);
    if (plan.mode != vram::write) {
      arg(2, vram::write);
      const ze_group_count_t groups{bench::workItems / 128, 1, 1};
      check(api.CommandListAppendLaunchKernel(list, kernel, &groups, nullptr, 0, nullptr), "initialization");
    }
    arg(2, plan.mode);
    const auto timing = measure(bench::workItems, plan.mode == vram::write ? a : b);
    vram::Samples samples{};
    const auto* src = static_cast<uint8_t*>(plan.mode == vram::write ? a : b);
    for (unsigned i = 0; i < samples.size(); ++i)
      copy(samples[i].data(), src + plan.sampleOffset(i), sizeof(samples[i]));
    return vram::result(plan, timing, samples);
  }

  BenchResult gemm(BenchMetric metric) {
    const matrix::Plan plan{metric, device.matrixWidth};
    const auto bytes = plan.n * plan.n * plan.bytes();
    alloc(a, bytes);
    alloc(b, bytes);
    alloc(c, plan.n * plan.n * sizeof(uint32_t));
    copy(a, plan.input(true).data(), bytes);
    copy(b, plan.input(false).data(), bytes);
    arg(0, a);
    arg(1, b);
    arg(2, c);
    arg(3, plan.n);
    arg(4, plan.steps());
    const auto timing = measure(plan.items, c);
    return plan.result(timing, [&](unsigned offset) {
      uint32_t bits{};
      copy(&bits, static_cast<uint32_t*>(c) + offset, sizeof(bits));
      return bits;
    });
  }

  BenchResult pcie() {
    constexpr size_t bytes = 256u << 20;
    alloc(a, bytes);
    auto host = zeInfo<ze_host_mem_alloc_desc_t>(ZE_STRUCTURE_TYPE_HOST_MEM_ALLOC_DESC);
    check(api.MemAllocHost(context, &host, bytes, 4096, &b), "host allocation");
    std::memset(b, 0, bytes);
    constexpr int iters = 10;
    auto measureCopy = [&](bool upload) {
      auto once = [&] { copy(upload ? a : b, upload ? b : a, bytes); };
      once();
      once();
      if (upload) bench::prepareTransfer(b, bytes);
      else std::memset(b, 0, bytes);
      check(api.CommandListReset(batch), "batch reset");
      for (int i = 0; i < iters; ++i) {
        if (i) check(api.CommandListAppendBarrier(batch, nullptr, 0, nullptr), "copy barrier");
        check(api.CommandListAppendMemoryCopy(batch, upload ? a : b, upload ? b : a, bytes, nullptr, 0, nullptr),
              "batch copy");
      }
      check(api.CommandListClose(batch), "batch close");
      using Clock = std::chrono::steady_clock;
      const auto start = Clock::now();
      executeBatch();
      const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
      if (seconds <= 0) throw std::runtime_error("Invalid transfer timing");
      return double(iters) * bytes / seconds / 1e9;
    };
    const double rx = measureCopy(true);
    const double tx = measureCopy(false);
    if (!bench::verifyTransfer(b, bytes)) return {false, "Level Zero transfer verification failed"};
    const auto workload = bench::transferWorkload(bytes, iters, "pinned");
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << "RX: " << rx << " GB/s, TX: " << tx << " GB/s (" << workload << ")";
    return {true, out.str(), rx, tx, false, workload};
  }
};

struct LevelZeroSuites final : bench::llm::Device {
  Run& r;
  std::vector<void*> memory;
  std::map<std::string, ze_kernel_handle_t> functions;
  ze_command_list_handle_t copies{};

  explicit LevelZeroSuites(Run& run) : r(run) {
    auto queue = zeInfo<ze_command_queue_desc_t>(ZE_STRUCTURE_TYPE_COMMAND_QUEUE_DESC);
    queue.ordinal = r.device.copy;
    queue.mode = ZE_COMMAND_QUEUE_MODE_SYNCHRONOUS;
    check(r.api.CommandListCreateImmediate(r.context, r.device.handle, &queue, &copies), "upload queue");
  }
  ~LevelZeroSuites() override {
    r.api.CommandListDestroy(copies);
    for (auto& entry : functions) if (entry.second) r.api.KernelDestroy(entry.second);
    for (auto ptr : memory) if (ptr) r.api.MemFree(r.context, ptr);
  }
  void* allocate(std::size_t bytes) override {
    memory.push_back(nullptr);
    r.alloc(memory.back(), bytes);
    return memory.back();
  }
  void* pin(std::size_t bytes) override {
    r.pin(bytes);
    return r.buffers.pinned;
  }
  void upload(void* dst, const void* src, std::size_t bytes) override {
    check(r.api.CommandListAppendMemoryCopy(copies, dst, src, bytes, nullptr, 0, nullptr), "upload");
  }
  void read(void* dst, void* src, std::size_t bytes) override { r.copy(dst, src, bytes); }
  void launch(const char* name, unsigned groups, std::initializer_list<bench::llm::Arg> args) override {
    auto& fn = functions[name];
    if (!fn) {
      auto desc = zeInfo<ze_kernel_desc_t>(ZE_STRUCTURE_TYPE_KERNEL_DESC);
      desc.pKernelName = name;
      check(r.api.KernelCreate(r.module, &desc, &fn), "kernel");
      check(r.api.KernelSetGroupSize(fn, 128, 1, 1), "group size");
    }
    unsigned i = 0;
    for (const auto& arg : args)
      check(r.api.KernelSetArgumentValue(fn, i++, arg.size(), arg.data()), "argument");
    const ze_group_count_t grid{groups, 1, 1};
    check(r.api.CommandListAppendLaunchKernel(r.list, fn, &grid, nullptr, 0, nullptr), "dispatch");
  }
};

class LevelZeroBenchmark final : public IBenchmark {
  const Api& api;
  const Device* device;
  BenchMetric metric;

public:
  LevelZeroBenchmark(const Api& api, const Device* device, BenchMetric metric)
      : api(api), device(device), metric(metric) {}

  std::string name() const override {
    return std::string("oneAPI Level Zero ") + bench::metricName(metric);
  }
  bool isAvailable() const override { return unavailableReason().empty(); }
  std::string unavailableReason() const override {
    if (!api.error.empty()) return api.error;
    if (!device) return "No unique matching Level Zero GPU (API 1.2+)";
    const auto& p = device->properties;
    if (metric == BenchMetric::Pcie) {
      if (p.flags & ZE_DEVICE_PROPERTY_FLAG_INTEGRATED) return "Integrated GPU shares host memory";
      if (device->copy == bench::noGpu) return "No copy queue";
      if (p.maxMemAllocSize < (256u << 20)) return "Device allocation limit below 256 MiB";
      return {};
    }
    if (device->compute == bench::noGpu || !p.timerResolution || !p.kernelTimestampValidBits ||
        p.kernelTimestampValidBits > 64) return "Compute queue or GPU timestamps unavailable";
    if (bench::advanced(bench::describe(metric).category)) {
      const auto reason = bench::llm::unavailable(metric, !(p.flags & ZE_DEVICE_PROPERTY_FLAG_INTEGRATED),
                                                 p.maxMemAllocSize, true);
      if (!reason.empty()) return reason;
    }
    if (bench::inference(metric)) {
      if (bench::fp16Prefill(metric)) {
        if (!device->matrixWidth || !device->fp16) return "Intel FP16 matrix instructions unavailable";
      } else if (!device->simd16) return "Inference requires SIMD16 and 128 threads per group";
      if (device->copy == device->compute && !bench::gemvBits(metric) && !bench::attentionTokens(metric) &&
          bench::matMulPlan(metric).overlap) return "Overlap requires a dedicated copy queue";
      const auto reason = bench::inferenceMemoryUnavailable(metric, p.flags & ZE_DEVICE_PROPERTY_FLAG_INTEGRATED,
                                                            p.maxMemAllocSize);
      if (!reason.empty()) return reason;
    }
    if (vram::isMemory(metric) && p.maxMemAllocSize < vram::minimumBytes) return "Buffer limit below 128 MiB";
    if (matrix::isGemm(metric) && !device->matrixWidth) return "Intel matrix instructions unavailable";
    if ((metric == BenchMetric::Fp16 || metric == BenchMetric::GemmFp16) && !device->fp16) return "FP16 unsupported";
    if (metric == BenchMetric::Fp64 && !device->fp64) return "FP64 unsupported";
    const auto required = moduleVersion(moduleFor(*device, metric));
    if (device->spirvVersion < required)
      return "Kernel requires SPIR-V " + std::to_string(required >> 16) + "." + std::to_string(required & 0xffff);
    return {};
  }

  BenchResult run() override {
    if (auto why = unavailableReason(); !why.empty()) return {false, why};
    try {
      Run run{api, *device};
      run.init(metric);
      if (bench::advanced(bench::describe(metric).category)) {
        LevelZeroSuites suites(run);
        return bench::llm::run(suites, metric);
      }
      if (bench::inference(metric)) return bench::nativeInference(run, metric);
      if (metric == BenchMetric::Pcie) return run.pcie();
      if (vram::isMemory(metric)) return run.memory(metric);
      if (matrix::isGemm(metric)) return run.gemm(metric);
      return run.compute(metric);
    } catch (const std::runtime_error& error) {
      return {false, error.what()};
    }
  }
};
}  // namespace

GpuBenchmarks makeLevelZeroBenchmarks(const bench::GpuIdentity& target, bool singleGpu, BenchCategory category) {
  static const Inventory inventory;
  const auto index = bench::matchGpu(target, inventory.identities, singleGpu);
  const auto* device = index == bench::noGpu ? nullptr : &inventory.devices[index];
  GpuBenchmarks tests;
  for (auto metric : bench::nativeMetrics(category))
    tests.push_back({metric, "oneAPI", std::make_unique<LevelZeroBenchmark>(inventory.api, device, metric),
                     device ? device->version : ""});
  return tests;
}
}  // namespace aiz
