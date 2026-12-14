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
 * @brief 验证任务是否超时
 * @param startTime 起始时间
 * @param timeout 超时时间，时间格式（us）
 */
RETURN_CODE HasTimedOut(const uint64_t startTime, const uint32_t timeout);

#ifdef __cplusplus
}
#endif
#endif // VALIDATION_UTILS_H