/*
 * Copyright (c) 2025-2026 Huawei Technologies Co., Ltd.
 *
 * HLC is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 */

#include <unistd.h>
#include <stdbool.h>
#include "ip_utils.h"
#include "hlc_config.h"

HlcConfig* g_hlcConfig = NULL;

#define MAX_MULTICAST_IP_RANGE_SIZE 255

static RETURN_CODE CheckNumaNum(const char *key, const void *value, const int minValue, const int maxValue)
{
    UNREFERENCE_PARAM(minValue);
    UNREFERENCE_PARAM(maxValue);
    int number = *(const int*)value;
    int configuredNodes = numa_num_configured_nodes();
    if (number > configuredNodes) {
        HLC_LOG_ERROR("Config item %s error, values range from -1 to %d", key, configuredNodes);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE ValidateNumberRange(const char *key, const void *value, const int minValue, const int maxValue)
{
    int number = *(const int*)value;
    if (minValue > maxValue || number < minValue || number > maxValue) {
        HLC_LOG_ERROR("Config item %s error, values range from %d to %d", key, minValue, maxValue);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE ValidatePortRangeArray(const char *key, const void *value, const int minValue, const int maxValue)
{
    UNREFERENCE_PARAM(minValue);
    UNREFERENCE_PARAM(maxValue);
    const ArrayConfig *arrayConfig = (const ArrayConfig *)value;
    if (arrayConfig->arrayList.portArray == NULL) {
        HLC_LOG_ERROR("HLC config item %s is NULL", key);
        return HLC_ERR;
    }
    for (uint32_t i = 0; i < arrayConfig->arraySize; i++) {
        uint32_t minPort = arrayConfig->arrayList.portArray[i].minPort;
        uint32_t maxPort = arrayConfig->arrayList.portArray[i].maxPort;
        if (minPort > maxPort) {
            HLC_LOG_ERROR("HLC config item %s error, minPort > maxPort at index %u", key, i);
            return HLC_ERR;
        }
        if (minPort < MIN_PORT || maxPort > MAX_PORT) {
            HLC_LOG_ERROR("HLC config item %s error, port range [%u, %u] out of bounds [%u, %u]",
                key, minPort, maxPort, MIN_PORT, MAX_PORT);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

static RETURN_CODE ValidateLogLevel(const char *key, const void *value, const int minValue, const int maxValue)
{
    UNREFERENCE_PARAM(minValue);
    UNREFERENCE_PARAM(maxValue);
    int logLevel = *(const int*)value;
    if (logLevel < HLC_LOG_INFO_LEVEL || logLevel > HLC_LOG_NONE_LEVEL) {
        HLC_LOG_ERROR("Config item %s error, check log level %d to %d", key, HLC_LOG_INFO_LEVEL, HLC_LOG_NONE_LEVEL);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE ValidateIpMask(const char *key, const void *value, const int minValue, const int maxValue)
{
    UNREFERENCE_PARAM(minValue);
    UNREFERENCE_PARAM(maxValue);
    const char *ip = (const char*)value;
    if (IsIpv4Str(ip) != HLC_OK) {
        HLC_LOG_ERROR("HLC config item %s validate error, checkout ip format", key);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE ValidateMulticastIp(const char *key, const void *value, const int minValue, const int maxValue)
{
    UNREFERENCE_PARAM(minValue);
    UNREFERENCE_PARAM(maxValue);
    const char *ip = (const char*)value;
    if (!IsMulticastAddrStr(ip)) {
        HLC_LOG_ERROR("HLC config item %s validate error, check whether it matches multicast's format ", key);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE ValidateShmType(const char *key, const void *value, const int minValue, const int maxValue)
{
    UNREFERENCE_PARAM(minValue);
    UNREFERENCE_PARAM(maxValue);
    const int shmType = *(const int*)value;
    // RackMem(UB) 后端已废弃: 配置为 0 时告警, 由 ShmMgrInit 显式报错拒绝启动
    if (shmType == SHM_TYPE_UB) {
        HLC_LOG_WARN("HLC config item %s=%d: RackMem/UB backend is deprecated and removed, "
            "please use 1 (IPC) or 2 (UBS).", key, shmType);
    } else if (shmType != SHM_TYPE_IPC && shmType != SHM_TYPE_UBS) {
        HLC_LOG_WARN("HLC config item %s validate error, default %d", key, SHM_TYPE_IPC);
        g_hlcConfig->shmType = SHM_TYPE_IPC;
    }
    return HLC_OK;
}

static RETURN_CODE FillIpAddr(IpAddr *ipaddr)
{
    if (ipaddr == NULL) {
        HLC_LOG_ERROR("Input ptr is NULL.");
        return HLC_ERR;
    }

    if (inet_pton(AF_INET, ipaddr->ip, &ipaddr->addr) != 1) {
        HLC_LOG_ERROR("Convert ip str to sockaddr failed.");
        return HLC_ERR;
    }

    return HLC_OK;
}

static RETURN_CODE CheckArrayItem(ConfigItem *item, cJSON *jsonValue)
{
    int arraySize = cJSON_GetArraySize(jsonValue);
    if (arraySize <= 0) {
        HLC_LOG_INFO("Empty array for config item=%s", item->key);
        return HLC_OK;
    }

    ArrayConfig *arrayConfig = (ArrayConfig *)item->configValue;
    uint32_t *intArray = (uint32_t*)malloc((size_t)arraySize * sizeof(uint32_t));
    if (intArray == NULL) {
        HLC_LOG_ERROR("Memory allocation failed for config item=%s", item->key);
        return HLC_ERR;
    }

    for (int i = 0; i < arraySize; i++) {
        cJSON *arrayItem = cJSON_GetArrayItem(jsonValue, i);
        if (arrayItem == NULL || arrayItem->type != cJSON_Number) {
            HLC_LOG_ERROR("Failed to get array item for config item=%s", item->key);
            FREE_PTR(intArray);
            return HLC_ERR;
        }

        intArray[i] = (uint32_t)arrayItem->valueint;
        int minValue = item->minValue;
        int maxValue = item->maxValue;
        if (minValue == UNDEFINE_NUM && maxValue == UNDEFINE_NUM) {
            continue;
        }
        if (minValue > maxValue || intArray[i] < (uint32_t)minValue || intArray[i] > (uint32_t)maxValue) {
            HLC_LOG_ERROR("Config %s error, values range from %d to %d", item->key, minValue, maxValue);
            FREE_PTR(intArray);
            return HLC_ERR;
        }
    }
    arrayConfig->arraySize = (uint32_t)arraySize;
    arrayConfig->arrayList.intArray = intArray;
    return HLC_OK;
}

static RETURN_CODE CheckStringArrayItem(ConfigItem *item, cJSON *jsonValue)
{
    int arraySize = cJSON_GetArraySize(jsonValue);
    if (arraySize <= 0) {
        HLC_LOG_INFO("Empty array for config item=%s", item->key);
        return HLC_OK;
    }

    ArrayConfig *ipList = (ArrayConfig *)item->configValue;
    ipList->arraySize = (uint32_t)arraySize;
    ipList->arrayList.ipArray = (IpAddr*)malloc((size_t)arraySize * sizeof(IpAddr));
    if (ipList->arrayList.ipArray == NULL) {
        HLC_LOG_ERROR("Memory allocation failed for config item=%s", item->key);
        return HLC_ERR;
    }

    for (int i = 0; i < arraySize; i++) {
        cJSON *arrayItem = cJSON_GetArrayItem(jsonValue, i);
        if (arrayItem == NULL || arrayItem->type != cJSON_String) {
            HLC_LOG_ERROR("Failed to get array item for config item=%s", item->key);
            FREE_PTR(ipList->arrayList.ipArray);
            return HLC_ERR;
        }

        if ((arrayItem->valuestring != NULL) &&
            (strncpy_s(ipList->arrayList.ipArray[i].ip, item->maxSize,
                arrayItem->valuestring, item->maxSize - 1) != 0)) {
            HLC_LOG_ERROR("HLC config item copy error=%s", item->key);
            FREE_PTR(ipList->arrayList.ipArray);
            return HLC_ERR;
        }

        if (FillIpAddr(&ipList->arrayList.ipArray[i]) != HLC_OK) {
            HLC_LOG_ERROR("Fill IpAddr failed at idx=%d.", i);
            FREE_PTR(ipList->arrayList.ipArray);
            return HLC_ERR;
        }
    }

    return HLC_OK;
}

static RETURN_CODE CheckGridItem(ConfigItem *item, cJSON *jsonValue)
{
    int arraySize = cJSON_GetArraySize(jsonValue);
    if (arraySize <= 0) {
        HLC_LOG_INFO("Empty array for config item=%s", item->key);
        return HLC_OK;
    }
 
    ArrayConfig *arrayConfig = (ArrayConfig *)item->configValue;
    arrayConfig->arrayList.portArray = (PortRange *)calloc((size_t)arraySize, sizeof(PortRange));
    if (arrayConfig->arrayList.portArray == NULL) {
        HLC_LOG_ERROR("Memory allocation failed for config item=%s", item->key);
        return HLC_ERR;
    }
 
    for (int i = 0; i < arraySize; i++) {
        cJSON *arrayItem = cJSON_GetArrayItem(jsonValue, i);
        if (arrayItem == NULL || arrayItem->type != cJSON_Array) {
            HLC_LOG_ERROR("Failed to get array item for config item=%s", item->key);
            FREE_PTR(arrayConfig->arrayList.portArray);
            return HLC_ERR;
        }
        
        int subArraySize = cJSON_GetArraySize(arrayItem);
        if (subArraySize != 1 && subArraySize != 2) { // subArraySize <= 2
            HLC_LOG_ERROR("Sub array size must be 1 or 2 for config item=%s", item->key);
            FREE_PTR(arrayConfig->arrayList.portArray);
            return HLC_ERR;
        }
        
        cJSON *firstItem = cJSON_GetArrayItem(arrayItem, 0);
        if (firstItem == NULL || firstItem->type != cJSON_Number) {
            HLC_LOG_ERROR("Invalid sub array items for config item=%s", item->key);
            FREE_PTR(arrayConfig->arrayList.portArray);
            return HLC_ERR;
        }
        
        arrayConfig->arrayList.portArray[i].minPort = (uint32_t)firstItem->valueint;
        if (subArraySize == 2) { // subArraySize <= 2
            cJSON *secondItem = cJSON_GetArrayItem(arrayItem, 1);
            if (secondItem == NULL || secondItem->type != cJSON_Number) {
                HLC_LOG_ERROR("Invalid sub array items for config item=%s", item->key);
                FREE_PTR(arrayConfig->arrayList.portArray);
                return HLC_ERR;
            }
            arrayConfig->arrayList.portArray[i].maxPort = (uint32_t)secondItem->valueint;
        } else {
            arrayConfig->arrayList.portArray[i].maxPort = arrayConfig->arrayList.portArray[i].minPort;
        }
    }
    arrayConfig->arraySize = (uint32_t)arraySize;
    return HLC_OK;
}
 
static RETURN_CODE CheckIntGridType(ConfigItem *item, cJSON *jsonValue)
{
    if (jsonValue->type != cJSON_Array) {
        HLC_LOG_ERROR("HLC config item error=%s", item->key);
        return HLC_ERR;
    }
    if (CheckGridItem(item, jsonValue) != HLC_OK) {
        HLC_LOG_ERROR("HLC config item=%s grid check error", item->key);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE CheckUint32Type(ConfigItem *item, cJSON *jsonValue)
{
    // valueint 为 int，超出 INT_MAX 的输入在 cJSON 解析阶段已被钳位为 INT_MAX，
    // 用它做范围判断会把超大值当成合法值静默接受。改用 valuedouble（UINT32_MAX 可精确表示）。
    if (jsonValue->type != cJSON_Number ||
        jsonValue->valuedouble < 0 || jsonValue->valuedouble > (double)UINT32_MAX) {
        HLC_LOG_ERROR("HLC config item error=%s", item->key);
        return HLC_ERR;
    }
    *(uint32_t*)item->configValue = (uint32_t)jsonValue->valuedouble;
    return HLC_OK;
}

static RETURN_CODE CheckIntType(ConfigItem *item, cJSON *jsonValue)
{
    if (jsonValue->type != cJSON_Number) {
        HLC_LOG_ERROR("HLC config item error=%s", item->key);
        return HLC_ERR;
    }
    *(int*)item->configValue = jsonValue->valueint;
    return HLC_OK;
}

static RETURN_CODE CheckPortRangeType(ConfigItem *item, cJSON *jsonValue)
{
    if (jsonValue->type != cJSON_Array) {
        HLC_LOG_ERROR("HLC config item %s must be an array", item->key);
        return HLC_ERR;
    }
    
    int arraySize = cJSON_GetArraySize(jsonValue);
    if (arraySize != 1 && arraySize != 2) { // arraySize <= 2
        HLC_LOG_ERROR("HLC config item %s must have 1 or 2 elements", item->key);
        return HLC_ERR;
    }
    
    cJSON *firstItem = cJSON_GetArrayItem(jsonValue, 0);
    if (firstItem == NULL || firstItem->type != cJSON_Number) {
        HLC_LOG_ERROR("HLC config item %s elements must be numbers", item->key);
        return HLC_ERR;
    }
    
    PortRange *portRange = (PortRange *)item->configValue;
    portRange->minPort = (uint32_t)firstItem->valueint;
    
    if (arraySize == 2) { // arraySize <= 2
        cJSON *secondItem = cJSON_GetArrayItem(jsonValue, 1);
        if (secondItem == NULL || secondItem->type != cJSON_Number) {
            HLC_LOG_ERROR("HLC config item %s elements must be numbers", item->key);
            return HLC_ERR;
        }
        portRange->maxPort = (uint32_t)secondItem->valueint;
    } else {
        portRange->maxPort = portRange->minPort;
    }
    
    return HLC_OK;
}

static RETURN_CODE CheckStringType(ConfigItem *item, cJSON *jsonValue)
{
    if (jsonValue->type != cJSON_String) {
        HLC_LOG_ERROR("HLC config item error=%s", item->key);
        return HLC_ERR;
    }
    if (strncpy_s((char*)item->configValue, item->maxSize, jsonValue->valuestring, item->maxSize - 1) != 0) {
        HLC_LOG_ERROR("HLC config item copy error=%s", item->key);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE CheckIntArrayType(ConfigItem *item, cJSON *jsonValue)
{
    if (jsonValue->type != cJSON_Array) {
        HLC_LOG_ERROR("HLC config item error=%s", item->key);
        return HLC_ERR;
    }
    if (CheckArrayItem(item, jsonValue) != HLC_OK) {
        HLC_LOG_ERROR("HLC config item=%s array check error", item->key);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE CheckStringArrayType(ConfigItem *item, cJSON *jsonValue)
{
    if (jsonValue->type != cJSON_Array) {
        HLC_LOG_ERROR("HLC config item error=%s", item->key);
        return HLC_ERR;
    }
    if (CheckStringArrayItem(item, jsonValue) != HLC_OK) {
        HLC_LOG_ERROR("HLC config item=%s array check error", item->key);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE CheckConfigType(ConfigItem *item, cJSON *jsonValue)
{
    switch (item->type) {
        case HLC_CONFIG_TYPE_UINT32:
            return CheckUint32Type(item, jsonValue);
        case HLC_CONFIG_TYPE_INT:
            return CheckIntType(item, jsonValue);
        case HLC_CONFIG_TYPE_STRING:
            return CheckStringType(item, jsonValue);
        case HLC_CONFIG_TYPE_INT_ARRAY:
            return CheckIntArrayType(item, jsonValue);
        case HLC_CONFIG_TYPE_STRING_ARRAY:
            return CheckStringArrayType(item, jsonValue);
        case HLC_CONFIG_TYPE_INT_GRID:
            return CheckIntGridType(item, jsonValue);
        case HLC_CONFIG_TYPE_PORT_RANGE:
            return CheckPortRangeType(item, jsonValue);
        default: {
            HLC_LOG_ERROR("Unknown type for %s", item->key);
            return HLC_ERR;
        }
    }
}

STATIC RETURN_CODE ProcessConfigItem(ConfigItem *item, cJSON **json)
{
    cJSON *parent = cJSON_GetObjectItem(*json, item->parentKey);
    if (!parent) {
        HLC_LOG_ERROR("HLC config parent object not found=%s", item->parentKey);
        return HLC_ERR;
    }
    cJSON *jsonValue = cJSON_GetObjectItem(parent, item->key);
    if (!jsonValue) {
        HLC_LOG_ERROR("HLC config item not found=%s", item->key);
        return HLC_ERR;
    }

    if (CheckConfigType(item, jsonValue) != HLC_OK) {
        HLC_LOG_ERROR("HLC config json type error=%s", item->key);
        return HLC_ERR;
    }

    if (item->validator && item->validator(item->key, item->configValue, item->minValue, item->maxValue) != HLC_OK) {
        return HLC_ERR;
    }

    return HLC_OK;
}

static RETURN_CODE PortRelatedCheck(void)
{
    if (g_hlcConfig->reusePorts.arraySize == 0) {
        return HLC_OK;
    }

    for (uint32_t i = 0; i < g_hlcConfig->reusePorts.arraySize; i++) {
        uint32_t port = g_hlcConfig->reusePorts.arrayList.intArray[i];
        if (!IsPortInRange((uint16_t)port, g_hlcConfig->udpPortBitmap)) {
            HLC_LOG_ERROR("ReusePorts[%u]=%u is not in UDP intercept range", i, port);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

static RETURN_CODE HlcConfigRelatedCheck(void)
{
    // 0.convert ip str to in_addr
    IpAddr *ipaddrs[IPADDR_NEED_TO_FILL] = {&g_hlcConfig->minRemoteIp, &g_hlcConfig->maxRemoteIp,
        &g_hlcConfig->minMulticastIp, &g_hlcConfig->maxMulticastIp};
    for (int i = 0; i < IPADDR_NEED_TO_FILL; i++) {
        if (FillIpAddr(ipaddrs[i]) != HLC_OK) {
            HLC_LOG_ERROR("Fill IpAddr failed at idx=%d.", i);
            return HLC_ERR;
        }
    }

    int cmpRes;
    // 1. check udp address min <= max
    if (Ipv4AddrStrComparator(g_hlcConfig->minRemoteIp.ip, g_hlcConfig->maxRemoteIp.ip, &cmpRes) != HLC_OK ||
        cmpRes > 0) {
        HLC_LOG_ERROR("Config min_remote_ip '%s' need to be less than max_remote_ip '%s'.",
            g_hlcConfig->minRemoteIp.ip, g_hlcConfig->maxRemoteIp.ip);
        return HLC_ERR;
    }
    // 2. check udp multicast address min <=max
    if (Ipv4AddrStrComparator(g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip, &cmpRes) != HLC_OK ||
        cmpRes > 0) {
        HLC_LOG_ERROR("Config min_remote_multicast_ip '%s' need to be less than max_remote_multicast_ip '%s'.",
            g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip);
        return HLC_ERR;
    }

    // 3. cache ip range size
    g_hlcConfig->udpRemoteIpRangeSize = Ipv4AddrStrRangeSize(g_hlcConfig->minRemoteIp.ip,
        g_hlcConfig->maxRemoteIp.ip);
    g_hlcConfig->udpMulticastIpRangeSize = Ipv4AddrStrRangeSize(g_hlcConfig->minMulticastIp.ip,
        g_hlcConfig->maxMulticastIp.ip);
    if (g_hlcConfig->udpRemoteIpRangeSize < 0 || g_hlcConfig->udpMulticastIpRangeSize < 0) {
        HLC_LOG_ERROR("Udp remote ip range size or multicast ip range size is less then 0.");
        return HLC_ERR;
    }
    // 3.1 multicast ip range must not exceed 255 addresses
    if (g_hlcConfig->udpMulticastIpRangeSize > MAX_MULTICAST_IP_RANGE_SIZE) {
        HLC_LOG_ERROR("Config multicast ip range size %zd exceeds max %d, min_remote_multicast_ip='%s', "
            "max_remote_multicast_ip='%s'.",
            g_hlcConfig->udpMulticastIpRangeSize, MAX_MULTICAST_IP_RANGE_SIZE,
            g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip);
        return HLC_ERR;
    }

    // 4. check ip in range of udp
    if ((Ipv4AddrStrComparator(g_hlcConfig->ip, g_hlcConfig->maxRemoteIp.ip, &cmpRes) != HLC_OK || cmpRes > 0) ||
        (Ipv4AddrStrComparator(g_hlcConfig->ip, g_hlcConfig->minRemoteIp.ip, &cmpRes) != HLC_OK || cmpRes < 0)) {
        HLC_LOG_ERROR("Config ip '%s' need to be in range of min_remote_ip '%s' and max_remote_ip '%s'.",
            g_hlcConfig->ip, g_hlcConfig->minRemoteIp.ip, g_hlcConfig->maxRemoteIp.ip);
        return HLC_ERR;
    }

    if (PortRelatedCheck() != HLC_OK) {
        return HLC_ERR;
    }

    return HLC_OK;
}

static void ParseDumpCpuCores(cJSON *dumpObj)
{
    cJSON *item = cJSON_GetObjectItem(dumpObj, "dump_cpu_cores");
    if (item == NULL) {
        return;
    }
    if (item->type != cJSON_Array) {
        HLC_LOG_ERROR("HLC dump config item error: dump_cpu_cores must be an array, dump stays disabled.");
        g_hlcConfig->dumpConfigValid = 0;
        return;
    }
    int coreCnt = cJSON_GetArraySize(item);
    if (coreCnt <= 0) {
        return;
    }
    uint32_t *coreArray = (uint32_t *)malloc((size_t)coreCnt * sizeof(uint32_t));
    if (coreArray == NULL) {
        HLC_LOG_ERROR("HLC dump config item error: malloc dump_cpu_cores failed, dump stays disabled.");
        g_hlcConfig->dumpConfigValid = 0;
        return;
    }
    for (int i = 0; i < coreCnt; i++) {
        cJSON *coreItem = cJSON_GetArrayItem(item, i);
        if (coreItem == NULL || coreItem->type != cJSON_Number ||
            coreItem->valueint < 0 || coreItem->valueint > CPU_CORE_MAX) {
            HLC_LOG_ERROR("HLC dump config item error: invalid cpu core at idx=%d, "
                "dump stays disabled.", i);
            FREE_PTR(coreArray);
            g_hlcConfig->dumpConfigValid = 0;
            return;
        }
        coreArray[i] = (uint32_t)coreItem->valueint;
    }
    g_hlcConfig->dumpCpuCores.arraySize = (uint32_t)coreCnt;
    g_hlcConfig->dumpCpuCores.arrayList.intArray = coreArray;
}

static void ParseDumpMaxFileBytes(cJSON *dumpObj)
{
    cJSON *item = cJSON_GetObjectItem(dumpObj, "dump_max_file_bytes");
    if (item != NULL) {
        if (item->type != cJSON_Number || item->valueint < DUMP_MAX_FILE_MIN_BYTES) {
            HLC_LOG_ERROR("HLC dump config item error: dump_max_file_bytes must be >= %d, dump stays disabled.",
                DUMP_MAX_FILE_MIN_BYTES);
            g_hlcConfig->dumpConfigValid = 0;
        } else {
            g_hlcConfig->dumpMaxFileBytes = (uint32_t)item->valueint;
        }
    }
}

/* dump_path：缺省 DUMP_PATH_DEFAULT，须为非空且不超长的字符串 */
static void ParseDumpPath(cJSON *dumpObj)
{
    cJSON *item = cJSON_GetObjectItem(dumpObj, "dump_path");
    if (item == NULL) {
        return;
    }
    if (item->type != cJSON_String || item->valuestring == NULL || item->valuestring[0] == '\0' ||
        strlen(item->valuestring) >= MAX_FILE_PATH_LEN) {
        HLC_LOG_ERROR("HLC dump config item error: dump_path must be a non-empty string shorter than %d, "
            "dump stays disabled.", MAX_FILE_PATH_LEN);
        g_hlcConfig->dumpConfigValid = 0;
        return;
    }
    if (strcpy_s(g_hlcConfig->dumpPath, MAX_FILE_PATH_LEN, item->valuestring) != 0) {
        HLC_LOG_ERROR("HLC dump config item copy error: dump_path, dump stays disabled.");
        g_hlcConfig->dumpConfigValid = 0;
    }
}

/* dump_enable：缺省 0，仅允许 0 或 1 */
static void ParseDumpEnable(cJSON *dumpObj)
{
    cJSON *item = cJSON_GetObjectItem(dumpObj, "dump_enable");
    if (item == NULL) {
        return;
    }
    if (item->type != cJSON_Number || (item->valueint != 0 && item->valueint != 1)) {
        HLC_LOG_ERROR("HLC dump config item error: dump_enable must be 0 or 1, dump stays disabled.");
        g_hlcConfig->dumpConfigValid = 0;
        return;
    }
    g_hlcConfig->dumpEnable = (uint32_t)item->valueint;
}

/* dump_flush_interval_us：缺省 1000，必须 >0 且换算不溢出 */
static void ParseDumpFlushInterval(cJSON *dumpObj)
{
    cJSON *item = cJSON_GetObjectItem(dumpObj, "dump_flush_interval_us");
    if (item == NULL) {
        return;
    }
    if (item->type != cJSON_Number || item->valueint <= 0 ||
        (uint64_t)item->valueint * USEC_TO_NSEC > (uint64_t)INT32_MAX) {
        HLC_LOG_ERROR("HLC dump config item error: dump_flush_interval_us must be positive "
            "and not overflow, dump stays disabled.");
        g_hlcConfig->dumpConfigValid = 0;
        return;
    }
    g_hlcConfig->dumpFlushIntervalUs = (uint32_t)item->valueint;
}

/* 解析 dump 诊断配置段（可选）：诊断配置缺失采用默认值；格式/数值非法或使用旧配置项时
 * 告警并置 dumpConfigValid=0（保持诊断关闭），但绝不升级为整体业务配置失败（hlc_dump_design V1.1）。 */
static RETURN_CODE ParseDumpConfig(cJSON **json)
{
    // 1. 默认值（缺失项采用默认值）
    g_hlcConfig->dumpEnable = 0;
    (void)strcpy_s(g_hlcConfig->dumpPath, MAX_FILE_PATH_LEN, DUMP_PATH_DEFAULT);
    g_hlcConfig->dumpFlushIntervalUs = DUMP_FLUSH_INTERVAL_DEFAULT_US;
    g_hlcConfig->dumpMaxFileBytes = DUMP_MAX_FILE_BYTES_DEFAULT;
    g_hlcConfig->dumpCpuCores.arraySize = 0;
    g_hlcConfig->dumpCpuCores.arrayList.intArray = NULL;
    g_hlcConfig->dumpConfigValid = 1;

    cJSON *dumpObj = cJSON_GetObjectItem(*json, "dump");
    if (dumpObj == NULL) {
        return HLC_OK; // 整段缺失：全部采用默认值（正常关闭）
    }
    if (dumpObj->type != cJSON_Object) {
        HLC_LOG_ERROR("HLC dump config item error: dump must be an object, dump stays disabled.");
        g_hlcConfig->dumpConfigValid = 0;
        return HLC_OK;
    }

    // 2. 旧配置检测：dump_ring_size_bytes 与 dump_max_pkt_len 已失效（R07），出现即判无效
    if (cJSON_GetObjectItem(dumpObj, "dump_ring_size_bytes") != NULL ||
        cJSON_GetObjectItem(dumpObj, "dump_max_pkt_len") != NULL) {
        HLC_LOG_ERROR("HLC dump config item error: dump_ring_size_bytes/dump_max_pkt_len are obsolete, "
            "use DUMP_BUFFER_SIZE_BYTES instead; dump stays disabled.");
        g_hlcConfig->dumpConfigValid = 0;
        return HLC_OK;
    }

    // 3. dump_path：缺省 DUMP_PATH_DEFAULT，须为非空且不超长的字符串
    ParseDumpPath(dumpObj);

    // 4. dump_enable：缺省 0，仅允许 0 或 1
    ParseDumpEnable(dumpObj);

    // 5. dump_flush_interval_us：缺省 1000，必须 >0 且换算不溢出
    ParseDumpFlushInterval(dumpObj);

    // 6. dump_max_file_bytes：缺省 1GiB，须不小于 1MiB 且不溢出
    ParseDumpMaxFileBytes(dumpObj);

    // 7. dump_cpu_cores：缺省空（不绑核）；非空时每项须为有效 CPU 编号
    ParseDumpCpuCores(dumpObj);
    return HLC_OK;
}

static RETURN_CODE LoadNicType(void)
{
    g_hlcConfig->nicType = NIC_TYPE_DEFAULT;
    char *nicTypeStr = getenv("HLC_NIC_TYPE");
    if (nicTypeStr == NULL || strlen(nicTypeStr) == 0 || strcasecmp(nicTypeStr, "default") == 0) {
        g_hlcConfig->nicType = NIC_TYPE_DEFAULT;
    } else if (strcasecmp(nicTypeStr, "yusur") == 0) {
        g_hlcConfig->nicType = NIC_TYPE_YUS;
    } else {
        HLC_LOG_ERROR("Unknown nic type: %s.", nicTypeStr);
        return HLC_ERR;
    }

    return HLC_OK;
}

static RETURN_CODE LoadYusPath(void)
{
    if (g_hlcConfig->nicType != NIC_TYPE_YUS) {
        return HLC_OK;
    }

    char *yusPath = getenv("HLC_LOAD_YUS_PATH");
    int res = 0;
    if (yusPath != NULL && strlen(yusPath) < MAX_FILE_PATH_LEN) {
        res = strcpy_s(g_hlcConfig->yusLibPath, MAX_FILE_PATH_LEN, yusPath);
    } else {
        res = sprintf_s(g_hlcConfig->yusLibPath, MAX_FILE_PATH_LEN, "%s", "/usr/lib/libinstanta.so");
    }

    if (res < 0) {
        HLC_LOG_ERROR("Set libinstanta.so path failed, res=%d, errno=%d.", res, errno);
        return HLC_ERR;
    }

    HLC_LOG_INFO("Yus path is %s.", g_hlcConfig->yusLibPath);

    if (access(g_hlcConfig->yusLibPath, F_OK) != 0) {
        HLC_LOG_ERROR("Yus path is invalid.");
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE HlcLoadConfigFromEnv(void)
{
    // 加载可选参数
    if (LoadNicType() != HLC_OK) {
        HLC_LOG_ERROR("Load hlc nic type failed.");
        return HLC_ERR;
    }
    HLC_LOG_INFO("Hlc Nic type is %d.", g_hlcConfig->nicType);

    if (LoadYusPath() != HLC_OK) {
        HLC_LOG_ERROR("Load yus path failed.");
        return HLC_ERR;
    }

    return HLC_OK;
}

static int ComparePortRange(const void *a, const void *b)
{
    const PortRange *pa = (const PortRange *)a;
    const PortRange *pb = (const PortRange *)b;
    if (pa->minPort != pb->minPort) {
        return (pa->minPort > pb->minPort) - (pa->minPort < pb->minPort);
    }
    return (pa->maxPort > pb->maxPort) - (pa->maxPort < pb->maxPort);
}
 
static RETURN_CODE MergePortRanges(ArrayConfig *arrayConfig)
{
    if (arrayConfig->arraySize <= 1) {
        return HLC_OK;
    }
    
    qsort(arrayConfig->arrayList.portArray, arrayConfig->arraySize, sizeof(PortRange), ComparePortRange);
    
    uint32_t writeIdx = 0;
    for (uint32_t readIdx = 1; readIdx < arrayConfig->arraySize; readIdx++) {
        if (arrayConfig->arrayList.portArray[readIdx].minPort <=
            arrayConfig->arrayList.portArray[writeIdx].maxPort + 1) {
            if (arrayConfig->arrayList.portArray[readIdx].maxPort >
                arrayConfig->arrayList.portArray[writeIdx].maxPort) {
                arrayConfig->arrayList.portArray[writeIdx].maxPort =
                    arrayConfig->arrayList.portArray[readIdx].maxPort;
            }
        } else {
            writeIdx++;
            arrayConfig->arrayList.portArray[writeIdx] = arrayConfig->arrayList.portArray[readIdx];
        }
    }
    arrayConfig->arraySize = writeIdx + 1;
    
    return HLC_OK;
}
 
static RETURN_CODE AllocatePortBitmaps(void)
{
    size_t bitmapSize = ((MAX_PORT + PORTS_PER_BYTE_MASK) >> PORTS_PER_BYTE_SHIFT);
    g_hlcConfig->tcpPortBitmap = (uint8_t*)calloc(bitmapSize, sizeof(uint8_t));
    if (g_hlcConfig->tcpPortBitmap == NULL) {
        HLC_LOG_ERROR("Failed to allocate TCP port bitmap");
        return HLC_ERR;
    }
    
    g_hlcConfig->udpPortBitmap = (uint8_t*)calloc(bitmapSize, sizeof(uint8_t));
    if (g_hlcConfig->udpPortBitmap == NULL) {
        HLC_LOG_ERROR("Failed to allocate UDP port bitmap");
        FREE_PTR(g_hlcConfig->tcpPortBitmap);
        return HLC_ERR;
    }
    return HLC_OK;
}
 
static void BuildTcpPortBitmap(void)
{
    for (uint32_t i = 0; i < g_hlcConfig->hlcTcpPort.arraySize; i++) {
        uint32_t minPort = g_hlcConfig->hlcTcpPort.arrayList.portArray[i].minPort;
        uint32_t maxPort = g_hlcConfig->hlcTcpPort.arrayList.portArray[i].maxPort;
        for (uint32_t port = minPort; port <= maxPort; port++) {
            g_hlcConfig->tcpPortBitmap[port >> PORTS_PER_BYTE_SHIFT] |= (uint8_t)(1U << (port & PORTS_PER_BYTE_MASK));
        }
    }
}
 
static uint32_t CalculateUdpInterceptedPorts(void)
{
    uint32_t totalPorts = 0;
    for (uint32_t i = 0; i < g_hlcConfig->hlcUdpPort.arraySize; i++) {
        totalPorts += (g_hlcConfig->hlcUdpPort.arrayList.portArray[i].maxPort -
                      g_hlcConfig->hlcUdpPort.arrayList.portArray[i].minPort + 1);
    }
    return totalPorts;
}
 
static RETURN_CODE AllocateUdpPortMappingTables(uint32_t totalPorts)
{
    g_hlcConfig->udpPortMapping = (uint32_t*)calloc(MAX_PORT + 1, sizeof(uint32_t));
    if (g_hlcConfig->udpPortMapping == NULL) {
        HLC_LOG_ERROR("Failed to allocate port mapping table");
        return HLC_ERR;
    }
    
    g_hlcConfig->udpPortRevMapping = (uint16_t*)malloc((size_t)totalPorts * sizeof(uint16_t));
    if (g_hlcConfig->udpPortRevMapping == NULL) {
        HLC_LOG_ERROR("Failed to allocate port index to real mapping table");
        FREE_PTR(g_hlcConfig->udpPortMapping);
        return HLC_ERR;
    }
 
    errno_t res = memset_s(g_hlcConfig->udpPortMapping, MAX_PORT * sizeof(uint32_t), 0xFF, MAX_PORT * sizeof(uint32_t));
    if (res != EOK) {
        HLC_LOG_ERROR("Failed to initialize udpPortMapping");
        FREE_PTR(g_hlcConfig->udpPortMapping);
        FREE_PTR(g_hlcConfig->udpPortRevMapping);
        return HLC_ERR;
    }
    return HLC_OK;
}
 
static void BuildUdpPortMapping(void)
{
    uint32_t offset = 0;
    for (uint32_t i = 0; i < g_hlcConfig->hlcUdpPort.arraySize; i++) {
        uint32_t minPort = g_hlcConfig->hlcUdpPort.arrayList.portArray[i].minPort;
        uint32_t maxPort = g_hlcConfig->hlcUdpPort.arrayList.portArray[i].maxPort;
        for (uint32_t port = minPort; port <= maxPort; port++) {
            g_hlcConfig->udpPortMapping[port] = offset;
            g_hlcConfig->udpPortRevMapping[offset] = (uint16_t)port;
            g_hlcConfig->udpPortBitmap[port >> PORTS_PER_BYTE_SHIFT] |= (uint8_t)(1U << (port & PORTS_PER_BYTE_MASK));
            offset++;
        }
    }
 
    /* 未配置随机端口（{0,0}）时不得把端口 0 写入映射表：端口 0 不是合法源端口，
     * 写入会让 udpTotalPorts 与实际拦截端口数不一致 */
    if (g_hlcConfig->randomPort.minPort != 0 || g_hlcConfig->randomPort.maxPort != 0) {
        for (uint32_t port = g_hlcConfig->randomPort.minPort; port <= g_hlcConfig->randomPort.maxPort; port++) {
            g_hlcConfig->udpPortMapping[port] = offset;
            g_hlcConfig->udpPortRevMapping[offset] = (uint16_t)port;
            offset++;
        }
    }
}
 
static void SetRandomPortBitmap(void)
{
    /* 未配置随机端口（{0,0}）时跳过，避免把端口 0 置入 udp/tcp 拦截位图 */
    if (g_hlcConfig->randomPort.minPort == 0 && g_hlcConfig->randomPort.maxPort == 0) {
        return;
    }
    for (uint32_t port = g_hlcConfig->randomPort.minPort; port <= g_hlcConfig->randomPort.maxPort; port++) {
        g_hlcConfig->udpPortBitmap[port >> PORTS_PER_BYTE_SHIFT] |= (uint8_t)(1U << (port & PORTS_PER_BYTE_MASK));
        g_hlcConfig->tcpPortBitmap[port >> PORTS_PER_BYTE_SHIFT] |= (uint8_t)(1U << (port & PORTS_PER_BYTE_MASK));
    }
}
 
static bool IsPortRangeOverlap(const PortRange *first, const PortRange *second)
{
    if (first == NULL || second == NULL) {
        return false;
    }
    return first->minPort <= second->maxPort && second->minPort <= first->maxPort;
}

/* hlc_random_port 解析后立即校验端口范围，避免超过 MAX_PORT 的值在下游
 * BuildUdpPortMapping / SetRandomPortBitmap 中以端口为下标写固定大小数组时越界。 */
static RETURN_CODE ValidateRandomPortRangeItem(const char *key, const void *value, const int minValue,
    const int maxValue)
{
    UNREFERENCE_PARAM(minValue);
    UNREFERENCE_PARAM(maxValue);
    const PortRange *portRange = (const PortRange *)value;
    if (portRange == NULL) {
        HLC_LOG_ERROR("HLC config item %s is NULL", key);
        return HLC_ERR;
    }
    if (portRange->minPort == 0 && portRange->maxPort == 0) {
        return HLC_OK; // 未配置随机端口
    }
    if (portRange->minPort < MIN_PORT || portRange->maxPort > MAX_PORT ||
        portRange->minPort > portRange->maxPort) {
        HLC_LOG_ERROR("HLC config item %s error, port range [%u, %u] out of bounds [%u, %u]",
            key, portRange->minPort, portRange->maxPort, MIN_PORT, MAX_PORT);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE ValidateRandomPortRange(void)
{
    if (g_hlcConfig->randomPort.minPort == 0 || g_hlcConfig->randomPort.maxPort == 0) {
        return HLC_OK;
    }
    
    if (g_hlcConfig->randomPort.minPort < MIN_PORT || g_hlcConfig->randomPort.maxPort > MAX_PORT) {
        HLC_LOG_ERROR("Random port range [%u, %u] out of bounds [%u, %u]",
            g_hlcConfig->randomPort.minPort, g_hlcConfig->randomPort.maxPort, MIN_PORT, MAX_PORT);
        return HLC_ERR;
    }

    if (g_hlcConfig->randomPort.minPort > g_hlcConfig->randomPort.maxPort) {
        HLC_LOG_ERROR("Random port range invalid: min %u > max %u",
            g_hlcConfig->randomPort.minPort, g_hlcConfig->randomPort.maxPort);
        return HLC_ERR;
    }
    
    for (uint32_t i = 0; i < g_hlcConfig->hlcUdpPort.arraySize; i++) {
        const PortRange *range = &g_hlcConfig->hlcUdpPort.arrayList.portArray[i];
        if (IsPortRangeOverlap(&g_hlcConfig->randomPort, range)) {
            HLC_LOG_ERROR("Random port range [%u, %u] overlaps udp intercept range [%u, %u]",
                g_hlcConfig->randomPort.minPort, g_hlcConfig->randomPort.maxPort, range->minPort, range->maxPort);
            return HLC_ERR;
        }
    }
    for (uint32_t i = 0; i < g_hlcConfig->hlcTcpPort.arraySize; i++) {
        const PortRange *range = &g_hlcConfig->hlcTcpPort.arrayList.portArray[i];
        if (IsPortRangeOverlap(&g_hlcConfig->randomPort, range)) {
            HLC_LOG_ERROR("Random port range [%u, %u] overlaps tcp intercept range [%u, %u]",
                g_hlcConfig->randomPort.minPort, g_hlcConfig->randomPort.maxPort, range->minPort, range->maxPort);
            return HLC_ERR;
        }
    }

    return HLC_OK;
}
 
static RETURN_CODE BuildPortMappingTable(void)
{
    if (MergePortRanges(&g_hlcConfig->hlcTcpPort) != HLC_OK) {
        HLC_LOG_ERROR("Failed to merge TCP port ranges");
        return HLC_ERR;
    }
    
    if (MergePortRanges(&g_hlcConfig->hlcUdpPort) != HLC_OK) {
        HLC_LOG_ERROR("Failed to merge UDP port ranges");
        return HLC_ERR;
    }
 
    if (ValidateRandomPortRange() != HLC_OK) {
        HLC_LOG_ERROR("Validate random port range failed");
        return HLC_ERR;
    }

    if (AllocatePortBitmaps() != HLC_OK) {
        return HLC_ERR;
    }

    BuildTcpPortBitmap();

    uint32_t udpPortNum = CalculateUdpInterceptedPorts();
    /* 未配置随机端口时 randomPort 为 {0,0}：此处必须计 0 个，否则 max-min+1 会算出 1，
     * 把端口 0 错误写入 udpPortMapping/位图，并使 udpTotalPorts 比实际多 1 */
    uint32_t randPortNum = 0;
    if (g_hlcConfig->randomPort.minPort != 0 || g_hlcConfig->randomPort.maxPort != 0) {
        randPortNum = g_hlcConfig->randomPort.maxPort - g_hlcConfig->randomPort.minPort + 1;
    }
    g_hlcConfig->udpTotalPorts = udpPortNum + randPortNum;
    
    if (AllocateUdpPortMappingTables(g_hlcConfig->udpTotalPorts) != HLC_OK) {
        FREE_PTR(g_hlcConfig->tcpPortBitmap);
        FREE_PTR(g_hlcConfig->udpPortBitmap);
        return HLC_ERR;
    }
    
    BuildUdpPortMapping();
    SetRandomPortBitmap();
    HLC_DEBUG_LOG("Port mapping table built: udp total intercepted ports = %u", g_hlcConfig->udpTotalPorts);
    return HLC_OK;
}

RETURN_CODE HlcConfigParse(cJSON **json)
{
    ConfigItem configItems[] = {
        /* node_location 直接作为组播状态表/节点数组下标（nodeLocation - 1）使用，必须落在 [1, MAX_NODE_NUM]：
         * 0 会让 nodeLocation - 1 下溢为 UINT32_MAX，> MAX_NODE_NUM 会越界。 */
        {"node_location", "infra", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->nodeLocation,
            1, MAX_NODE_NUM, 0, ValidateNumberRange},
        {"latency_stat_num", "infra", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->latencyStatNum, MIN_LATENCY_STAT_NUM_CONFIG,
            MAX_LATENCY_STAT_NUM_CONFIG, 0, ValidateNumberRange},
        {"timer_cpu_cores", "infra", HLC_CONFIG_TYPE_INT_ARRAY, &g_hlcConfig->timerCpuCores,
            0, CPU_CORE_MAX, 0, NULL},
        {"hlc_log_level", "infra", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->hlcLogLevel, 0, 0, 0, ValidateLogLevel},
        {"stat_printf_switch", "infra", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->statPrintfSwitch,
            STAT_OFF, STAT_UP, 0, ValidateNumberRange},
        {"stat_printf_cycle", "infra", HLC_CONFIG_TYPE_INT, &g_hlcConfig->statPrintfCycle,
            STAT_MIN_CYCLE, STAT_MAX_CYCLE, 0, ValidateNumberRange},
        {"bind_numa", "infra", HLC_CONFIG_TYPE_INT, &g_hlcConfig->bindNuma, 0, 0, 0, CheckNumaNum},
        {"hlc_protocol", "mpa", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->hlcProtocol, HLC_IPV4_NONE, HLC_IPV4_UDP_TCP, 0, ValidateNumberRange},
        {"hlc_tcp_port", "mpa", HLC_CONFIG_TYPE_INT_GRID, &g_hlcConfig->hlcTcpPort, 0, 0, 0, ValidatePortRangeArray},
        {"hlc_udp_port", "mpa", HLC_CONFIG_TYPE_INT_GRID, &g_hlcConfig->hlcUdpPort, 0, 0, 0, ValidatePortRangeArray},
        {"hlc_random_port", "mpa", HLC_CONFIG_TYPE_PORT_RANGE, &g_hlcConfig->randomPort, 0, 0, 0,
            ValidateRandomPortRangeItem},
        {"reuse_ports", "mpa", HLC_CONFIG_TYPE_INT_ARRAY, &g_hlcConfig->reusePorts, MIN_PORT, MAX_PORT, 0, NULL},
        {"max_reuse_times", "mpa", HLC_CONFIG_TYPE_UINT32,  &g_hlcConfig->reuseTimes, 1, 2, 0, ValidateNumberRange},
        {"white_list", "mpa", HLC_CONFIG_TYPE_STRING_ARRAY, &g_hlcConfig->whiteList.ipList, 0, 0, IP_MAX_SIZE, NULL},
        {"white_list_switch", "mpa", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->whiteList.listSwitch,
            STAT_OFF, STAT_UP, 0, ValidateNumberRange},
        {"black_list", "mpa", HLC_CONFIG_TYPE_STRING_ARRAY, &g_hlcConfig->blackList.ipList, 0, 0, IP_MAX_SIZE, NULL},
        {"black_list_switch", "mpa", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->blackList.listSwitch,
            STAT_OFF, STAT_UP, 0, ValidateNumberRange},
        {"black_list_ports", "mpa", HLC_CONFIG_TYPE_INT_ARRAY, &g_hlcConfig->blackListPorts,
            0, MAX_PORT, 0, NULL},
        {"ip", "mpa", HLC_CONFIG_TYPE_STRING, g_hlcConfig->ip, 0, 0, IP_MAX_SIZE, ValidateIpMask},
        {"min_remote_ip", "mpa", HLC_CONFIG_TYPE_STRING, g_hlcConfig->minRemoteIp.ip, 0, 0, IP_MAX_SIZE,
            ValidateIpMask},
        {"max_remote_ip", "mpa", HLC_CONFIG_TYPE_STRING, g_hlcConfig->maxRemoteIp.ip, 0, 0, IP_MAX_SIZE,
            ValidateIpMask},
        {"min_remote_multicast_ip", "mpa", HLC_CONFIG_TYPE_STRING, g_hlcConfig->minMulticastIp.ip, 0, 0, IP_MAX_SIZE,
            ValidateMulticastIp},
        {"max_remote_multicast_ip", "mpa", HLC_CONFIG_TYPE_STRING, g_hlcConfig->maxMulticastIp.ip, 0, 0, IP_MAX_SIZE,
            ValidateMulticastIp},
        {"muxer_spin_usec", "mpa", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->muxerSpinUsec,
            MPA_MUXER_SPIN_USERC_MIN, MPA_MUXER_SPIN_USERC_MAX, 0, ValidateNumberRange},
        {"muxer_max_usleep", "mpa", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->muxerMaxUsleep,
            MPA_MUXER_MAX_USLEEP_MIN, MPA_MUXER_MAX_USLEEP_MAX, 0, ValidateNumberRange},
        {"nonblock_connect_cpu_cores", "mpa", HLC_CONFIG_TYPE_INT_ARRAY, &g_hlcConfig->nonblockConnectCores,
            0, CPU_CORE_MAX, 0, NULL},
        {"data_queue_size", "ubr", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->dataQueueSize, DATA_QUEUE_MIN_SIZE, DATA_QUEUE_MAX_SIZE, 0, ValidateNumberRange},
        {"tail_update_after_read", "ubr", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->updateTailReadData, UPDATE_TAIL_MIN_PRO, UPDATE_TAIL_MAX_PRO, 0, ValidateNumberRange},
        {"flying_io_timeout", "ubr", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->flyingIoTimeOut, IO_MIN_TIMEOUT, IO_MAX_TIMEOUT, 0, ValidateNumberRange},
        {"event_queue_timer_interval", "ubr", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->eventQTimerInterval, TIMER_MIN_INTERVAL, TIMER_MAX_INTERVAL, 0, ValidateNumberRange},
        {"connect_timeout", "ubr", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->connectTimeout, CONNECT_MIN_TIMEOUT, LINK_MAX_TIMEOUT, 0, ValidateNumberRange},
        {"disconnect_timeout", "ubr", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->disconnectTimeout, DISCONNECT_MIN_TIMEOUT, LINK_MAX_TIMEOUT, 0, ValidateNumberRange},
        {"ubr_max_managed_num", "ubr", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->ubrMaxManagedNum, MIN_SOCKET_NUM, MAX_SOCKET_NUM, 0, ValidateNumberRange},
        {"ubr_max_listener_num", "ubr", HLC_CONFIG_TYPE_UINT32,
            &g_hlcConfig->ubrMaxListenerNum, MIN_SOCKET_NUM, MAX_SOCKET_NUM, 0, ValidateNumberRange},
        {"shm_type", "shm", HLC_CONFIG_TYPE_INT, &g_hlcConfig->shmType, 0, 0, 0, ValidateShmType},
        {"shm_wr_delay_comp_switch", "shm", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->shmWrDelayComp, SHM_WR_DELAY_COMP_OFF,
            SHM_WR_DELAY_COMP_ON, 0, ValidateNumberRange},
        {"heartbeat_timer_interval_sec", "ubr", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->hbTimerIntervalSec,
            HEARTBEAT_INTERVAL_MIN, HEARTBEAT_INTERVAL_MAX, 0, ValidateNumberRange},
        {"heartbeat_timer_retry", "ubr", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->hbRetryCnt,
            HEARTBEAT_RETRY_MIN, HEARTBEAT_RETRY_MAX, 0, ValidateNumberRange},
        {"multiblock_send_package_size", "ubr", HLC_CONFIG_TYPE_UINT32, &g_hlcConfig->multiBlockModeThreshold,
            0, INT32_MAX, 0, ValidateNumberRange},
        {NULL}
    };
    for (ConfigItem* item = configItems; item->key != NULL; item++) {
        RETURN_CODE ret = ProcessConfigItem(item, json);
        if (ret != HLC_OK) {
            return ret;
        }
    }

    if (HlcLoadConfigFromEnv() != HLC_OK) {
        return HLC_ERR;
    }

    // dump 诊断配置段解析（可选，失败不升级整体配置失败）
    if (ParseDumpConfig(json) != HLC_OK) {
        HLC_LOG_ERROR("HLC dump config parse failed, dump stays disabled.");
    }
    if (BuildPortMappingTable() != HLC_OK) {
        HLC_LOG_ERROR("Build port mapping table failed");
        return HLC_ERR;
    }

    return HLC_OK;
}

static long GetHlcConfigFileLength(FILE *file)
{
    if (fseek(file, 0, SEEK_END) != 0) {
        HLC_LOG_ERROR("HLC config file seek to end failed, errno=%d", errno);
        return -1;
    }
    long length = ftell(file);
    if (length < 0) {
        HLC_LOG_ERROR("HLC config file length get failed, errno=%d", errno);
        return -1;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        HLC_LOG_ERROR("HLC config file seek to start failed, errno=%d", errno);
        return -1;
    }
    return length;
}

RETURN_CODE HlcConfigLoad(const char *hlcConfigPath, cJSON **json)
{
    char realPath[PATH_MAX] = {0};
    if (realpath(hlcConfigPath, realPath) == NULL) {
        HLC_LOG_ERROR("HLC config path normalize failed, errno=%d", errno);
        return HLC_ERR;
    }
    FILE *file = fopen(realPath, "r");
    if (!file) {
        HLC_LOG_ERROR("HLC config file open failed, errno=%d, path=%s", errno, realPath);
        return HLC_ERR;
    }
    long length = GetHlcConfigFileLength(file);
    if (length < 0) {
        (void)fclose(file);
        return HLC_ERR;
    }
    char *buffer = (char *)malloc((size_t)length + 1);
    if (buffer == NULL) {
        HLC_LOG_ERROR("HLC config malloc failed");
        (void)fclose(file);
        return HLC_ERR;
    }
    if (fread(buffer, 1, (size_t)length, file) != (size_t)length) {
        HLC_LOG_ERROR("HLC config file read failed, errno=%d", errno);
        FREE_PTR(buffer);
        (void)fclose(file);
        return HLC_ERR;
    }
    buffer[(size_t)length] = '\0';
    if (fclose(file) != 0) {
        HLC_LOG_ERROR("HLC config file close failed, errno=%d", errno);
        FREE_PTR(buffer);
        return HLC_ERR;
    }
    *json = cJSON_Parse(buffer);
    if (*json == NULL) {
        HLC_LOG_ERROR("HLC config cJSON_Parse failed");
        FREE_PTR(buffer);
        return HLC_ERR;
    }
    FREE_PTR(buffer);
    return HLC_OK;
}


static RETURN_CODE HlcConfigInitMalloc(void)
{
    g_hlcConfig = (HlcConfig *)malloc(sizeof(HlcConfig));
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("g_hlcConfig is not initialized");
        return HLC_ERR;
    }
    errno_t result = memset_s(g_hlcConfig, sizeof(HlcConfig), 0, sizeof(HlcConfig));
    if (result != HLC_OK) {
        HLC_LOG_ERROR("Failed to initialize configuration");
        HlcConfigFini();
        return HLC_ERR;
    }
    /*
     * shm_type 缺省值不能沿用 memset 的 0：0 是已废弃的 RackMem/UB，会被 ShmMgrInit 拒绝启动。
     * 未配置 shm_type 时默认走 IPC，保证存量部署升级后仍可启动。
     */
    g_hlcConfig->shmType = SHM_TYPE_IPC;
    return HLC_OK;
}

static const char *GetHlcConfigPath(void)
{
    const char *envConfigPath = getenv("HLC_CONFIG_PATH");
    HLC_LOG_INFO("Env HLC_CONFIG_PATH=%s", envConfigPath == NULL ? "(not set)" : envConfigPath);
    const char *configPath = HLC_CONFIG_PATH;
    if (envConfigPath != NULL && envConfigPath[0] != '\0') {
        configPath = envConfigPath;
        HLC_LOG_INFO("[HLC_CONFIG_PATH] Using config path from environment.");
    } else {
        HLC_LOG_INFO("[HLC_CONFIG_PATH] Using default config path.");
    }
    HLC_LOG_INFO("[HLC_CONFIG_PATH] Selected HLC config path=%s", configPath);
    return configPath;
}

RETURN_CODE HlcConfigInit(void)
{
    HLC_LOG_INFO("HLC config init start");
    cJSON *json = NULL;

    RETURN_CODE ret = HlcConfigInitMalloc();
    if (ret != HLC_OK) {
        return ret;
    }

    struct rlimit rlim;
    if (getrlimit(RLIMIT_NOFILE, &rlim) != HLC_OK) {
        HLC_LOG_ERROR("Failed to get fd");
        HlcConfigFini();
        return HLC_ERR;
    }
    g_hlcConfig->maxSystemFd = (uint32_t)rlim.rlim_cur;

    /* 环境变量设置且非空时覆盖默认路径；加载失败时不回退。 */
    const char *configPath = GetHlcConfigPath();
    ret = HlcConfigLoad(configPath, &json);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("HLC config load failed");
        HlcConfigFini();
        return HLC_ERR;
    }
    ret = HlcConfigParse(&json);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("HLC config parse failed");
        cJSON_Delete(json);
        HlcConfigFini();
        return HLC_ERR;
    }

#ifdef UT
    // UT uses shm_type=1 (IPC) and shm_wr_delay_comp_switch=1 for testing
    g_hlcConfig->shmType = SHM_TYPE_IPC;
    g_hlcConfig->shmWrDelayComp = 1;
#endif

    cJSON_Delete(json);

    ret = HlcConfigRelatedCheck();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Hlc config check failed.");
        HlcConfigFini();
        return HLC_ERR;
    }

    if (gethostname(g_hlcConfig->hostname, MAX_HOST_NAME_DESC_LENGTH) != 0) {
        HLC_LOG_ERROR("hlc config gethostname failed, errno=%d.\n", errno);
        HlcConfigFini();
        return HLC_ERR;
    }

    HLC_LOG_INFO("Init hlc config success");
    return HLC_OK;
}

void HlcConfigFini(void)
{
    if (g_hlcConfig != NULL) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        FREE_PTR(g_hlcConfig->timerCpuCores.arrayList.intArray);
        FREE_PTR(g_hlcConfig->nonblockConnectCores.arrayList.intArray);
        FREE_PTR(g_hlcConfig->reusePorts.arrayList.intArray);
        FREE_PTR(g_hlcConfig->blackListPorts.arrayList.intArray);
        FREE_PTR(g_hlcConfig->blackList.ipList.arrayList.ipArray);
        FREE_PTR(g_hlcConfig->whiteList.ipList.arrayList.ipArray);
        FREE_PTR(g_hlcConfig->dumpCpuCores.arrayList.intArray);
        FREE_PTR(g_hlcConfig->hlcTcpPort.arrayList.portArray);
        FREE_PTR(g_hlcConfig->hlcUdpPort.arrayList.portArray);
        FREE_PTR(g_hlcConfig->udpPortMapping);
        FREE_PTR(g_hlcConfig->udpPortRevMapping);
        FREE_PTR(g_hlcConfig->tcpPortBitmap);
        FREE_PTR(g_hlcConfig->udpPortBitmap);
        FREE_PTR(g_hlcConfig);
    }
}