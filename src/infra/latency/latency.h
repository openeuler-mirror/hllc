/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Latency模块使用的结构
* Created: 2025/07/18
 */
#ifndef LATENCY_H_
#define LATENCY_H_
#include <unistd.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"{
#endif

typedef enum {
    TCP_RTT_LATENCY,
    UDP_RTT_LATENCY,
    UDP_MULTI_RTT_LATENCY,
    SEND_LATENCY,
    RECV_LATENCY,
    UBR_CONNECT_LATENCY,
    UBR_CLOSE_LATENCY,
    UBR_RTT_LATENCY,

    LATENCY_TASK_TYPE_NUM
} LatencyTaskType;

static const char *g_latencyTypeName[] = {
    "TCP_RTT_LATENCY",
    "UDP_RTT_LATENCY",
    "UDP_MULTI_RTT_LATENCY",
    "SEND_LATENCY",
    "RECV_LATENCY",
    "UBR_CONNECT_LATENCY",
    "UBR_CLOSE_LATENCY",
    "UBR_RTT_LATENCY"
};

typedef struct {
    uint64_t latency; // latency=0 means the slot is not using.
} LatencyStatSlot;

static inline void LatencySlotCopy(LatencyStatSlot *dest, LatencyStatSlot *src)
{
    dest->latency = src->latency;
}

typedef struct {
    LatencyStatSlot *slots;
    uint32_t cur;
} LatencyTaskStat;

typedef struct {
    LatencyTaskStat *tasks;
} LatencyFdStat;
#ifdef __cplusplus
}
#endif
#endif // LATENCY_H_
