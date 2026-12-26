// MIT License. Copyright (C) 2019-2025 Intel Corporation.
// Declaration subset of oneapi-src/level-zero zes_api.h v1.19-r1.19.12.
// For dynamic symbol types only. No runtime or SDK linkage.
#pragma once
#include "ze_api.h"

extern "C" {

#define ZES_STRING_PROPERTY_SIZE 64
#define ZES_MAX_RAS_ERROR_CATEGORY_COUNT 7
#define ZES_DEVICE_HEALTH_EXT_NAME "ZES_extension_device_health"
#define ZES_MEM_PAGE_OFFLINE_STATE_EXP_NAME "ZES_extension_mem_state"
#define ZES_RAS_GET_STATE_EXP_NAME "ZES_extension_ras_state"

typedef uint32_t zes_init_flags_t;

typedef ze_driver_handle_t zes_driver_handle_t;

typedef ze_device_handle_t zes_device_handle_t;

typedef enum _zes_structure_type_t
{
    ZES_STRUCTURE_TYPE_DEVICE_PROPERTIES = 0x1,
    ZES_STRUCTURE_TYPE_PCI_PROPERTIES = 0x2,
    ZES_STRUCTURE_TYPE_ENGINE_PROPERTIES = 0x5,
    ZES_STRUCTURE_TYPE_FREQ_PROPERTIES = 0x9,
    ZES_STRUCTURE_TYPE_MEM_PROPERTIES = 0xb,
    ZES_STRUCTURE_TYPE_POWER_PROPERTIES = 0xd,
    ZES_STRUCTURE_TYPE_RAS_PROPERTIES = 0xf,
    ZES_STRUCTURE_TYPE_TEMP_PROPERTIES = 0x14,
    ZES_STRUCTURE_TYPE_PCI_STATE = 0x17,
    ZES_STRUCTURE_TYPE_FREQ_STATE = 0x1b,
    ZES_STRUCTURE_TYPE_MEM_STATE = 0x1e,
    ZES_STRUCTURE_TYPE_RAS_STATE = 0x22,
    ZES_STRUCTURE_TYPE_DEVICE_ECC_PROPERTIES = 0x26,
    ZES_STRUCTURE_TYPE_POWER_LIMIT_EXT_DESC = 0x27,
    ZES_STRUCTURE_TYPE_POWER_EXT_PROPERTIES = 0x28,
    ZES_STRUCTURE_TYPE_MEMORY_PAGE_OFFLINE_STATE_EXP = 0x00020003,
    ZES_STRUCTURE_TYPE_FORCE_UINT32 = 0x7fffffff
} zes_structure_type_t;

typedef struct _zes_device_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    ze_device_properties_t core;
    uint32_t numSubdevices;
    char serialNumber[ZES_STRING_PROPERTY_SIZE];
    char boardNumber[ZES_STRING_PROPERTY_SIZE];
    char brandName[ZES_STRING_PROPERTY_SIZE];
    char modelName[ZES_STRING_PROPERTY_SIZE];
    char vendorName[ZES_STRING_PROPERTY_SIZE];
    char driverVersion[ZES_STRING_PROPERTY_SIZE];
} zes_device_properties_t;

typedef enum _zes_device_ecc_state_t
{
    ZES_DEVICE_ECC_STATE_UNAVAILABLE = 0,
    ZES_DEVICE_ECC_STATE_ENABLED = 1,
    ZES_DEVICE_ECC_STATE_DISABLED = 2,
    ZES_DEVICE_ECC_STATE_FORCE_UINT32 = 0x7fffffff
} zes_device_ecc_state_t;

typedef enum _zes_device_action_t
{
    ZES_DEVICE_ACTION_NONE = 0,
    ZES_DEVICE_ACTION_WARM_CARD_RESET = 1,
    ZES_DEVICE_ACTION_COLD_CARD_RESET = 2,
    ZES_DEVICE_ACTION_COLD_SYSTEM_REBOOT = 3,
    ZES_DEVICE_ACTION_FORCE_UINT32 = 0x7fffffff
} zes_device_action_t;

typedef struct _zes_device_ecc_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    zes_device_ecc_state_t currentState;
    zes_device_ecc_state_t pendingState;
    zes_device_action_t pendingAction;
} zes_device_ecc_properties_t;

typedef enum _zes_device_health_status_ext_t
{
    ZES_DEVICE_HEALTH_STATUS_EXT_OK = 0,
    ZES_DEVICE_HEALTH_STATUS_EXT_WARNING = 1,
    ZES_DEVICE_HEALTH_STATUS_EXT_CRITICAL = 2,
    ZES_DEVICE_HEALTH_STATUS_EXT_FAILED = 3,
    ZES_DEVICE_HEALTH_STATUS_EXT_FORCE_UINT32 = 0x7fffffff
} zes_device_health_status_ext_t;

typedef struct _zes_pci_address_t
{
    uint32_t domain;
    uint32_t bus;
    uint32_t device;
    uint32_t function;
} zes_pci_address_t;

typedef struct _zes_pci_speed_t
{
    int32_t gen;
    int32_t width;
    int64_t maxBandwidth;
} zes_pci_speed_t;

typedef struct _zes_pci_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    zes_pci_address_t address;
    zes_pci_speed_t maxSpeed;
    ze_bool_t haveBandwidthCounters;
    ze_bool_t havePacketCounters;
    ze_bool_t haveReplayCounters;
} zes_pci_properties_t;

typedef enum _zes_pci_link_status_t
{
    ZES_PCI_LINK_STATUS_UNKNOWN = 0,
    ZES_PCI_LINK_STATUS_GOOD = 1,
    ZES_PCI_LINK_STATUS_QUALITY_ISSUES = 2,
    ZES_PCI_LINK_STATUS_STABILITY_ISSUES = 3,
    ZES_PCI_LINK_STATUS_FORCE_UINT32 = 0x7fffffff
} zes_pci_link_status_t;

typedef uint32_t zes_pci_link_qual_issue_flags_t;

typedef uint32_t zes_pci_link_stab_issue_flags_t;

typedef struct _zes_pci_state_t
{
    zes_structure_type_t stype;
    const void* pNext;
    zes_pci_link_status_t status;
    zes_pci_link_qual_issue_flags_t qualityIssues;
    zes_pci_link_stab_issue_flags_t stabilityIssues;
    zes_pci_speed_t speed;
} zes_pci_state_t;

typedef struct _zes_pci_stats_t
{
    uint64_t timestamp;
    uint64_t replayCounter;
    uint64_t packetCounter;
    uint64_t rxCounter;
    uint64_t txCounter;
    zes_pci_speed_t speed;
} zes_pci_stats_t;

typedef struct _zes_mem_handle_t *zes_mem_handle_t;

typedef enum _zes_mem_type_t
{
    ZES_MEM_TYPE_HBM = 0,
    ZES_MEM_TYPE_DDR = 1,
    ZES_MEM_TYPE_DDR3 = 2,
    ZES_MEM_TYPE_DDR4 = 3,
    ZES_MEM_TYPE_DDR5 = 4,
    ZES_MEM_TYPE_LPDDR = 5,
    ZES_MEM_TYPE_LPDDR3 = 6,
    ZES_MEM_TYPE_LPDDR4 = 7,
    ZES_MEM_TYPE_LPDDR5 = 8,
    ZES_MEM_TYPE_SRAM = 9,
    ZES_MEM_TYPE_L1 = 10,
    ZES_MEM_TYPE_L3 = 11,
    ZES_MEM_TYPE_GRF = 12,
    ZES_MEM_TYPE_SLM = 13,
    ZES_MEM_TYPE_GDDR4 = 14,
    ZES_MEM_TYPE_GDDR5 = 15,
    ZES_MEM_TYPE_GDDR5X = 16,
    ZES_MEM_TYPE_GDDR6 = 17,
    ZES_MEM_TYPE_GDDR6X = 18,
    ZES_MEM_TYPE_GDDR7 = 19,
    ZES_MEM_TYPE_LPDDR5X = 20,
    ZES_MEM_TYPE_HBM2 = 21,
    ZES_MEM_TYPE_DDR2 = 22,
    ZES_MEM_TYPE_HBM2E = 23,
    ZES_MEM_TYPE_HBM3 = 24,
    ZES_MEM_TYPE_HBM3E = 25,
    ZES_MEM_TYPE_HBM4 = 26,
    ZES_MEM_TYPE_LPDDR6 = 27,
    ZES_MEM_TYPE_FORCE_UINT32 = 0x7fffffff
} zes_mem_type_t;

typedef enum _zes_mem_loc_t
{
    ZES_MEM_LOC_SYSTEM = 0,
    ZES_MEM_LOC_DEVICE = 1,
    ZES_MEM_LOC_FORCE_UINT32 = 0x7fffffff
} zes_mem_loc_t;

typedef struct _zes_mem_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    zes_mem_type_t type;
    ze_bool_t onSubdevice;
    uint32_t subdeviceId;
    zes_mem_loc_t location;
    uint64_t physicalSize;
    int32_t busWidth;
    int32_t numChannels;
} zes_mem_properties_t;

typedef enum _zes_mem_health_t
{
    ZES_MEM_HEALTH_UNKNOWN = 0,
    ZES_MEM_HEALTH_OK = 1,
    ZES_MEM_HEALTH_DEGRADED = 2,
    ZES_MEM_HEALTH_CRITICAL = 3,
    ZES_MEM_HEALTH_REPLACE = 4,
    ZES_MEM_HEALTH_FORCE_UINT32 = 0x7fffffff
} zes_mem_health_t;

typedef struct _zes_mem_state_t
{
    zes_structure_type_t stype;
    const void* pNext;
    zes_mem_health_t health;
    uint64_t free;
    uint64_t size;
} zes_mem_state_t;

typedef struct _zes_mem_bandwidth_t
{
    uint64_t readCounter;
    uint64_t writeCounter;
    uint64_t maxBandwidth;
    uint64_t timestamp;
} zes_mem_bandwidth_t;

typedef struct _zes_engine_handle_t *zes_engine_handle_t;

typedef enum _zes_engine_group_t
{
    ZES_ENGINE_GROUP_ALL = 0,
    ZES_ENGINE_GROUP_COMPUTE_ALL = 1,
    ZES_ENGINE_GROUP_MEDIA_ALL = 2,
    ZES_ENGINE_GROUP_COPY_ALL = 3,
    ZES_ENGINE_GROUP_COMPUTE_SINGLE = 4,
    ZES_ENGINE_GROUP_RENDER_SINGLE = 5,
    ZES_ENGINE_GROUP_MEDIA_DECODE_SINGLE = 6,
    ZES_ENGINE_GROUP_MEDIA_ENCODE_SINGLE = 7,
    ZES_ENGINE_GROUP_COPY_SINGLE = 8,
    ZES_ENGINE_GROUP_MEDIA_ENHANCEMENT_SINGLE = 9,
    ZES_ENGINE_GROUP_3D_SINGLE = 10,
    ZES_ENGINE_GROUP_3D_RENDER_COMPUTE_ALL = 11,
    ZES_ENGINE_GROUP_RENDER_ALL = 12,
    ZES_ENGINE_GROUP_3D_ALL = 13,
    ZES_ENGINE_GROUP_MEDIA_CODEC_SINGLE = 14,
    ZES_ENGINE_GROUP_FORCE_UINT32 = 0x7fffffff
} zes_engine_group_t;

typedef struct _zes_engine_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    zes_engine_group_t type;
    ze_bool_t onSubdevice;
    uint32_t subdeviceId;
} zes_engine_properties_t;

typedef struct _zes_engine_stats_t
{
    uint64_t activeTime;
    uint64_t timestamp;
} zes_engine_stats_t;

typedef struct _zes_pwr_handle_t *zes_pwr_handle_t;

typedef struct _zes_power_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    ze_bool_t onSubdevice;
    uint32_t subdeviceId;
    ze_bool_t canControl;
    ze_bool_t isEnergyThresholdSupported;
    int32_t defaultLimit;
    int32_t minLimit;
    int32_t maxLimit;
} zes_power_properties_t;

typedef struct _zes_power_energy_counter_t
{
    uint64_t energy;
    uint64_t timestamp;
} zes_power_energy_counter_t;

typedef struct _zes_power_sustained_limit_t
{
    ze_bool_t enabled;
    int32_t power;
    int32_t interval;
} zes_power_sustained_limit_t;

typedef struct _zes_power_burst_limit_t
{
    ze_bool_t enabled;
    int32_t power;
} zes_power_burst_limit_t;

typedef struct _zes_power_peak_limit_t
{
    int32_t powerAC;
    int32_t powerDC;
} zes_power_peak_limit_t;

typedef enum _zes_power_level_t
{
    ZES_POWER_LEVEL_UNKNOWN = 0,
    ZES_POWER_LEVEL_SUSTAINED = 1,
    ZES_POWER_LEVEL_BURST = 2,
    ZES_POWER_LEVEL_PEAK = 3,
    ZES_POWER_LEVEL_INSTANTANEOUS = 4,
    ZES_POWER_LEVEL_FORCE_UINT32 = 0x7fffffff
} zes_power_level_t;

typedef enum _zes_power_source_t
{
    ZES_POWER_SOURCE_ANY = 0,
    ZES_POWER_SOURCE_MAINS = 1,
    ZES_POWER_SOURCE_BATTERY = 2,
    ZES_POWER_SOURCE_FORCE_UINT32 = 0x7fffffff
} zes_power_source_t;

typedef enum _zes_limit_unit_t
{
    ZES_LIMIT_UNIT_UNKNOWN = 0,
    ZES_LIMIT_UNIT_CURRENT = 1,
    ZES_LIMIT_UNIT_POWER = 2,
    ZES_LIMIT_UNIT_FORCE_UINT32 = 0x7fffffff
} zes_limit_unit_t;

typedef struct _zes_power_limit_ext_desc_t
{
    zes_structure_type_t stype;
    const void* pNext;
    zes_power_level_t level;
    zes_power_source_t source;
    zes_limit_unit_t limitUnit;
    ze_bool_t enabledStateLocked;
    ze_bool_t enabled;
    ze_bool_t intervalValueLocked;
    int32_t interval;
    ze_bool_t limitValueLocked;
    int32_t limit;
} zes_power_limit_ext_desc_t;

typedef struct _zes_freq_handle_t *zes_freq_handle_t;

typedef enum _zes_freq_domain_t
{
    ZES_FREQ_DOMAIN_GPU = 0,
    ZES_FREQ_DOMAIN_MEMORY = 1,
    ZES_FREQ_DOMAIN_MEDIA = 2,
    ZES_FREQ_DOMAIN_FORCE_UINT32 = 0x7fffffff
} zes_freq_domain_t;

typedef struct _zes_freq_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    zes_freq_domain_t type;
    ze_bool_t onSubdevice;
    uint32_t subdeviceId;
    ze_bool_t canControl;
    ze_bool_t isThrottleEventSupported;
    double min;
    double max;
} zes_freq_properties_t;

typedef uint32_t zes_freq_throttle_reason_flags_t;

typedef struct _zes_freq_state_t
{
    zes_structure_type_t stype;
    const void* pNext;
    double currentVoltage;
    double request;
    double tdp;
    double efficient;
    double actual;
    zes_freq_throttle_reason_flags_t throttleReasons;
} zes_freq_state_t;

typedef struct _zes_temp_handle_t *zes_temp_handle_t;

typedef enum _zes_temp_sensors_t
{
    ZES_TEMP_SENSORS_GLOBAL = 0,
    ZES_TEMP_SENSORS_GPU = 1,
    ZES_TEMP_SENSORS_MEMORY = 2,
    ZES_TEMP_SENSORS_GLOBAL_MIN = 3,
    ZES_TEMP_SENSORS_GPU_MIN = 4,
    ZES_TEMP_SENSORS_MEMORY_MIN = 5,
    ZES_TEMP_SENSORS_GPU_BOARD = 6,
    ZES_TEMP_SENSORS_GPU_BOARD_MIN = 7,
    ZES_TEMP_SENSORS_VOLTAGE_REGULATOR = 8,
    ZES_TEMP_SENSORS_COMPOSITE = 9,
    ZES_TEMP_SENSORS_GPU_BOARD_SINGLE = 10,
    ZES_TEMP_SENSORS_VOLTAGE_REGULATOR_SINGLE = 11,
    ZES_TEMP_SENSORS_FORCE_UINT32 = 0x7fffffff
} zes_temp_sensors_t;

typedef struct _zes_temp_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    zes_temp_sensors_t type;
    ze_bool_t onSubdevice;
    uint32_t subdeviceId;
    double maxTemperature;
    ze_bool_t isCriticalTempSupported;
    ze_bool_t isThreshold1Supported;
    ze_bool_t isThreshold2Supported;
} zes_temp_properties_t;

typedef struct _zes_fan_handle_t *zes_fan_handle_t;

typedef enum _zes_fan_speed_units_t
{
    ZES_FAN_SPEED_UNITS_RPM = 0,
    ZES_FAN_SPEED_UNITS_PERCENT = 1,
    ZES_FAN_SPEED_UNITS_FORCE_UINT32 = 0x7fffffff
} zes_fan_speed_units_t;

typedef struct _zes_fabric_port_handle_t *zes_fabric_port_handle_t;

typedef struct _zes_fabric_port_throughput_t
{
    uint64_t timestamp;
    uint64_t rxCounter;
    uint64_t txCounter;
} zes_fabric_port_throughput_t;

typedef struct _zes_ras_handle_t *zes_ras_handle_t;

typedef enum _zes_ras_error_type_t
{
    ZES_RAS_ERROR_TYPE_CORRECTABLE = 0,
    ZES_RAS_ERROR_TYPE_UNCORRECTABLE = 1,
    ZES_RAS_ERROR_TYPE_FORCE_UINT32 = 0x7fffffff
} zes_ras_error_type_t;

typedef struct _zes_ras_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    zes_ras_error_type_t type;
    ze_bool_t onSubdevice;
    uint32_t subdeviceId;
} zes_ras_properties_t;

typedef struct _zes_ras_state_t
{
    zes_structure_type_t stype;
    const void* pNext;
    uint64_t category[ZES_MAX_RAS_ERROR_CATEGORY_COUNT];
} zes_ras_state_t;

typedef enum _zes_ras_error_category_exp_t
{
    ZES_RAS_ERROR_CATEGORY_EXP_RESET = 0,
    ZES_RAS_ERROR_CATEGORY_EXP_PROGRAMMING_ERRORS = 1,
    ZES_RAS_ERROR_CATEGORY_EXP_DRIVER_ERRORS = 2,
    ZES_RAS_ERROR_CATEGORY_EXP_COMPUTE_ERRORS = 3,
    ZES_RAS_ERROR_CATEGORY_EXP_NON_COMPUTE_ERRORS = 4,
    ZES_RAS_ERROR_CATEGORY_EXP_CACHE_ERRORS = 5,
    ZES_RAS_ERROR_CATEGORY_EXP_DISPLAY_ERRORS = 6,
    ZES_RAS_ERROR_CATEGORY_EXP_MEMORY_ERRORS = 7,
    ZES_RAS_ERROR_CATEGORY_EXP_SCALE_ERRORS = 8,
    ZES_RAS_ERROR_CATEGORY_EXP_L3FABRIC_ERRORS = 9,
    ZES_RAS_ERROR_CATEGORY_EXP_PCIE_ERRORS = 10,
    ZES_RAS_ERROR_CATEGORY_EXP_FABRIC_ERRORS = 11,
    ZES_RAS_ERROR_CATEGORY_EXP_SOC_INTERNAL_ERRORS = 12,
    ZES_RAS_ERROR_CATEGORY_EXP_FORCE_UINT32 = 0x7fffffff
} zes_ras_error_category_exp_t;

typedef struct _zes_ras_state_exp_t
{
    zes_ras_error_category_exp_t category;
    uint64_t errorCounter;
} zes_ras_state_exp_t;

typedef enum _zes_power_domain_t
{
    ZES_POWER_DOMAIN_UNKNOWN = 0,
    ZES_POWER_DOMAIN_CARD = 1,
    ZES_POWER_DOMAIN_PACKAGE = 2,
    ZES_POWER_DOMAIN_STACK = 3,
    ZES_POWER_DOMAIN_MEMORY = 4,
    ZES_POWER_DOMAIN_GPU = 5,
    ZES_POWER_DOMAIN_FORCE_UINT32 = 0x7fffffff
} zes_power_domain_t;

typedef struct _zes_power_ext_properties_t
{
    zes_structure_type_t stype;
    void* pNext;
    zes_power_domain_t domain;
    zes_power_limit_ext_desc_t* defaultLimit;
} zes_power_ext_properties_t;

typedef struct _zes_mem_page_offline_state_exp_t
{
    zes_structure_type_t stype;
    const void* pNext;
    uint32_t memoryPageOffline;
    uint32_t maxMemoryPageOffline;
} zes_mem_page_offline_state_exp_t;

ze_result_t zesInit(zes_init_flags_t flags);
ze_result_t zesDriverGet(uint32_t* pCount, zes_driver_handle_t* phDrivers);
ze_result_t zesDeviceGet(zes_driver_handle_t hDriver, uint32_t* pCount, zes_device_handle_t* phDevices);
ze_result_t zesDeviceGetProperties(zes_device_handle_t hDevice, zes_device_properties_t* pProperties);
ze_result_t zesDeviceGetEccState(zes_device_handle_t hDevice, zes_device_ecc_properties_t* pState);
ze_result_t zesDeviceGetHealthStatusExt(zes_device_handle_t hDevice, zes_device_health_status_ext_t* pHealth);
ze_result_t zesDevicePciGetProperties(zes_device_handle_t hDevice, zes_pci_properties_t* pProperties);
ze_result_t zesDevicePciGetState(zes_device_handle_t hDevice, zes_pci_state_t* pState);
ze_result_t zesDevicePciGetStats(zes_device_handle_t hDevice, zes_pci_stats_t* pStats);
ze_result_t zesDeviceEnumMemoryModules(zes_device_handle_t hDevice, uint32_t* pCount, zes_mem_handle_t* phMemory);
ze_result_t zesMemoryGetProperties(zes_mem_handle_t hMemory, zes_mem_properties_t* pProperties);
ze_result_t zesMemoryGetState(zes_mem_handle_t hMemory, zes_mem_state_t* pState);
ze_result_t zesMemoryGetBandwidth(zes_mem_handle_t hMemory, zes_mem_bandwidth_t* pBandwidth);
ze_result_t zesDeviceEnumEngineGroups(zes_device_handle_t hDevice, uint32_t* pCount, zes_engine_handle_t* phEngine);
ze_result_t zesEngineGetProperties(zes_engine_handle_t hEngine, zes_engine_properties_t* pProperties);
ze_result_t zesEngineGetActivity(zes_engine_handle_t hEngine, zes_engine_stats_t* pStats);
ze_result_t zesDeviceEnumPowerDomains(zes_device_handle_t hDevice, uint32_t* pCount, zes_pwr_handle_t* phPower);
ze_result_t zesDeviceGetCardPowerDomain(zes_device_handle_t hDevice, zes_pwr_handle_t* phPower);
ze_result_t zesPowerGetProperties(zes_pwr_handle_t hPower, zes_power_properties_t* pProperties);
ze_result_t zesPowerGetEnergyCounter(zes_pwr_handle_t hPower, zes_power_energy_counter_t* pEnergy);
ze_result_t zesPowerGetLimits(zes_pwr_handle_t hPower, zes_power_sustained_limit_t* pSustained, zes_power_burst_limit_t* pBurst, zes_power_peak_limit_t* pPeak);
ze_result_t zesPowerGetLimitsExt(zes_pwr_handle_t hPower, uint32_t* pCount, zes_power_limit_ext_desc_t* pSustained);
ze_result_t zesDeviceEnumFrequencyDomains(zes_device_handle_t hDevice, uint32_t* pCount, zes_freq_handle_t* phFrequency);
ze_result_t zesFrequencyGetProperties(zes_freq_handle_t hFrequency, zes_freq_properties_t* pProperties);
ze_result_t zesFrequencyGetState(zes_freq_handle_t hFrequency, zes_freq_state_t* pState);
ze_result_t zesDeviceEnumTemperatureSensors(zes_device_handle_t hDevice, uint32_t* pCount, zes_temp_handle_t* phTemperature);
ze_result_t zesTemperatureGetProperties(zes_temp_handle_t hTemperature, zes_temp_properties_t* pProperties);
ze_result_t zesTemperatureGetState(zes_temp_handle_t hTemperature, double* pTemperature);
ze_result_t zesDeviceEnumFans(zes_device_handle_t hDevice, uint32_t* pCount, zes_fan_handle_t* phFan);
ze_result_t zesFanGetState(zes_fan_handle_t hFan, zes_fan_speed_units_t units, int32_t* pSpeed);
ze_result_t zesDeviceEnumFabricPorts(zes_device_handle_t hDevice, uint32_t* pCount, zes_fabric_port_handle_t* phPort);
ze_result_t zesFabricPortGetThroughput(zes_fabric_port_handle_t hPort, zes_fabric_port_throughput_t* pThroughput);
ze_result_t zesDeviceEnumRasErrorSets(zes_device_handle_t hDevice, uint32_t* pCount, zes_ras_handle_t* phRas);
ze_result_t zesRasGetProperties(zes_ras_handle_t hRas, zes_ras_properties_t* pProperties);
ze_result_t zesRasGetState(zes_ras_handle_t hRas, ze_bool_t clear, zes_ras_state_t* pState);
ze_result_t zesRasGetStateExp(zes_ras_handle_t hRas, uint32_t* pCount, zes_ras_state_exp_t* pState);
}  // extern "C"
