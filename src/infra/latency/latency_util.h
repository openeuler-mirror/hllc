/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: latency private util functions
* Created: 2025/09/09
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