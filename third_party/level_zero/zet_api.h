// MIT License. Copyright (C) 2019-2025 Intel Corporation.
// Declaration subset of oneapi-src/level-zero zet_api.h v1.19-r1.19.12.
// For dynamic symbol types only. No runtime or SDK linkage.
#pragma once
#include "ze_api.h"

extern "C" {

typedef ze_device_handle_t zet_device_handle_t;
typedef ze_context_handle_t zet_context_handle_t;
typedef struct _zet_metric_group_handle_t *zet_metric_group_handle_t;
typedef struct _zet_metric_handle_t *zet_metric_handle_t;
typedef struct _zet_metric_streamer_handle_t *zet_metric_streamer_handle_t;

typedef enum _zet_structure_type_t
{
    ZET_STRUCTURE_TYPE_METRIC_GROUP_PROPERTIES = 0x1,
    ZET_STRUCTURE_TYPE_METRIC_PROPERTIES = 0x2,
    ZET_STRUCTURE_TYPE_METRIC_STREAMER_DESC = 0x3,
    ZET_STRUCTURE_TYPE_FORCE_UINT32 = 0x7fffffff
} zet_structure_type_t;

#define ZET_MAX_METRIC_GROUP_NAME 256
#define ZET_MAX_METRIC_GROUP_DESCRIPTION 256
#define ZET_MAX_METRIC_NAME 256
#define ZET_MAX_METRIC_DESCRIPTION 256
#define ZET_MAX_METRIC_COMPONENT 256
#define ZET_MAX_METRIC_RESULT_UNITS 256

typedef uint32_t zet_metric_group_sampling_type_flags_t;
enum { ZET_METRIC_GROUP_SAMPLING_TYPE_FLAG_TIME_BASED = 2 };

typedef enum _zet_value_type_t
{
    ZET_VALUE_TYPE_UINT32 = 0,
    ZET_VALUE_TYPE_UINT64 = 1,
    ZET_VALUE_TYPE_FLOAT32 = 2,
    ZET_VALUE_TYPE_FLOAT64 = 3,
    ZET_VALUE_TYPE_BOOL8 = 4,
    ZET_VALUE_TYPE_STRING = 5,
    ZET_VALUE_TYPE_UINT8 = 6,
    ZET_VALUE_TYPE_UINT16 = 7,
    ZET_VALUE_TYPE_FORCE_UINT32 = 0x7fffffff
} zet_value_type_t;

typedef union _zet_value_t
{
    uint32_t ui32;
    uint64_t ui64;
    float fp32;
    double fp64;
    ze_bool_t b8;
} zet_value_t;

typedef struct _zet_typed_value_t
{
    zet_value_type_t type;
    zet_value_t value;
} zet_typed_value_t;

typedef struct _zet_metric_group_properties_t
{
    zet_structure_type_t stype;
    void* pNext;
    char name[ZET_MAX_METRIC_GROUP_NAME];
    char description[ZET_MAX_METRIC_GROUP_DESCRIPTION];
    zet_metric_group_sampling_type_flags_t samplingType;
    uint32_t domain;
    uint32_t metricCount;
} zet_metric_group_properties_t;

typedef enum _zet_metric_type_t
{
    ZET_METRIC_TYPE_DURATION = 0,
    ZET_METRIC_TYPE_EVENT = 1,
    ZET_METRIC_TYPE_EVENT_WITH_RANGE = 2,
    ZET_METRIC_TYPE_THROUGHPUT = 3,
    ZET_METRIC_TYPE_TIMESTAMP = 4,
    ZET_METRIC_TYPE_FLAG = 5,
    ZET_METRIC_TYPE_RATIO = 6,
    ZET_METRIC_TYPE_RAW = 7,
    ZET_METRIC_TYPE_FORCE_UINT32 = 0x7fffffff
} zet_metric_type_t;

typedef enum _zet_metric_group_calculation_type_t
{
    ZET_METRIC_GROUP_CALCULATION_TYPE_METRIC_VALUES = 0,
    ZET_METRIC_GROUP_CALCULATION_TYPE_MAX_METRIC_VALUES = 1,
    ZET_METRIC_GROUP_CALCULATION_TYPE_FORCE_UINT32 = 0x7fffffff
} zet_metric_group_calculation_type_t;

typedef struct _zet_metric_properties_t
{
    zet_structure_type_t stype;
    void* pNext;
    char name[ZET_MAX_METRIC_NAME];
    char description[ZET_MAX_METRIC_DESCRIPTION];
    char component[ZET_MAX_METRIC_COMPONENT];
    uint32_t tierNumber;
    zet_metric_type_t metricType;
    zet_value_type_t resultType;
    char resultUnits[ZET_MAX_METRIC_RESULT_UNITS];
} zet_metric_properties_t;

typedef struct _zet_metric_streamer_desc_t
{
    zet_structure_type_t stype;
    const void* pNext;
    uint32_t notifyEveryNReports;
    uint32_t samplingPeriod;
} zet_metric_streamer_desc_t;

ze_result_t zetMetricGroupGet(
    zet_device_handle_t hDevice,
    uint32_t* pCount,
    zet_metric_group_handle_t* phMetricGroups);
ze_result_t zetMetricGroupGetProperties(
    zet_metric_group_handle_t hMetricGroup,
    zet_metric_group_properties_t* pProperties);
ze_result_t zetMetricGet(
    zet_metric_group_handle_t hMetricGroup,
    uint32_t* pCount,
    zet_metric_handle_t* phMetrics);
ze_result_t zetMetricGetProperties(
    zet_metric_handle_t hMetric,
    zet_metric_properties_t* pProperties);
ze_result_t zetContextActivateMetricGroups(
    zet_context_handle_t hContext,
    zet_device_handle_t hDevice,
    uint32_t count,
    zet_metric_group_handle_t* phMetricGroups);
ze_result_t zetMetricStreamerOpen(
    zet_context_handle_t hContext,
    zet_device_handle_t hDevice,
    zet_metric_group_handle_t hMetricGroup,
    zet_metric_streamer_desc_t* desc,
    ze_event_handle_t hNotificationEvent,
    zet_metric_streamer_handle_t* phMetricStreamer);
ze_result_t zetMetricStreamerReadData(
    zet_metric_streamer_handle_t hMetricStreamer,
    uint32_t maxReportCount,
    size_t* pRawDataSize,
    uint8_t* pRawData);
ze_result_t zetMetricGroupCalculateMetricValues(
    zet_metric_group_handle_t hMetricGroup,
    zet_metric_group_calculation_type_t type,
    size_t rawDataSize,
    const uint8_t* pRawData,
    uint32_t* pMetricValueCount,
    zet_typed_value_t* pMetricValues);
ze_result_t zetMetricStreamerClose(
    zet_metric_streamer_handle_t hMetricStreamer);

}  // extern "C"
