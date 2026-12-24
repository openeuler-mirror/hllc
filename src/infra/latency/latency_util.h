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

#ifndef LATENCY_UTIL_H_
#define LATENCY_UTIL_H_
#include "latency.h"
#ifdef __cplusplus
extern "C"{
#endif

STATIC uint32_t SortSlots(LatencyStatSlot *slots, uint32_t cap);
STATIC void FreeFdStats(uint32_t fd);
#ifdef __cplusplus
}
#endif
#endif // LATENCY_UTIL_H_