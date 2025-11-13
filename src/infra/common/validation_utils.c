/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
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

RETURN_CODE IsMaskStr(const char *mask)
{
    if (mask == NULL || strlen(mask) == 0) {
        return HLC_ERR;
    }
    char *endptr;
    long maskNum = strtol(mask, &endptr, 10);

    if (*endptr != '\0') {
        return HLC_ERR;
    }

    if (maskNum < 0 || maskNum > IP_MASK_MAX_NUM) {
        return HLC_ERR;
    }

    if (strlen(mask) > 1 && mask[0] == '0') {
        return HLC_ERR;
    }

    return 0;
}

RETURN_CODE IsIpMaskStr(const char *ipMask)
{
    if (ipMask == NULL || strlen(ipMask) == 0) {
        return HLC_ERR;
    }
    char *ip = NULL;
    char *mask = NULL;
    char *context = NULL;
    
    char temp[IP_MAX_SIZE];
    size_t ipMaskLen = strlen(ipMask);
    if (ipMaskLen >= IP_MAX_SIZE) {
        HLC_LOG_ERROR("ipMask length exceeds limit: %zu", ipMaskLen);
        return HLC_ERR;
    }
    if (strncpy_s(temp, IP_MAX_SIZE, ipMask, ipMaskLen) != HLC_OK) {
        HLC_LOG_ERROR("Error copying ipMask.");
        return HLC_ERR;
    }

    ip = strtok_r(temp, "/", &context);
    if (ip == NULL) {
        HLC_LOG_ERROR("Failed to parse IP part from ipMask: %s", ipMask);
        return HLC_ERR;
    }
    mask = strtok_r(NULL, "/", &context);
    if (mask == NULL || strtok_r(NULL, "/", &context) != NULL) {
        HLC_LOG_ERROR("Invalid ipMask format: %s", ipMask);
        return HLC_ERR;
    }

    if (IsMaskStr(mask) != HLC_OK) {
        HLC_LOG_ERROR("Mask verification failed, check mask format.");
        return HLC_ERR;
    }

    if (IsIpv4Str(ip) != HLC_OK) {
        HLC_LOG_ERROR("Ipv4 verification failed, check Ipv4 format.");
        return HLC_ERR;
    }

    return HLC_OK;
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