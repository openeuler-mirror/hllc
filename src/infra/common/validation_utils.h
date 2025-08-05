/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#ifndef VALIDATION_UTILS_H
#define VALIDATION_UTILS_H

#include <ctype.h>
#include <string.h>
#include <stdlib.h>
#include <securec.h>
#include "log.h"
#include "common.h"

#define MAX_IP_NUM 4
#define IP_NUM_MAX 255
#define IP_MASK_MAX_NUM 32
#define IP_MAX_SIZE 32
#define TIME_COVERSION 1000

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief ip校验
 * @details 验证ipv4格式，ip范围，前导0
 */
RETURN_CODE IsIpv4Str(const char *ip);

/**
 * @brief 掩码验证
 * @details 用于验证掩码格式，掩码大小、格式
 */
RETURN_CODE IsMaskStr(const char *mask);

/**
 * @brief 验证ip+掩码（例：196.11.11.11/24）
 * @details 用于ip+掩码格式
 */
RETURN_CODE IsIpMaskStr(const char *ipMask);

/**
 * @brief 验证任务是否超时
 * @param startTime 起始时间
 * @param timeout 超时时间，时间格式（us）
 */
RETURN_CODE HasTimedOut(const struct timespec* startTime, const uint32_t timeout);

#ifdef __cplusplus
}
#endif
#endif // VALIDATION_UTILS_H