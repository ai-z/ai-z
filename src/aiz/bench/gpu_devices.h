#pragma once

#include "gpu_identity.h"

#include <aiz/dyn/opencl.h>
#include <aiz/dyn/vulkan.h>

namespace aiz::bench {

// CL_DEVICE_VERSION includes a vendor suffix that can contain unrelated
// driver version numbers. Extract only the advertised OpenCL API version.
inline std::string openClApiVersion(std::string_view value) {
  constexpr std::string_view prefix = "OpenCL ";
  if (!value.starts_with(prefix)) return {};
  value.remove_prefix(prefix.size());
  value = value.substr(0, value.find(' '));
  const auto dot = value.find('.');
  if (dot == 0 || dot == value.npos || dot + 1 == value.size() ||
      value.find_first_not_of("0123456789") != dot ||
      value.find_first_not_of("0123456789", dot + 1) != value.npos) return {};
  return std::string(value);
}

// Resolve inventory identities against the same handles used for probing,
// arithmetic, memory and PCIe. Each runtime owns its own device order.
#ifdef AI_Z_ENABLE_CUDA
const std::vector<GpuIdentity>& cudaDevices();
#endif

#ifdef AI_Z_ENABLE_OPENCL
struct OpenClDevices {
  std::vector<cl_device_id> handles;
  std::vector<GpuIdentity> identities;

  std::string deviceVersion(unsigned index) const;
};
const OpenClDevices& openClDevices();
#endif

#ifdef AI_Z_ENABLE_VULKAN
struct VulkanDevices {
  VkInstance instance{};
  uint32_t version = VK_API_VERSION_1_0;
  std::vector<VkPhysicalDevice> handles;
  std::vector<GpuIdentity> identities;

  std::string deviceVersion(unsigned index) const;
  VulkanDevices();
  ~VulkanDevices();
  VulkanDevices(const VulkanDevices&) = delete;
  VulkanDevices& operator=(const VulkanDevices&) = delete;
};
const VulkanDevices& vulkanDevices();
#endif

}  // namespace aiz::bench
