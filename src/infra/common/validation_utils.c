/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#include "validation_utils.h"

static RETURN_CODE IsValidPart(const char *part)
{
    if (*part == '\0') {
        return HLC_ERR;
    }
    for (const char *p = part; *p; p++) {
        if (!isdigit(*p)) {
            return HLC_ERR;
        }
    }
    if (strlen(part) > 1 && part[0] == '0') {
        return HLC_ERR;
    }
    int num = atoi(part);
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

RETURN_CODE HasTimedOut(const struct timespec* startTime, const uint32_t timeout)
{
    if (startTime == NULL) {
        HLC_LOG_ERROR("start time is null.");
        return HLC_ERR;
    }

    struct timespec currentTime;
    if (clock_gettime(CLOCK_MONOTONIC, &currentTime) == -1) {
        HLC_LOG_ERROR("Get current time failed.errno=%d", errno);
        return HLC_ERR;
    }
    int64_t secDiff = currentTime.tv_sec - startTime->tv_sec;
    int64_t nsecDiff = currentTime.tv_nsec - startTime->tv_nsec;
    uint64_t secToNs = TIME_COVERSION * TIME_COVERSION * TIME_COVERSION;

    if (nsecDiff < 0) {
        secDiff--;
        nsecDiff += (int64_t)secToNs;
    }

    if (secDiff < 0) {
        HLC_LOG_ERROR("system time error.");
        return HLC_ERR;
    }
    uint64_t secDiffUint = (uint64_t)secDiff;
    uint64_t nsecDiffUint = (uint64_t)nsecDiff;

    uint64_t elapsed = secDiffUint * secToNs + nsecDiffUint;
    uint64_t timeoutNsec = (uint64_t)timeout * secToNs;
    if (elapsed > timeoutNsec) {  // 单位ns
        HLC_LOG_ERROR("task time out %u seconds.", timeout);
        return HLC_ERR;
    }
    return HLC_OK;
}