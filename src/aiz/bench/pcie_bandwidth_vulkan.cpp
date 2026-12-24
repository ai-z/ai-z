#include <aiz/bench/bench.h>
#include "transfer_check.h"

#ifdef AI_Z_ENABLE_VULKAN

#include "gpu_devices.h"

#include <vulkan/vulkan.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace aiz {
namespace {

static const ::aiz::dyn::vulkan::Api* vkApi(std::string& err) {
  const auto* vk = ::aiz::dyn::vulkan::api(&err);
  return vk;
}

static std::string vkErrToString(VkResult r) {
  switch (r) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_EVENT_SET: return "VK_EVENT_SET";
    case VK_EVENT_RESET: return "VK_EVENT_RESET";
    case VK_INCOMPLETE: return "VK_INCOMPLETE";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    default: break;
  }
  return "VK_ERROR(" + std::to_string(static_cast<int>(r)) + ")";
}

static bool findQueueFamily(VkPhysicalDevice phys, uint32_t& qfamOut) {
  std::string err;
  const auto* vk = vkApi(err);
  if (!vk) return false;

  uint32_t count = 0;
  vk->vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, nullptr);
  if (count == 0) return false;
  std::vector<VkQueueFamilyProperties> props(count);
  vk->vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, props.data());

  // Prefer a dedicated transfer queue; otherwise any queue.
  for (uint32_t i = 0; i < count; ++i) {
    if ((props[i].queueFlags & VK_QUEUE_TRANSFER_BIT) &&
        !(props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
        props[i].queueCount > 0) {
      qfamOut = i;
      return true;
    }
  }
  for (uint32_t i = 0; i < count; ++i) {
    if ((props[i].queueFlags & VK_QUEUE_TRANSFER_BIT) && props[i].queueCount > 0) {
      qfamOut = i;
      return true;
    }
  }
  return false;
}

static std::optional<uint32_t> findMemType(VkPhysicalDevice phys, uint32_t typeBits, VkMemoryPropertyFlags want) {
  std::string err;
  const auto* vk = vkApi(err);
  if (!vk) return std::nullopt;

  VkPhysicalDeviceMemoryProperties mp{};
  vk->vkGetPhysicalDeviceMemoryProperties(phys, &mp);
  for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
    if ((typeBits & (1u << i)) == 0) continue;
    const auto flags = mp.memoryTypes[i].propertyFlags;
    // A host-visible BAR can reside in VRAM. Do not measure VRAM-to-VRAM
    // copies as host PCIe transfers.
    if ((want & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) && (flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) continue;
    if ((flags & want) == want) return i;
  }
  return std::nullopt;
}

static bool supportsTransfer(VkPhysicalDevice pd) {
  std::string err;
  const auto* vk = vkApi(err);
  if (!vk) return false;
  VkPhysicalDeviceProperties props{};
  vk->vkGetPhysicalDeviceProperties(pd, &props);
  uint32_t queue = 0;
  return props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU &&
         props.deviceType != VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU && findQueueFamily(pd, queue) &&
         findMemType(pd, ~0u, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) &&
         findMemType(pd, ~0u, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
}

static const std::vector<bool>& transferSupport() {
  static const auto support = [] {
    std::vector<bool> result;
    for (auto pd : bench::vulkanDevices().handles) result.push_back(supportsTransfer(pd));
    return result;
  }();
  return support;
}

struct BufferAlloc {
  VkBuffer buf{};
  VkDeviceMemory mem{};
};

static bool createBuffer(VkDevice dev,
                         VkPhysicalDevice phys,
                         VkDeviceSize size,
                         VkBufferUsageFlags usage,
                         VkMemoryPropertyFlags memProps,
                         BufferAlloc& out,
                         std::string& err) {
  const auto* vk = vkApi(err);
  if (!vk) return false;

  VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = size;
  bci.usage = usage;
  bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VkResult r = vk->vkCreateBuffer(dev, &bci, nullptr, &out.buf);
  if (r != VK_SUCCESS) {
    err = "vkCreateBuffer failed: " + vkErrToString(r);
    return false;
  }

  VkMemoryRequirements req{};
  vk->vkGetBufferMemoryRequirements(dev, out.buf, &req);

  auto mt = findMemType(phys, req.memoryTypeBits, memProps);
  if (!mt) {
    err = "No suitable Vulkan memory type.";
    vk->vkDestroyBuffer(dev, out.buf, nullptr);
    out.buf = VK_NULL_HANDLE;
    return false;
  }

  VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = *mt;
  r = vk->vkAllocateMemory(dev, &mai, nullptr, &out.mem);
  if (r != VK_SUCCESS) {
    err = "vkAllocateMemory failed: " + vkErrToString(r);
    vk->vkDestroyBuffer(dev, out.buf, nullptr);
    out.buf = VK_NULL_HANDLE;
    return false;
  }

  r = vk->vkBindBufferMemory(dev, out.buf, out.mem, 0);
  if (r != VK_SUCCESS) {
    err = "vkBindBufferMemory failed: " + vkErrToString(r);
    vk->vkFreeMemory(dev, out.mem, nullptr);
    vk->vkDestroyBuffer(dev, out.buf, nullptr);
    out.mem = VK_NULL_HANDLE;
    out.buf = VK_NULL_HANDLE;
    return false;
  }

  return true;
}

class VulkanPcieBandwidth final : public IBenchmark {
public:
  explicit VulkanPcieBandwidth(unsigned int gpuIndex) : gpuIndex_(gpuIndex) {}

  std::string name() const override { return "Vulkan PCIe bandwidth"; }

  bool isAvailable() const override {
    const auto& support = transferSupport();
    return gpuIndex_ < support.size() && support[gpuIndex_];
  }

  BenchResult run() override {
    std::string err;
    const auto* vk = vkApi(err);
    if (!vk) return BenchResult{false, err};

    if (!isAvailable()) return {false, "No matching Vulkan GPU with separate host and device memory"};
    const auto pd = bench::vulkanDevices().handles[gpuIndex_];

    uint32_t qfam = 0;
    if (!findQueueFamily(pd, qfam)) {
      return BenchResult{false, "No Vulkan transfer-capable queue family found."};
    }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = qfam;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;

    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;

    VkDevice dev{};
    auto r = vk->vkCreateDevice(pd, &dci, nullptr, &dev);
    if (r != VK_SUCCESS) {
      return BenchResult{false, "vkCreateDevice failed: " + vkErrToString(r)};
    }

    VkQueue q{};
    vk->vkGetDeviceQueue(dev, qfam, 0, &q);

    VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpci.queueFamilyIndex = qfam;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool{};
    r = vk->vkCreateCommandPool(dev, &cpci, nullptr, &pool);
    if (r != VK_SUCCESS) {
      vk->vkDestroyDevice(dev, nullptr);
      return BenchResult{false, "vkCreateCommandPool failed: " + vkErrToString(r)};
    }

    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbai.commandPool = pool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    VkCommandBuffer cb{};
    r = vk->vkAllocateCommandBuffers(dev, &cbai, &cb);
    if (r != VK_SUCCESS) {
      vk->vkDestroyCommandPool(dev, pool, nullptr);
      vk->vkDestroyDevice(dev, nullptr);
      return BenchResult{false, "vkAllocateCommandBuffers failed: " + vkErrToString(r)};
    }

    constexpr VkDeviceSize bytes = 256ull * 1024ull * 1024ull;
    BufferAlloc staging;
    if (!createBuffer(dev, pd, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging, err)) {
      vk->vkDestroyCommandPool(dev, pool, nullptr);
      vk->vkDestroyDevice(dev, nullptr);
      return BenchResult{false, err};
    }

    BufferAlloc deviceBuf;
    if (!createBuffer(dev, pd, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, deviceBuf, err)) {
      vk->vkFreeMemory(dev, staging.mem, nullptr);
      vk->vkDestroyBuffer(dev, staging.buf, nullptr);
      vk->vkDestroyCommandPool(dev, pool, nullptr);
      vk->vkDestroyDevice(dev, nullptr);
      return BenchResult{false, err};
    }

    // Touch staging memory so it's backed.
    void* mapped = nullptr;
    r = vk->vkMapMemory(dev, staging.mem, 0, bytes, 0, &mapped);
    if (r != VK_SUCCESS || !mapped) {
      vk->vkFreeMemory(dev, deviceBuf.mem, nullptr);
      vk->vkDestroyBuffer(dev, deviceBuf.buf, nullptr);
      vk->vkFreeMemory(dev, staging.mem, nullptr);
      vk->vkDestroyBuffer(dev, staging.buf, nullptr);
      vk->vkDestroyCommandPool(dev, pool, nullptr);
      vk->vkDestroyDevice(dev, nullptr);
      return BenchResult{false, "vkMapMemory failed: " + vkErrToString(r)};
    }
    std::memset(mapped, 0, bytes);

    auto measureCopy = [&](bool h2d, double& gbpsOut) -> bool {
      constexpr int warmup = 2;
      constexpr int iters = 10;

      auto doCopyOnce = [&]() -> std::optional<double> {
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        if (vk->vkResetCommandBuffer(cb, 0) != VK_SUCCESS) return std::nullopt;
        if (vk->vkBeginCommandBuffer(cb, &bi) != VK_SUCCESS) return std::nullopt;

        VkBufferCopy region{};
        region.size = bytes;

        if (h2d) {
          vk->vkCmdCopyBuffer(cb, staging.buf, deviceBuf.buf, 1, &region);
        } else {
          VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
          barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
          barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
          vk->vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   0, 1, &barrier, 0, nullptr, 0, nullptr);
          vk->vkCmdCopyBuffer(cb, deviceBuf.buf, staging.buf, 1, &region);
          barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
          vk->vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                                   0, 1, &barrier, 0, nullptr, 0, nullptr);
        }

        if (vk->vkEndCommandBuffer(cb) != VK_SUCCESS) return std::nullopt;

        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cb;

        const auto t0 = std::chrono::steady_clock::now();
        VkResult sr = vk->vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE);
        if (sr != VK_SUCCESS) return std::nullopt;
        if (vk->vkQueueWaitIdle(q) != VK_SUCCESS) return std::nullopt;
        const auto t1 = std::chrono::steady_clock::now();

        const double sec = std::chrono::duration_cast<std::chrono::duration<double>>(t1 - t0).count();
        return sec;
      };

      for (int i = 0; i < warmup; ++i) {
        auto s = doCopyOnce();
        if (!s) {
          err = "Vulkan copy warmup failed.";
          return false;
        }
      }

      if (h2d) bench::prepareTransfer(mapped, bytes);
      else std::memset(mapped, 0, bytes);

      double total = 0.0;
      for (int i = 0; i < iters; ++i) {
        auto s = doCopyOnce();
        if (!s || *s <= 0.0) {
          err = "Vulkan copy timing failed.";
          return false;
        }
        total += *s;
      }
      const double avg = total / static_cast<double>(iters);
      gbpsOut = (static_cast<double>(bytes) / avg) / 1e9;
      return true;
    };

    double rx = 0.0;
    double tx = 0.0;
    const bool okRx = measureCopy(true, rx);
    const bool okTx = okRx && measureCopy(false, tx);
    const bool verified = okTx && bench::verifyTransfer(mapped, bytes);
    vk->vkUnmapMemory(dev, staging.mem);
    vk->vkDestroyBuffer(dev, deviceBuf.buf, nullptr);
    vk->vkFreeMemory(dev, deviceBuf.mem, nullptr);
    vk->vkDestroyBuffer(dev, staging.buf, nullptr);
    vk->vkFreeMemory(dev, staging.mem, nullptr);
    vk->vkDestroyCommandPool(dev, pool, nullptr);
    vk->vkDestroyDevice(dev, nullptr);

    if (!okTx) return BenchResult{false, err.empty() ? std::string("copy failed") : err};
    if (!verified) return {false, "Vulkan transfer verification failed"};

    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(2);
    out << "RX: " << rx << " GB/s, TX: " << tx << " GB/s";
    return BenchResult{true, out.str(), rx, tx};
  }

private:
  unsigned int gpuIndex_ = 0;
};

}  // namespace

std::unique_ptr<IBenchmark> makeGpuPcieBandwidthBenchmarkVulkanBackend(unsigned int gpuIndex) {
  return std::make_unique<VulkanPcieBandwidth>(gpuIndex);
}

}  // namespace aiz

#endif  // AI_Z_ENABLE_VULKAN
