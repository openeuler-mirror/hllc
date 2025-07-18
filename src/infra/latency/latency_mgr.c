/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Latency mgr 实现
* Created: 2025/07/18
*/

#include <errno.h>
#include "securec.h"
#include "latency.h"
#include "hlc_config.h"
#include "latency_mgr.h"

LatencyFdStat *g_latencyStats;
int LatencyInit(void)
{
    return HLC_OK;
}
int LatencyDestroy(void)
{
    return HLC_OK;
}

uint64_t LatencyFetchP90(const LatencyTaskType type)
{
    return 0;
}
uint64_t LatencyFetchAvg(const LatencyTaskType type)
{
    return 0;
}
void FreeFirstIndexByRange(uint32_t exclEnd)
{
}
void FreeSecondIndexByRange(uint32_t exclEnd)
{
}