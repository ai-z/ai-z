#include <aiz/bench/bench.h>

#ifdef AI_Z_ENABLE_VULKAN

#include "gpu_memory.h"
#include "vulkan_compute_spv.h"

#include "gpu_devices.h"
#include "vulkan_helpers.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace aiz {
namespace {
using Api = dyn::vulkan::Api;
namespace vram = bench::vram;

void check(VkResult status, const char* operation) {
  if (status != VK_SUCCESS) throw std::runtime_error(std::string(operation) + ": " + bench::vkErrToString(status));
}

struct Buffer {
  VkBuffer handle{};
  VkDeviceMemory memory{};
};

struct Gpu {
  unsigned family{};
  unsigned timestampBits{};
  float timestampPeriod{};
  uint32_t bufferLimit{};
  bool fp16{}, fp64{}, dot8{};

  bool available(BenchMetric metric) const {
    if (vram::isMemory(metric) && bufferLimit < vram::minimumBytes) return false;
    return timestampBits && timestampBits <= 64 && timestampPeriod > 0 && std::isfinite(timestampPeriod) &&
           (metric != BenchMetric::Fp64 || fp64);
  }
};

Gpu probe(const Api& vk, VkPhysicalDevice pd, uint32_t apiVersion) {
  Gpu gpu;
  VkPhysicalDeviceProperties props{};
  vk.vkGetPhysicalDeviceProperties(pd, &props);
  if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) return gpu;
  gpu.timestampPeriod = props.limits.timestampPeriod;
  gpu.bufferLimit = props.limits.maxStorageBufferRange;
  uint32_t count = 0;
  vk.vkGetPhysicalDeviceQueueFamilyProperties(pd, &count, nullptr);
  std::vector<VkQueueFamilyProperties> families(count);
  vk.vkGetPhysicalDeviceQueueFamilyProperties(pd, &count, families.data());
  for (unsigned i = 0; i < count; ++i) {
    const auto& f = families[i];
    if (!f.queueCount || !f.timestampValidBits || !(f.queueFlags & VK_QUEUE_COMPUTE_BIT)) continue;
    gpu.family = i;
    gpu.timestampBits = f.timestampValidBits;
    if (!(f.queueFlags & VK_QUEUE_GRAPHICS_BIT)) break;
  }
  VkPhysicalDeviceFeatures features{};
  vk.vkGetPhysicalDeviceFeatures(pd, &features);
  gpu.fp64 = features.shaderFloat64;
#if defined(VK_VERSION_1_2)
  // Use core features when exposed by both loader and device. Older drivers
  // can still run the portable unpacking and half-rounding shaders.
  const auto version = std::min(apiVersion, props.apiVersion);
  if (vk.vkGetPhysicalDeviceFeatures2 && version >= VK_API_VERSION_1_2) {
    auto half = bench::vkInfo<VkPhysicalDeviceShaderFloat16Int8Features>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES);
    auto query = bench::vkInfo<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    query.pNext = &half;
#if defined(VK_VERSION_1_3)
    auto dot = bench::vkInfo<VkPhysicalDeviceShaderIntegerDotProductFeatures>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES);
    if (version >= VK_API_VERSION_1_3) half.pNext = &dot;
#endif
    vk.vkGetPhysicalDeviceFeatures2(pd, &query);
    gpu.fp16 = half.shaderFloat16;
#if defined(VK_VERSION_1_3)
    // The instruction may be legal but implemented by unpacking in the
    // driver. Only advertise the native path for accelerated signed dots.
    if (dot.shaderIntegerDotProduct && vk.vkGetPhysicalDeviceProperties2) {
      auto acceleration = bench::vkInfo<VkPhysicalDeviceShaderIntegerDotProductProperties>(
          VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_PROPERTIES);
      auto properties = bench::vkInfo<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
      properties.pNext = &acceleration;
      vk.vkGetPhysicalDeviceProperties2(pd, &properties);
      gpu.dot8 = acceleration.integerDotProduct4x8BitPackedSignedAccelerated;
    }
#endif
  }
#endif
  return gpu;
}

struct Run {
  const Api& vk;
  VkPhysicalDevice pd;
  VkDevice device{};
  VkShaderModule shader{};
  VkDescriptorSetLayout layout{};
  VkPipelineLayout pipelineLayout{};
  VkPipeline pipeline{};
  VkDescriptorPool descriptors{};
  VkCommandPool commands{};
  VkQueryPool queries{};
  Buffer output{}, scratch{}, staging{};

  ~Run() {
    if (!device) return;
    vk.vkDestroyQueryPool(device, queries, nullptr);
    vk.vkDestroyCommandPool(device, commands, nullptr);
    vk.vkDestroyDescriptorPool(device, descriptors, nullptr);
    for (const auto& buf : {output, scratch, staging}) {
      vk.vkDestroyBuffer(device, buf.handle, nullptr);
      vk.vkFreeMemory(device, buf.memory, nullptr);
    }
    vk.vkDestroyPipeline(device, pipeline, nullptr);
    vk.vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
    vk.vkDestroyDescriptorSetLayout(device, layout, nullptr);
    vk.vkDestroyShaderModule(device, shader, nullptr);
    vk.vkDestroyDevice(device, nullptr);
  }

  void allocate(Buffer& buffer, VkDeviceSize bytes, VkBufferUsageFlags usage, VkMemoryPropertyFlags flags) {
    auto info = bench::vkInfo<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    info.size = bytes;
    info.usage = usage;
    check(vk.vkCreateBuffer(device, &info, nullptr, &buffer.handle), "vkCreateBuffer");
    VkMemoryRequirements req{};
    vk.vkGetBufferMemoryRequirements(device, buffer.handle, &req);
    VkPhysicalDeviceMemoryProperties props{};
    vk.vkGetPhysicalDeviceMemoryProperties(pd, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
      if (!(req.memoryTypeBits & (1u << i)) || (props.memoryTypes[i].propertyFlags & flags) != flags) continue;
      auto alloc = bench::vkInfo<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
      alloc.allocationSize = req.size;
      alloc.memoryTypeIndex = i;
      check(vk.vkAllocateMemory(device, &alloc, nullptr, &buffer.memory), "vkAllocateMemory");
      check(vk.vkBindBufferMemory(device, buffer.handle, buffer.memory, 0), "vkBindBufferMemory");
      return;
    }
    throw std::runtime_error("No suitable Vulkan memory type");
  }

  struct Params { uint32_t iterations; float factor; };

  void createPipeline(const Gpu& gpu, BenchMetric metric) {
    const float priority = 1;
    auto qci = bench::vkInfo<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    qci.queueFamilyIndex = gpu.family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    VkPhysicalDeviceFeatures features{};
    auto ci = bench::vkInfo<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    ci.queueCreateInfoCount = 1;
    ci.pQueueCreateInfos = &qci;
    ci.pEnabledFeatures = &features;
    std::span<const uint32_t> code;
    namespace spv = bench::spv;
#if defined(VK_VERSION_1_2)
    auto half = bench::vkInfo<VkPhysicalDeviceShaderFloat16Int8Features>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES);
#endif
#if defined(VK_VERSION_1_3)
    auto dot = bench::vkInfo<VkPhysicalDeviceShaderIntegerDotProductFeatures>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES);
#endif
    switch (metric) {
      case BenchMetric::VramRead:
      case BenchMetric::VramWrite:
      case BenchMetric::VramCopy: code = spv::vram; break;
      case BenchMetric::Fp16:
        code = spv::half_emu;
#if defined(VK_VERSION_1_2)
        if (gpu.fp16) {
          half.shaderFloat16 = VK_TRUE;
          ci.pNext = &half;
          code = spv::fp16;
        }
#endif
        break;
      case BenchMetric::Fp32: code = spv::fp32; break;
      case BenchMetric::Fp64:
        features.shaderFloat64 = VK_TRUE;
        code = spv::fp64;
        break;
      case BenchMetric::Int8:
        code = spv::int8;
#if defined(VK_VERSION_1_3)
        if (gpu.dot8) {
          dot.shaderIntegerDotProduct = VK_TRUE;
          ci.pNext = &dot;
          code = spv::dot8;
        }
#endif
        break;
      case BenchMetric::Int4: code = spv::int4; break;
      default: throw std::runtime_error("Invalid Vulkan compute test");
    }
    check(vk.vkCreateDevice(pd, &ci, nullptr, &device), "vkCreateDevice");
    auto sm = bench::vkInfo<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    sm.codeSize = code.size_bytes();
    sm.pCode = code.data();
    check(vk.vkCreateShaderModule(device, &sm, nullptr, &shader), "vkCreateShaderModule");

    VkDescriptorSetLayoutBinding bindings[]{
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
    auto dsl = bench::vkInfo<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    dsl.bindingCount = vram::isMemory(metric) ? 2 : 1;
    dsl.pBindings = bindings;
    check(vk.vkCreateDescriptorSetLayout(device, &dsl, nullptr, &layout), "vkCreateDescriptorSetLayout");
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Params)};
    auto pl = bench::vkInfo<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &layout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &range;
    check(vk.vkCreatePipelineLayout(device, &pl, nullptr, &pipelineLayout), "vkCreatePipelineLayout");
    auto pipe = bench::vkInfo<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
    pipe.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    pipe.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    pipe.stage.module = shader;
    pipe.stage.pName = "main";
    pipe.layout = pipelineLayout;
    check(vk.vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipe, nullptr, &pipeline), "vkCreateComputePipelines");
  }

  VkDescriptorSet createOutput(const vram::Plan* memory) {
    constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                           VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    const uint32_t count = memory ? 2 : 1;
    allocate(output, memory ? memory->bytes() : bench::workItems * sizeof(uint32_t),
             usage, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (memory) allocate(scratch, memory->scratchBytes(), usage, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    allocate(staging, memory ? sizeof(vram::Samples) : sizeof(bench::Sample), VK_BUFFER_USAGE_TRANSFER_DST_BIT,
             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, count};
    auto pool = bench::vkInfo<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    pool.maxSets = 1;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    check(vk.vkCreateDescriptorPool(device, &pool, nullptr, &descriptors), "vkCreateDescriptorPool");
    auto alloc = bench::vkInfo<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    alloc.descriptorPool = descriptors;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &layout;
    VkDescriptorSet set{};
    check(vk.vkAllocateDescriptorSets(device, &alloc, &set), "vkAllocateDescriptorSets");
    for (uint32_t i = 0; i < count; ++i) {
      VkDescriptorBufferInfo buffer{i == 0 ? output.handle : scratch.handle, 0, VK_WHOLE_SIZE};
      auto write = bench::vkInfo<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
      write.dstSet = set;
      write.dstBinding = i;
      write.descriptorCount = 1;
      write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      write.pBufferInfo = &buffer;
      vk.vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }
    return set;
  }

  VkCommandBuffer beginCommands() {
    auto alloc = bench::vkInfo<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    alloc.commandPool = commands;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandBufferCount = 1;
    VkCommandBuffer cb{};
    check(vk.vkAllocateCommandBuffers(device, &alloc, &cb), "vkAllocateCommandBuffers");
    auto begin = bench::vkInfo<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    check(vk.vkBeginCommandBuffer(cb, &begin), "vkBeginCommandBuffer");
    return cb;
  }

  void dispatch(VkCommandBuffer cb, VkDescriptorSet set, const void* params) {
    vk.vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    vk.vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout, 0, 1, &set, 0, nullptr);
    vk.vkCmdPushConstants(cb, pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Params), params);
    vk.vkCmdDispatch(cb, bench::workItems / 128, 1, 1);
  }

  void barrier(VkCommandBuffer cb, VkPipelineStageFlags src, VkAccessFlags writes,
               VkPipelineStageFlags dst, VkAccessFlags reads) {
    auto dependency = bench::vkInfo<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
    dependency.srcAccessMask = writes;
    dependency.dstAccessMask = reads;
    vk.vkCmdPipelineBarrier(cb, src, dst, 0, 1, &dependency, 0, nullptr, 0, nullptr);
  }

  void submit(VkQueue queue, VkCommandBuffer cb) {
    auto submit = bench::vkInfo<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cb;
    check(vk.vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE), "vkQueueSubmit");
    check(vk.vkQueueWaitIdle(queue), "vkQueueWaitIdle");
  }

  template <typename T>
  T readback(VkQueue queue, VkBuffer buffer, const vram::Plan* memory) {
    // Only the final dispatch needs verification. Leave all copies outside timing.
    const auto cb = beginCommands();
    barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    std::array<VkBufferCopy, T{}.size()> regions{};
    constexpr auto bytes = sizeof(typename T::value_type);
    for (std::size_t i = 0; i < regions.size(); ++i) {
      const auto offset = memory ? memory->sampleOffset(i) : bench::sampleId(i) * bytes;
      regions[i] = {offset, i * bytes, bytes};
    }
    vk.vkCmdCopyBuffer(cb, buffer, staging.handle, regions.size(), regions.data());
    barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    check(vk.vkEndCommandBuffer(cb), "vkEndCommandBuffer");
    submit(queue, cb);
    T sample{};
    void* mapped = nullptr;
    check(vk.vkMapMemory(device, staging.memory, 0, sizeof(sample), 0, &mapped), "vkMapMemory");
    std::memcpy(sample.data(), mapped, sizeof(sample));
    vk.vkUnmapMemory(device, staging.memory);
    return sample;
  }

  BenchResult measure(const Gpu& gpu, BenchMetric metric) {
    createPipeline(gpu, metric);
    VkQueue queue{};
    vk.vkGetDeviceQueue(device, gpu.family, 0, &queue);
    auto pool = bench::vkInfo<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    pool.queueFamilyIndex = gpu.family;
    check(vk.vkCreateCommandPool(device, &pool, nullptr, &commands), "vkCreateCommandPool");
    auto info = bench::vkInfo<VkQueryPoolCreateInfo>(VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO);
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = 2;
    check(vk.vkCreateQueryPool(device, &info, nullptr, &queries), "vkCreateQueryPool");

    static_assert(sizeof(vram::Plan) == sizeof(Params));
    const bool memory = vram::isMemory(metric);
    const vram::Plan plan(metric, gpu.bufferLimit);
    const auto set = createOutput(memory ? &plan : nullptr);
    if (memory && plan.mode != vram::write) {
      const auto init = beginCommands();
      const vram::Plan fill(BenchMetric::VramWrite, gpu.bufferLimit);
      dispatch(init, set, &fill);
      barrier(init, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
      check(vk.vkEndCommandBuffer(init), "vkEndCommandBuffer");
      submit(queue, init);
    }

    if (metric == BenchMetric::Fp16) {
      const auto probe = beginCommands();
      const Params one{1, bench::halfProbeFactor};
      dispatch(probe, set, &one);
      check(vk.vkEndCommandBuffer(probe), "vkEndCommandBuffer");
      submit(queue, probe);
      if (!bench::halfProbeVerified(readback<bench::Sample>(queue, output.handle, nullptr)[0]))
        return {false, "Vulkan FP16 rounding verification failed"};
    }

    const Params params{bench::iterations, bench::multiplier(metric)};
    const auto destination = memory && plan.mode != vram::write ? scratch.handle : output.handle;
    const auto mask = std::numeric_limits<uint64_t>::max() >> (64 - gpu.timestampBits);
    const auto timing = bench::measureKernels([&](int dispatches) {
      const auto cb = beginCommands();
      vk.vkCmdResetQueryPool(cb, queries, 0, 2);
      vk.vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queries, 0);
      for (int i = 0; i < dispatches; ++i) {
        if (i) barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT);
        dispatch(cb, set, memory ? static_cast<const void*>(&plan) : &params);
      }
      vk.vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 1);
      check(vk.vkEndCommandBuffer(cb), "vkEndCommandBuffer");
      submit(queue, cb);
      uint64_t ts[2]{};
      check(vk.vkGetQueryPoolResults(device, queries, 0, 2, sizeof(ts), ts, sizeof(uint64_t),
                                     VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT), "vkGetQueryPoolResults");
      return double((ts[1] - ts[0]) & mask) * gpu.timestampPeriod * 1e-9;
    }, [&] {
      const auto cb = beginCommands();
      vk.vkCmdFillBuffer(cb, destination, 0, sizeof(bench::unwritten), bench::unwritten);
      barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT);
      check(vk.vkEndCommandBuffer(cb), "vkEndCommandBuffer");
      submit(queue, cb);
    });

    if (memory) {
      const auto buffer = plan.mode == vram::write ? output.handle : scratch.handle;
      return vram::result(plan, timing, readback<vram::Samples>(queue, buffer, &plan));
    }
    const auto sample = readback<bench::Sample>(queue, output.handle, nullptr);
    const bool emulated = metric == BenchMetric::Int4 || (metric == BenchMetric::Int8 && !gpu.dot8) ||
                          (metric == BenchMetric::Fp16 && !gpu.fp16);
    return bench::computeResult(metric, timing, sample, emulated);
  }
};

class VulkanCompute final : public IBenchmark {
  unsigned index_;
  BenchMetric metric_;

public:
  VulkanCompute(unsigned index, BenchMetric metric) : index_(index), metric_(metric) {}

  std::string name() const override { return std::string("Vulkan ") + bench::metricName(metric_); }

  bool isAvailable() const override {
    static const auto devices = [] {
      std::vector<Gpu> result;
      const auto* vk = dyn::vulkan::api();
      if (!vk) return result;
      const auto& devices = bench::vulkanDevices();
      for (auto pd : devices.handles) result.push_back(probe(*vk, pd, devices.version));
      return result;
    }();
    return index_ < devices.size() && devices[index_].available(metric_);
  }

  BenchResult run() override {
    std::string err;
    const auto* vk = dyn::vulkan::api(&err);
    if (!vk) return {false, err};
    try {
      const auto& devices = bench::vulkanDevices();
      if (index_ >= devices.handles.size()) return {false, "Invalid Vulkan GPU index"};
      const auto pd = devices.handles[index_];
      const auto gpu = probe(*vk, pd, devices.version);
      if (!gpu.available(metric_)) return {false, name() + " unsupported or GPU timestamps unavailable"};
      return Run{*vk, pd}.measure(gpu, metric_);
    } catch (const std::runtime_error& error) {
      return {false, error.what()};
    }
  }
};

}  // namespace

std::unique_ptr<IBenchmark> makeGpuComputeVulkanBackend(unsigned int index, BenchMetric metric) {
  return std::make_unique<VulkanCompute>(index, metric);
}

}  // namespace aiz

#endif  // AI_Z_ENABLE_VULKAN
