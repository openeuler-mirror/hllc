/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Latency Mgr Header file
* Created: 2025/07/18
 */

#ifndef LATENCY_MGR_H_
#define LATENCY_MGR_H_
#include <unistd.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"{
#endif
#define MAX_LATENCY_NUM 1024
int LatencyInit(void);
int LatencyDestroy(void);
static inline uint64_t GetCurrentTimeValue(void)
{
    return 0;
};
static inline uint64_t CalLatency(uint64_t start, uint64_t end)
{
    return 0;
};
static inline uint64_t LatencyStart(void)
{
    return 0;
};
static inline void LatencyEnd(const LatencyTaskType type, uint64_t startVal)
{
};

uint64_t LatencyFetchP90(const LatencyTaskType type);
uint64_t LatencyFetchAvg(const LatencyTaskType type);

void FreeFirstIndexByRange(uint32_t exclEnd);
void FreeSecondIndexByRange(uint32_t exclEnd);
#ifdef __cplusplus
}
#endif
#endif // LATENCY_MGR_H_