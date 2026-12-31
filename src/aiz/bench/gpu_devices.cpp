#include "gpu_devices.h"
#ifdef AI_Z_ENABLE_VULKAN
#include "vulkan_helpers.h"
#endif

#if defined(AI_Z_ENABLE_OPENCL) && __has_include(<CL/cl_ext.h>)
#include <CL/cl_ext.h>
#endif

#include <algorithm>

namespace aiz::bench {

#ifdef AI_Z_ENABLE_CUDA
std::vector<GpuIdentity> enumerateCudaDevices(const dyn::cuda::Api& api) {
  std::vector<GpuIdentity> result;
  int count{};
  if (api.cuDeviceGetCount(&count) != dyn::cuda::CUDA_SUCCESS) return result;
  for (int i = 0; i < count; ++i) {
    GpuIdentity id{GpuVendor::Nvidia};
    dyn::cuda::CUdevice device{};
    if (api.cuDeviceGet(&device, i) == dyn::cuda::CUDA_SUCCESS) {
      char slot[32]{};
      if (api.cuDeviceGetPCIBusId && api.cuDeviceGetPCIBusId(slot, sizeof(slot), device) == dyn::cuda::CUDA_SUCCESS)
        id.pci = parsePciAddress(slot);
      char luid[8]{};
      unsigned nodeMask{};
      if (api.cuDeviceGetLuid && api.cuDeviceGetLuid(luid, &nodeMask, device) == dyn::cuda::CUDA_SUCCESS && nodeMask)
        id.luid = readLuid(luid);
    }
    result.push_back(id);
  }
  return result;
}

const std::vector<GpuIdentity>& cudaDevices() {
  static const auto devices = [] {
    const auto* api = dyn::cuda::api(nullptr);
    return api ? enumerateCudaDevices(*api) : std::vector<GpuIdentity>{};
  }();
  return devices;
}
#endif

#ifdef AI_Z_ENABLE_OPENCL
std::string OpenClDevices::deviceString(unsigned index, cl_device_info key) const {
  if (index >= handles.size()) return {};
  const auto* cl = dyn::opencl::api();
  std::size_t size = 0;
  if (!cl || cl->clGetDeviceInfo(handles[index], key, 0, nullptr, &size) != CL_SUCCESS ||
      !size || size > 4096) return {};
  std::string value(size, '\0');
  if (cl->clGetDeviceInfo(handles[index], key, size, value.data(), nullptr) != CL_SUCCESS) return {};
  value.resize(size - 1);  // Exclude the terminating NUL.
  return value;
}

std::uint64_t OpenClDevices::discreteGlobalMemory(unsigned index) const {
  if (index >= handles.size()) return 0;
  const auto* cl = dyn::opencl::api();
  cl_bool shared = CL_TRUE;
  cl_ulong bytes{};
  if (!cl || cl->clGetDeviceInfo(handles[index], CL_DEVICE_HOST_UNIFIED_MEMORY, sizeof(shared), &shared, nullptr) ||
      shared || cl->clGetDeviceInfo(handles[index], CL_DEVICE_GLOBAL_MEM_SIZE, sizeof(bytes), &bytes, nullptr))
    return 0;
  return bytes;
}

std::string OpenClDevices::deviceVersion(unsigned index) const {
  return openClApiVersion(deviceString(index, CL_DEVICE_VERSION));
}

const OpenClDevices& openClDevices() {
  static const auto devices = [] {
    OpenClDevices result;
    const auto* cl = dyn::opencl::api();
    cl_uint count = 0;
    if (!cl || cl->clGetPlatformIDs(0, nullptr, &count) != CL_SUCCESS || !count) return result;
    std::vector<cl_platform_id> platforms(count);
    if (cl->clGetPlatformIDs(count, platforms.data(), nullptr) != CL_SUCCESS) return result;
    for (auto platform : platforms) {
      cl_uint n = 0;
      if (cl->clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, 0, nullptr, &n) != CL_SUCCESS || !n) continue;
      std::vector<cl_device_id> handles(n);
      if (cl->clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, n, handles.data(), nullptr) != CL_SUCCESS) continue;
      for (auto handle : handles) {
        cl_uint vendor = 0;
        cl->clGetDeviceInfo(handle, CL_DEVICE_VENDOR_ID, sizeof(vendor), &vendor, nullptr);
        GpuIdentity id{gpuVendor(vendor), std::nullopt};
#if defined(AI_Z_PLATFORM_WINDOWS) && defined(CL_DEVICE_LUID_VALID_KHR) && defined(CL_DEVICE_LUID_KHR)
        cl_bool valid = CL_FALSE;
        std::uint64_t luid{};
        if (cl->clGetDeviceInfo(handle, CL_DEVICE_LUID_VALID_KHR, sizeof(valid), &valid, nullptr) == CL_SUCCESS &&
            valid && cl->clGetDeviceInfo(handle, CL_DEVICE_LUID_KHR, sizeof(luid), &luid, nullptr) == CL_SUCCESS)
          id.luid = luid;
#endif
#if defined(CL_DEVICE_PCI_BUS_INFO_KHR)
        cl_device_pci_bus_info_khr pci{};
        if (cl->clGetDeviceInfo(handle, CL_DEVICE_PCI_BUS_INFO_KHR, sizeof(pci), &pci, nullptr) == CL_SUCCESS)
          id.pci = PciAddress{pci.pci_domain, pci.pci_bus, pci.pci_device, pci.pci_function};
#endif
#if defined(CL_DEVICE_TOPOLOGY_AMD) && defined(CL_DEVICE_TOPOLOGY_TYPE_PCIE_AMD)
        if (!id.pci && id.vendor == GpuVendor::Amd) {
          cl_device_topology_amd topology{};
          if (cl->clGetDeviceInfo(handle, CL_DEVICE_TOPOLOGY_AMD, sizeof(topology), &topology, nullptr) == CL_SUCCESS &&
              topology.pcie.type == CL_DEVICE_TOPOLOGY_TYPE_PCIE_AMD) {
            const auto& slot = topology.pcie;
            id.pci = PciAddress{0, static_cast<unsigned char>(slot.bus), static_cast<unsigned char>(slot.device),
                               static_cast<unsigned char>(slot.function)};
            id.hasDomain = false;
          }
        }
#endif
        result.handles.push_back(handle);
        result.identities.push_back(id);
      }
    }
    return result;
  }();
  return devices;
}
#endif

#ifdef AI_Z_ENABLE_VULKAN
std::string VulkanDevices::deviceVersion(unsigned index) const {
  if (index >= handles.size()) return {};
  // The instance version is capped by the benchmark. Report the API
  // advertised by the selected physical device, including the patch.
  VkPhysicalDeviceProperties props{};
  dyn::vulkan::api()->vkGetPhysicalDeviceProperties(handles[index], &props);
  const auto api = props.apiVersion;
  if (!api) return {};
  return std::to_string(VK_VERSION_MAJOR(api)) + "." + std::to_string(VK_VERSION_MINOR(api)) +
         "." + std::to_string(VK_VERSION_PATCH(api));
}

static std::optional<PciAddress> vulkanAddress(const dyn::vulkan::Api& vk, VkPhysicalDevice pd, uint32_t version) {
#if defined(VK_VERSION_1_1) && defined(VK_EXT_pci_bus_info)
  if (version < VK_API_VERSION_1_1 || !vk.vkGetPhysicalDeviceProperties2 || !vk.vkEnumerateDeviceExtensionProperties)
    return std::nullopt;
  uint32_t n = 0;
  if (vk.vkEnumerateDeviceExtensionProperties(pd, nullptr, &n, nullptr) != VK_SUCCESS || !n) return std::nullopt;
  std::vector<VkExtensionProperties> ext(n);
  if (vk.vkEnumerateDeviceExtensionProperties(pd, nullptr, &n, ext.data()) != VK_SUCCESS) return std::nullopt;
  const bool supported = std::any_of(ext.begin(), ext.end(), [](const auto& e) {
    return std::string_view(e.extensionName) == VK_EXT_PCI_BUS_INFO_EXTENSION_NAME;
  });
  if (!supported) return std::nullopt;
  auto pci = vkInfo<VkPhysicalDevicePCIBusInfoPropertiesEXT>(
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PCI_BUS_INFO_PROPERTIES_EXT);
  auto info = vkInfo<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
  info.pNext = &pci;
  vk.vkGetPhysicalDeviceProperties2(pd, &info);
  return PciAddress{pci.pciDomain, pci.pciBus, pci.pciDevice, pci.pciFunction};
#else
  return std::nullopt;
#endif
}

VulkanDevices::VulkanDevices() {
  const auto* vk = dyn::vulkan::api();
  if (!vk) return;
#if defined(VK_VERSION_1_1)
  if (vk->vkEnumerateInstanceVersion && vk->vkEnumerateInstanceVersion(&version) != VK_SUCCESS) return;
  version = std::min(version, VK_MAKE_VERSION(1, 3, 0));
#endif
  auto app = vkInfo<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
  app.pApplicationName = "ai-z";
  app.apiVersion = version;
  auto ci = vkInfo<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
  ci.pApplicationInfo = &app;
  VkInstance created{};
  if (vk->vkCreateInstance(&ci, nullptr, &created) != VK_SUCCESS) return;
  instance = created;
  uint32_t count = 0;
  if (vk->vkEnumeratePhysicalDevices(instance, &count, nullptr) != VK_SUCCESS || !count) return;
  std::vector<VkPhysicalDevice> physical(count);
  if (vk->vkEnumeratePhysicalDevices(instance, &count, physical.data()) != VK_SUCCESS) return;
  physical.resize(count);
  for (auto pd : physical) {
    VkPhysicalDeviceProperties props{};
    vk->vkGetPhysicalDeviceProperties(pd, &props);
    if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) continue;
    GpuIdentity id{gpuVendor(props.vendorID), std::nullopt};
    id.pci = vulkanAddress(*vk, pd, version);
#if defined(AI_Z_PLATFORM_WINDOWS) && defined(VK_VERSION_1_1)
    if (version >= VK_API_VERSION_1_1 && props.apiVersion >= VK_API_VERSION_1_1 && vk->vkGetPhysicalDeviceProperties2) {
      auto ids = vkInfo<VkPhysicalDeviceIDProperties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES);
      auto details = vkInfo<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
      details.pNext = &ids;
      vk->vkGetPhysicalDeviceProperties2(pd, &details);
      if (ids.deviceLUIDValid) id.luid = readLuid(ids.deviceLUID);
    }
#endif
    handles.push_back(pd);
    identities.push_back(id);
  }
}

VulkanDevices::~VulkanDevices() {
  if (instance) dyn::vulkan::api()->vkDestroyInstance(instance, nullptr);
}

const VulkanDevices& vulkanDevices() {
  static const VulkanDevices devices;
  return devices;
}
#endif

}  // namespace aiz::bench
