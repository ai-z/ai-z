#pragma once

#include "gpu_identity.h"

#include <aiz/dyn/opencl.h>
#include <aiz/dyn/vulkan.h>

namespace aiz::bench {

// Resolve inventory identities against the same handles used for probing,
// arithmetic, memory and PCIe. Each runtime owns its own device order.
#ifdef AI_Z_ENABLE_CUDA
const std::vector<GpuIdentity>& cudaDevices();
#endif

#ifdef AI_Z_ENABLE_OPENCL
struct OpenClDevices {
  std::vector<cl_device_id> handles;
  std::vector<GpuIdentity> identities;
};
const OpenClDevices& openClDevices();
#endif

#ifdef AI_Z_ENABLE_VULKAN
struct VulkanDevices {
  VkInstance instance{};
  uint32_t version = VK_API_VERSION_1_0;
  std::vector<VkPhysicalDevice> handles;
  std::vector<GpuIdentity> identities;

  VulkanDevices();
  ~VulkanDevices();
  VulkanDevices(const VulkanDevices&) = delete;
  VulkanDevices& operator=(const VulkanDevices&) = delete;
};
const VulkanDevices& vulkanDevices();
#endif

}  // namespace aiz::bench
