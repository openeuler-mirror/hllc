/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Latency Mgr Header file
* Created: 2025/07/18
 */

#ifndef LATENCY_MGR_H_
#define LATENCY_MGR_H_
#include <unistd.h>
#include <stdint.h>
#include <time.h>
#include "hlc_config.h"
#include "common.h"
#include "latency.h"
#ifdef __cplusplus
extern "C"{
#endif
#define NANO_SEC_TO_SEC 1000000000
#define CPU_MHZ 2600
#define MHZ_PER_GHZ 1000
#define HZ_PER_GHZ 1000000000

#define P50 0.5
#define P90 0.9
#define P95 0.95
#define P99 0.99

extern LatencyFdStat *g_latencyStats;
extern uint64_t g_cntFrq;
typedef struct {
    uint64_t p50;
    uint64_t p90;
    uint64_t p95;
    uint64_t p99;
} LatencyPercentileData;
int LatencyInit(void);
void LatencyDestroy(void);

RETURN_CODE InitFdStats(int32_t fd);
RETURN_CODE EnlargeFdStats(uint32_t fd, LatencyTaskType type, uint32_t size);
RETURN_CODE DestroyFdStats(int32_t fd);
static inline uint64_t GetCurrentTimeValue(void)
{
#ifndef PMU_ENABLE
    uint64_t clock;
    asm volatile ("mrs %0, CNTVCT_EL0" : "=r" (clock));
    return (clock * HZ_PER_GHZ / g_cntFrq);
#else
    uint64_t clock;
    asm volatile ("mrs %0, PMCCNTR_EL0" : "=r" (clock));
    return ((clock * MHZ_PER_GHZ) / CPU_MHZ);
#endif
}

static inline uint64_t LatencyStart(void)
{
#ifndef LATENCY_DISABLE
    return GetCurrentTimeValue();
#else
    return 0;
#endif
}

static inline void LatencyEnd(const uint32_t fd, const LatencyTaskType type, uint64_t startVal)
{
#ifndef LATENCY_DISABLE
    /* 性能敏感区，上层需保证fd为合理范围，此处不做额外校验 */
    uint64_t end = GetCurrentTimeValue();
    if (UNLIKELY(g_latencyStats == NULL || fd >= g_hlcConfig->maxSystemFd || g_latencyStats[fd].tasks == NULL)) {
        HLC_LOG_ERROR("latency fd %u invalid, or tasks is null", fd);
        return;
    }
    LatencyTaskStat *taskStat = &g_latencyStats[fd].tasks[type];
    if (UNLIKELY(taskStat->slots == NULL)) {
        HLC_LOG_ERROR("latency fd %u, task %u slots is null", fd, type);
        return;
    }
    if (LIKELY(end > startVal)) {
        taskStat->slots[taskStat->cur].latency = end - startVal;
    }

    if (UNLIKELY(taskStat->cur + 1 >= taskStat->capacity)) {
        taskStat->cur = 0;
    } else {
        taskStat->cur++;
    }
#else
    UNREFERENCE_PARAM(fd);
    UNREFERENCE_PARAM(type);
    UNREFERENCE_PARAM(startVal);
#endif
}

RETURN_CODE LatencyFetchByPercentile(LatencyStatSlot *slots, const uint32_t cap, LatencyPercentileData *data);
uint64_t LatencyFetchAvg(LatencyStatSlot *slots, const uint32_t cap);
uint64_t LatencyPeek(const LatencyStatSlot *slots);
uint64_t LatencyPeekByType(const uint32_t type, const uint32_t fd);
LatencyStatSlot *LatencyPopFullData(const LatencyTaskType type, const uint32_t fd, uint32_t *size);
#ifdef __cplusplus
}
#endif
#endif // LATENCY_MGR_H_