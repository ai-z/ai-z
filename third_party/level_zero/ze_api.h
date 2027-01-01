// MIT License. Copyright (C) 2019-2025 Intel Corporation.
// Declaration subset of oneapi-src/level-zero ze_api.h v1.19-r1.19.12.
// Only used for dynamic symbol types. No runtime or SDK linkage.
#pragma once
#include <stdint.h>
#include <stddef.h>

extern "C" {
typedef enum _ze_structure_type_t
{
    ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES = 0x3,
    ZE_STRUCTURE_TYPE_DEVICE_COMPUTE_PROPERTIES = 0x4,
    ZE_STRUCTURE_TYPE_DEVICE_MODULE_PROPERTIES = 0x5,
    ZE_STRUCTURE_TYPE_COMMAND_QUEUE_GROUP_PROPERTIES = 0x6,
    ZE_STRUCTURE_TYPE_CONTEXT_DESC = 0xd,
    ZE_STRUCTURE_TYPE_COMMAND_QUEUE_DESC = 0xe,
    ZE_STRUCTURE_TYPE_COMMAND_LIST_DESC = 0xf,
    ZE_STRUCTURE_TYPE_EVENT_POOL_DESC = 0x10,
    ZE_STRUCTURE_TYPE_EVENT_DESC = 0x11,
    ZE_STRUCTURE_TYPE_DEVICE_MEM_ALLOC_DESC = 0x15,
    ZE_STRUCTURE_TYPE_HOST_MEM_ALLOC_DESC = 0x16,
    ZE_STRUCTURE_TYPE_MODULE_DESC = 0x1b,
    ZE_STRUCTURE_TYPE_KERNEL_DESC = 0x1d,
    ZE_STRUCTURE_TYPE_PCI_EXT_PROPERTIES = 0x10008,
    ZE_STRUCTURE_TYPE_DEVICE_LUID_EXT_PROPERTIES = 0x1000d,
    ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES_1_2 = 0x00020006,
    ZE_STRUCTURE_TYPE_FORCE_UINT32 = 0x7fffffff
} ze_structure_type_t;

typedef struct _ze_device_luid_ext_t
{
    uint8_t id[8];
} ze_device_luid_ext_t;

typedef struct _ze_device_luid_ext_properties_t
{
    ze_structure_type_t stype;
    void* pNext;
    ze_device_luid_ext_t luid;
    uint32_t nodeMask;
} ze_device_luid_ext_properties_t;

typedef enum _ze_result_t
{
    ZE_RESULT_SUCCESS = 0,
    ZE_RESULT_ERROR_MODULE_BUILD_FAILURE = 0x70000004,
    ZE_RESULT_ERROR_INSUFFICIENT_PERMISSIONS = 0x70010000,
    ZE_RESULT_ERROR_UNSUPPORTED_FEATURE = 0x78000003,
    ZE_RESULT_FORCE_UINT32 = 0x7fffffff
} ze_result_t;

typedef uint8_t ze_bool_t;
typedef uint32_t ze_init_flags_t;

typedef struct _ze_driver_handle_t *ze_driver_handle_t;

typedef enum _ze_api_version_t
{
    ZE_API_VERSION_FORCE_UINT32 = 0x7fffffff
} ze_api_version_t;

typedef struct _ze_driver_extension_properties_t
{
    char name[256];
    uint32_t version;
} ze_driver_extension_properties_t;

typedef struct _ze_device_handle_t *ze_device_handle_t;

typedef enum _ze_device_type_t
{
    ZE_DEVICE_TYPE_GPU = 1,
    ZE_DEVICE_TYPE_CPU = 2,
    ZE_DEVICE_TYPE_FPGA = 3,
    ZE_DEVICE_TYPE_MCA = 4,
    ZE_DEVICE_TYPE_VPU = 5,
    ZE_DEVICE_TYPE_FORCE_UINT32 = 0x7fffffff
} ze_device_type_t;

typedef uint32_t ze_device_property_flags_t;

typedef struct _ze_device_uuid_t
{
    uint8_t id[16];
} ze_device_uuid_t;

typedef struct _ze_device_properties_t
{
    ze_structure_type_t stype;
    void* pNext;
    ze_device_type_t type;
    uint32_t vendorId;
    uint32_t deviceId;
    ze_device_property_flags_t flags;
    uint32_t subdeviceId;
    uint32_t coreClockRate;
    uint64_t maxMemAllocSize;
    uint32_t maxHardwareContexts;
    uint32_t maxCommandQueuePriority;
    uint32_t numThreadsPerEU;
    uint32_t physicalEUSimdWidth;
    uint32_t numEUsPerSubslice;
    uint32_t numSubslicesPerSlice;
    uint32_t numSlices;
    uint64_t timerResolution;
    uint32_t timestampValidBits;
    uint32_t kernelTimestampValidBits;
    ze_device_uuid_t uuid;
    char name[256];
} ze_device_properties_t;

typedef struct _ze_device_compute_properties_t
{
    ze_structure_type_t stype;
    void* pNext;
    uint32_t maxTotalGroupSize;
    uint32_t maxGroupSizeX;
    uint32_t maxGroupSizeY;
    uint32_t maxGroupSizeZ;
    uint32_t maxGroupCountX;
    uint32_t maxGroupCountY;
    uint32_t maxGroupCountZ;
    uint32_t maxSharedLocalMemory;
    uint32_t numSubGroupSizes;
    uint32_t subGroupSizes[8];
} ze_device_compute_properties_t;

typedef uint32_t ze_device_module_flags_t;

typedef uint32_t ze_device_fp_flags_t;

typedef struct _ze_native_kernel_uuid_t
{
    uint8_t id[16];
} ze_native_kernel_uuid_t;

typedef struct _ze_device_module_properties_t
{
    ze_structure_type_t stype;
    void* pNext;
    uint32_t spirvVersionSupported;
    ze_device_module_flags_t flags;
    ze_device_fp_flags_t fp16flags;
    ze_device_fp_flags_t fp32flags;
    ze_device_fp_flags_t fp64flags;
    uint32_t maxArgumentsSize;
    uint32_t printfBufferSize;
    ze_native_kernel_uuid_t nativeKernelSupported;
} ze_device_module_properties_t;

typedef uint32_t ze_command_queue_group_property_flags_t;

typedef struct _ze_command_queue_group_properties_t
{
    ze_structure_type_t stype;
    void* pNext;
    ze_command_queue_group_property_flags_t flags;
    size_t maxMemoryFillPatternSize;
    uint32_t numQueues;
} ze_command_queue_group_properties_t;

typedef struct _ze_pci_address_ext_t
{
    uint32_t domain;
    uint32_t bus;
    uint32_t device;
    uint32_t function;
} ze_pci_address_ext_t;

typedef struct _ze_pci_speed_ext_t
{
    int32_t genVersion;
    int32_t width;
    int64_t maxBandwidth;
} ze_pci_speed_ext_t;

typedef struct _ze_pci_ext_properties_t
{
    ze_structure_type_t stype;
    void* pNext;
    ze_pci_address_ext_t address;
    ze_pci_speed_ext_t maxSpeed;
} ze_pci_ext_properties_t;

typedef uint32_t ze_context_flags_t;

typedef struct _ze_context_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    ze_context_flags_t flags;
} ze_context_desc_t;

typedef struct _ze_context_handle_t *ze_context_handle_t;

typedef uint32_t ze_command_queue_flags_t;

typedef enum _ze_command_queue_mode_t
{
    ZE_COMMAND_QUEUE_MODE_DEFAULT = 0,
    ZE_COMMAND_QUEUE_MODE_SYNCHRONOUS = 1,
    ZE_COMMAND_QUEUE_MODE_ASYNCHRONOUS = 2,
    ZE_COMMAND_QUEUE_MODE_FORCE_UINT32 = 0x7fffffff
} ze_command_queue_mode_t;

typedef enum _ze_command_queue_priority_t
{
    ZE_COMMAND_QUEUE_PRIORITY_NORMAL = 0,
    ZE_COMMAND_QUEUE_PRIORITY_PRIORITY_LOW = 1,
    ZE_COMMAND_QUEUE_PRIORITY_PRIORITY_HIGH = 2,
    ZE_COMMAND_QUEUE_PRIORITY_FORCE_UINT32 = 0x7fffffff
} ze_command_queue_priority_t;

typedef struct _ze_command_queue_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    uint32_t ordinal;
    uint32_t index;
    ze_command_queue_flags_t flags;
    ze_command_queue_mode_t mode;
    ze_command_queue_priority_t priority;
} ze_command_queue_desc_t;

typedef struct _ze_command_list_handle_t *ze_command_list_handle_t;
typedef struct _ze_command_queue_handle_t *ze_command_queue_handle_t;
typedef struct _ze_fence_handle_t *ze_fence_handle_t;
typedef struct _ze_command_list_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    uint32_t commandQueueGroupOrdinal;
    uint32_t flags;
} ze_command_list_desc_t;

typedef struct _ze_event_handle_t *ze_event_handle_t;

typedef struct _ze_kernel_handle_t *ze_kernel_handle_t;

typedef struct _ze_group_count_t
{
    uint32_t groupCountX;
    uint32_t groupCountY;
    uint32_t groupCountZ;
} ze_group_count_t;

typedef uint32_t ze_host_mem_alloc_flags_t;

typedef struct _ze_host_mem_alloc_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    ze_host_mem_alloc_flags_t flags;
} ze_host_mem_alloc_desc_t;

typedef uint32_t ze_device_mem_alloc_flags_t;

typedef struct _ze_device_mem_alloc_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    ze_device_mem_alloc_flags_t flags;
    uint32_t ordinal;
} ze_device_mem_alloc_desc_t;

typedef enum _ze_module_format_t
{
    ZE_MODULE_FORMAT_IL_SPIRV = 0,
    ZE_MODULE_FORMAT_NATIVE = 1,
    ZE_MODULE_FORMAT_FORCE_UINT32 = 0x7fffffff
} ze_module_format_t;

typedef struct _ze_module_constants_t
{
    uint32_t numConstants;
    const uint32_t* pConstantIds;
    const void** pConstantValues;
} ze_module_constants_t;

typedef struct _ze_module_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    ze_module_format_t format;
    size_t inputSize;
    const uint8_t* pInputModule;
    const char* pBuildFlags;
    const ze_module_constants_t* pConstants;
} ze_module_desc_t;

typedef struct _ze_module_handle_t *ze_module_handle_t;

typedef struct _ze_module_build_log_handle_t *ze_module_build_log_handle_t;

typedef uint32_t ze_kernel_flags_t;

typedef struct _ze_kernel_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    ze_kernel_flags_t flags;
    const char* pKernelName;
} ze_kernel_desc_t;

typedef uint32_t ze_event_pool_flags_t;

typedef struct _ze_event_pool_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    ze_event_pool_flags_t flags;
    uint32_t count;
} ze_event_pool_desc_t;

typedef struct _ze_event_pool_handle_t *ze_event_pool_handle_t;

typedef uint32_t ze_event_scope_flags_t;

typedef struct _ze_event_desc_t
{
    ze_structure_type_t stype;
    const void* pNext;
    uint32_t index;
    ze_event_scope_flags_t signal;
    ze_event_scope_flags_t wait;
} ze_event_desc_t;

typedef struct _ze_kernel_timestamp_data_t
{
    uint64_t kernelStart;
    uint64_t kernelEnd;
} ze_kernel_timestamp_data_t;

typedef struct _ze_kernel_timestamp_result_t
{
    ze_kernel_timestamp_data_t global;
    ze_kernel_timestamp_data_t context;
} ze_kernel_timestamp_result_t;

typedef enum _ze_init_flag_t
{
    ZE_INIT_FLAG_GPU_ONLY = (1u << 0),
    ZE_INIT_FLAG_VPU_ONLY = (1u << 1),
    ZE_INIT_FLAG_FORCE_UINT32 = 0x7fffffff
} ze_init_flag_t;

typedef enum _ze_device_property_flag_t
{
    ZE_DEVICE_PROPERTY_FLAG_INTEGRATED = (1u << 0),
    ZE_DEVICE_PROPERTY_FLAG_SUBDEVICE = (1u << 1),
    ZE_DEVICE_PROPERTY_FLAG_ECC = (1u << 2),
    ZE_DEVICE_PROPERTY_FLAG_ONDEMANDPAGING = (1u << 3),
    ZE_DEVICE_PROPERTY_FLAG_FORCE_UINT32 = 0x7fffffff
} ze_device_property_flag_t;

typedef enum _ze_device_module_flag_t
{
    ZE_DEVICE_MODULE_FLAG_FP16 = (1u << 0),
    ZE_DEVICE_MODULE_FLAG_FP64 = (1u << 1),
    ZE_DEVICE_MODULE_FLAG_INT64_ATOMICS = (1u << 2),
    ZE_DEVICE_MODULE_FLAG_DP4A = (1u << 3),
    ZE_DEVICE_MODULE_FLAG_FORCE_UINT32 = 0x7fffffff
} ze_device_module_flag_t;

typedef enum _ze_command_queue_group_property_flag_t
{
    ZE_COMMAND_QUEUE_GROUP_PROPERTY_FLAG_COMPUTE = (1u << 0),
    ZE_COMMAND_QUEUE_GROUP_PROPERTY_FLAG_COPY = (1u << 1),
    ZE_COMMAND_QUEUE_GROUP_PROPERTY_FLAG_COOPERATIVE_KERNELS = (1u << 2),
    ZE_COMMAND_QUEUE_GROUP_PROPERTY_FLAG_METRICS = (1u << 3),
    ZE_COMMAND_QUEUE_GROUP_PROPERTY_FLAG_FORCE_UINT32 = 0x7fffffff
} ze_command_queue_group_property_flag_t;

typedef enum _ze_event_pool_flag_t
{
    ZE_EVENT_POOL_FLAG_HOST_VISIBLE = (1u << 0),
    ZE_EVENT_POOL_FLAG_IPC = (1u << 1),
    ZE_EVENT_POOL_FLAG_KERNEL_TIMESTAMP = (1u << 2),
    ZE_EVENT_POOL_FLAG_KERNEL_MAPPED_TIMESTAMP = (1u << 3),
    ZE_EVENT_POOL_FLAG_FORCE_UINT32 = 0x7fffffff
} ze_event_pool_flag_t;

typedef enum _ze_event_scope_flag_t
{
    ZE_EVENT_SCOPE_FLAG_SUBDEVICE = (1u << 0),
    ZE_EVENT_SCOPE_FLAG_DEVICE = (1u << 1),
    ZE_EVENT_SCOPE_FLAG_HOST = (1u << 2),
    ZE_EVENT_SCOPE_FLAG_FORCE_UINT32 = 0x7fffffff
} ze_event_scope_flag_t;

ze_result_t zeInit(ze_init_flags_t flags);
ze_result_t zeDriverGet(uint32_t* pCount, ze_driver_handle_t* phDrivers);
ze_result_t zeDriverGetApiVersion(ze_driver_handle_t hDriver, ze_api_version_t* version);
ze_result_t zeDriverGetExtensionProperties(ze_driver_handle_t hDriver, uint32_t* pCount, ze_driver_extension_properties_t* pExtensionProperties);
ze_result_t zeDeviceGet(ze_driver_handle_t hDriver, uint32_t* pCount, ze_device_handle_t* phDevices);
ze_result_t zeDeviceGetSubDevices(ze_device_handle_t hDevice, uint32_t* pCount, ze_device_handle_t* phSubdevices);
ze_result_t zeDeviceGetProperties(ze_device_handle_t hDevice, ze_device_properties_t* pDeviceProperties);
ze_result_t zeDeviceGetComputeProperties(ze_device_handle_t hDevice, ze_device_compute_properties_t* pComputeProperties);
ze_result_t zeDeviceGetModuleProperties(ze_device_handle_t hDevice, ze_device_module_properties_t* pModuleProperties);
ze_result_t zeDeviceGetCommandQueueGroupProperties(ze_device_handle_t hDevice, uint32_t* pCount, ze_command_queue_group_properties_t* pCommandQueueGroupProperties);
ze_result_t zeDevicePciGetPropertiesExt(ze_device_handle_t hDevice, ze_pci_ext_properties_t* pPciProperties);
ze_result_t zeContextCreate(ze_driver_handle_t hDriver, const ze_context_desc_t* desc, ze_context_handle_t* phContext);
ze_result_t zeContextDestroy(ze_context_handle_t hContext);
ze_result_t zeCommandListCreateImmediate(ze_context_handle_t hContext, ze_device_handle_t hDevice, const ze_command_queue_desc_t* altdesc, ze_command_list_handle_t* phCommandList);
ze_result_t zeCommandListDestroy(ze_command_list_handle_t hCommandList);
ze_result_t zeCommandQueueCreate(ze_context_handle_t hContext, ze_device_handle_t hDevice, const ze_command_queue_desc_t* desc, ze_command_queue_handle_t* phCommandQueue);
ze_result_t zeCommandQueueSynchronize(ze_command_queue_handle_t hCommandQueue, uint64_t timeout);
ze_result_t zeCommandQueueDestroy(ze_command_queue_handle_t hCommandQueue);
ze_result_t zeCommandQueueExecuteCommandLists(ze_command_queue_handle_t hCommandQueue, uint32_t numCommandLists, ze_command_list_handle_t* phCommandLists, ze_fence_handle_t hFence);
ze_result_t zeCommandListCreate(ze_context_handle_t hContext, ze_device_handle_t hDevice, const ze_command_list_desc_t* desc, ze_command_list_handle_t* phCommandList);
ze_result_t zeCommandListReset(ze_command_list_handle_t hCommandList);
ze_result_t zeCommandListClose(ze_command_list_handle_t hCommandList);
ze_result_t zeCommandListAppendBarrier(ze_command_list_handle_t hCommandList, ze_event_handle_t hSignalEvent, uint32_t numWaitEvents, ze_event_handle_t* phWaitEvents);
ze_result_t zeCommandListAppendMemoryCopy(ze_command_list_handle_t hCommandList, void* dstptr, const void* srcptr, size_t size, ze_event_handle_t hSignalEvent, uint32_t numWaitEvents, ze_event_handle_t* phWaitEvents);
ze_result_t zeCommandListAppendLaunchKernel(ze_command_list_handle_t hCommandList, ze_kernel_handle_t hKernel, const ze_group_count_t* pLaunchFuncArgs, ze_event_handle_t hSignalEvent, uint32_t numWaitEvents, ze_event_handle_t* phWaitEvents);
ze_result_t zeMemAllocHost(ze_context_handle_t hContext, const ze_host_mem_alloc_desc_t* host_desc, size_t size, size_t alignment, void** pptr);
ze_result_t zeMemAllocDevice(ze_context_handle_t hContext, const ze_device_mem_alloc_desc_t* device_desc, size_t size, size_t alignment, ze_device_handle_t hDevice, void** pptr);
ze_result_t zeMemFree(ze_context_handle_t hContext, void* ptr);
ze_result_t zeModuleCreate(ze_context_handle_t hContext, ze_device_handle_t hDevice, const ze_module_desc_t* desc, ze_module_handle_t* phModule, ze_module_build_log_handle_t* phBuildLog);
ze_result_t zeModuleDestroy(ze_module_handle_t hModule);
ze_result_t zeModuleBuildLogGetString(ze_module_build_log_handle_t hModuleBuildLog, size_t* pSize, char* pBuildLog);
ze_result_t zeModuleBuildLogDestroy(ze_module_build_log_handle_t hModuleBuildLog);
ze_result_t zeKernelCreate(ze_module_handle_t hModule, const ze_kernel_desc_t* desc, ze_kernel_handle_t* phKernel);
ze_result_t zeKernelDestroy(ze_kernel_handle_t hKernel);
ze_result_t zeKernelSetGroupSize(ze_kernel_handle_t hKernel, uint32_t groupSizeX, uint32_t groupSizeY, uint32_t groupSizeZ);
ze_result_t zeKernelSetArgumentValue(ze_kernel_handle_t hKernel, uint32_t argIndex, size_t argSize, const void* pArgValue);
ze_result_t zeEventPoolCreate(ze_context_handle_t hContext, const ze_event_pool_desc_t* desc, uint32_t numDevices, ze_device_handle_t* phDevices, ze_event_pool_handle_t* phEventPool);
ze_result_t zeEventPoolDestroy(ze_event_pool_handle_t hEventPool);
ze_result_t zeEventCreate(ze_event_pool_handle_t hEventPool, const ze_event_desc_t* desc, ze_event_handle_t* phEvent);
ze_result_t zeEventDestroy(ze_event_handle_t hEvent);
ze_result_t zeEventHostSignal(ze_event_handle_t hEvent);
ze_result_t zeEventHostReset(ze_event_handle_t hEvent);
ze_result_t zeEventQueryKernelTimestamp(ze_event_handle_t hEvent, ze_kernel_timestamp_result_t* dstptr);
}
