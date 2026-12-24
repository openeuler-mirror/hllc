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
#include "validation_utils.h"

static RETURN_CODE IsValidPart(const char *pszPart)
{
    if (pszPart == NULL || *pszPart == '\0') {
        return HLC_ERR;
    }
    for (const char *p = pszPart; *p; p++) {
        if (!isdigit(*p)) {
            return HLC_ERR;
        }
    }
    if (strlen(pszPart) > 1 && pszPart[0] == '0') {
        return HLC_ERR;
    }

    char *pszEndPtr = NULL;
    long num = 0;
    errno = 0;
    num = strtol(pszPart, &pszEndPtr, DECIMAL_BASE);
    if (pszPart == pszEndPtr || *pszEndPtr != '\0' || (num == 0 && errno == ERANGE)) {
        HLC_LOG_ERROR("Failed to convert str to num");
        return HLC_ERR;
    }
    if (num < 0 || num > IP_NUM_MAX) {
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE IsIpv4Str(const char *ip)
{
    if (ip == NULL || strlen(ip) == 0) {
        return HLC_ERR;
    }
    char copy[IP_MAX_SIZE];
    if (strncpy_s(copy, sizeof(copy), ip, sizeof(copy) - 1) != HLC_OK) {
        HLC_LOG_ERROR("Error copying IP.");
        return HLC_ERR;
    }

    char *part = NULL;
    char *context = NULL;
    int partCount = 0;

    part = strtok_r(copy, ".", &context);
    while (part != NULL) {
        partCount++;
        if (partCount > MAX_IP_NUM || IsValidPart(part) != HLC_OK) {
            return HLC_ERR;
        }
        part = strtok_r(NULL, ".", &context);
    }
    return (partCount == MAX_IP_NUM) ? HLC_OK : HLC_ERR;
}

RETURN_CODE HasTimedOut(const uint64_t startTime, const uint32_t timeout)
{
    uint64_t endTime = startTime + (uint64_t)timeout * SEC_TO_NSEC;
    if (GetCurNanoSeconds() > endTime) {  // 单位ns
        HLC_LOG_ERROR("task time out %u seconds.", timeout);
        return HLC_ERR;
    }
    return HLC_OK;
}