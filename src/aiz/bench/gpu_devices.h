#pragma once

#include "gpu_identity.h"

#include <aiz/dyn/cuda.h>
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
std::vector<GpuIdentity> enumerateCudaDevices(const dyn::cuda::Api& api);
const std::vector<GpuIdentity>& cudaDevices();
#endif

#ifdef AI_Z_ENABLE_OPENCL
struct OpenClDevices {
  std::vector<cl_device_id> handles;
  std::vector<GpuIdentity> identities;

  std::string deviceString(unsigned index, cl_device_info key) const;
  std::uint64_t discreteGlobalMemory(unsigned index) const;
  std::string deviceVersion(unsigned index) const;
};
const OpenClDevices& openClDevices();
#endif

#ifdef AI_Z_ENABLE_VULKAN
inline unsigned transferQueueFamily(const std::vector<VkQueueFamilyProperties>& props) {
  // A compute queue can also advertise transfer support. Prefer a copy
  // engine, then compute, then graphics. Both implicitly support transfers.
  int best = 0;
  unsigned family = noGpu;
  for (uint32_t i = 0; i < props.size(); ++i) {
    if (!props[i].queueCount) continue;
    const auto flags = props[i].queueFlags;
    const int rank = (flags & VK_QUEUE_GRAPHICS_BIT) ? 1 :
                     (flags & VK_QUEUE_COMPUTE_BIT) ? 2 :
                     (flags & VK_QUEUE_TRANSFER_BIT) ? 3 : 0;
    if (rank > best) {
      family = i;
      best = rank;
    }
  }
  return family;
}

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
