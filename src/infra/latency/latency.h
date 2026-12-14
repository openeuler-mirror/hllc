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
#ifndef LATENCY_H_
#define LATENCY_H_
#include <unistd.h>
#include <stdint.h>
#include <pthread.h>
#ifdef __cplusplus
extern "C"{
#endif
#define MAX_TYPE_NAME_LENGTH 64
typedef enum {
    TCP_CONNECT_LATENCY,
    TCP_CLOSE_LATENCY,
    TCP_RTT_LATENCY,
    TCP_RTT_V_LATENCY,
    UDP_RTT_LATENCY,
    UDP_MULTI_RTT_LATENCY,
    UDP_CLOSE_LATENCY,
    SEND_LATENCY,
    RECV_LATENCY,
    WRITEV_LATENCY,
    READV_LATENCY,
    UBR_CONNECT_LATENCY,
    UBR_CLOSE_LATENCY,
    UBR_RTT_LATENCY,
    SHM_LOCAL_MALLOC_LATENCY,
    SHM_LOCAL_FREE_LATENCY,
    SHM_REMOTE_MALLOC_LATENCY,
    SHM_REMOTE_FREE_LATENCY,
    PING_RTT_LATENCY,
    PING_TOTAL_RTT_LATENCY,
    SHM_MMAP_LATENCY,
    SHM_MUNMAP_LATENCY,
    SHM_FREE_LATENCY,

    CUSTOMIZE_1,
    LATENCY_TASK_TYPE_NUM
} LatencyTaskType;

typedef struct {
    char name[MAX_TYPE_NAME_LENGTH];
    uint32_t runtimeSlotSize;               // 0代表运行时大小由配置文件决定， 其他则指明大小
    uint32_t variableSize;                       // 0代表运行时不能扩表，1则表示能调用接口扩大
} LatencyTaskTypeAttr;

static const LatencyTaskTypeAttr LATENCY_TYPE_ATTR[] = {
    {"TCP_CONNECT_LATENCY", 1, 0},
    {"TCP_CLOSE_LATENCY", 1, 0},
    {"TCP_RTT_LATENCY", 0, 0},
    {"TCP_RTT_V_LATENCY", 0, 0},
    {"UDP_RTT_LATENCY", 0, 0},
    {"UDP_MULTI_RTT_LATENCY", 0, 0},
    {"UDP_CLOSE_LATENCY", 1, 0},
    {"SEND_LATENCY", 0, 0},
    {"RECV_LATENCY", 0, 0},
    {"WRITEV_LATENCY", 0, 0},
    {"READV_LATENCY", 0, 0},
    {"UBR_CONNECT_LATENCY", 1, 0},
    {"UBR_CLOSE_LATENCY", 1, 0},
    {"UBR_RTT_LATENCY", 0, 0},
    {"SHM_LOCAL_MALLOC_LATENCY", 1, 0},
    {"SHM_LOCAL_FREE_LATENCY", 1, 0},
    {"SHM_REMOTE_MALLOC_LATENCY", 1, 0},
    {"SHM_REMOTE_FREE_LATENCY", 1, 0},
    {"PING_RTT_LATENCY", 1, 0},
    {"PING_TOTAL_RTT_LATENCY", 1, 0},
    {"SHM_MMAP_LATENCY", 1, 0},
    {"SHM_MUNMAP_LATENCY", 1, 0},
    {"SHM_FREE_LATENCY", 1, 0},

    {"CUSTOMIZE_1", 0, 1},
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
    uint32_t capacity;
} LatencyTaskStat;

typedef struct {
    LatencyTaskStat *tasks;
    pthread_mutex_t fdLock;
} LatencyFdStat;

#ifdef __cplusplus
}
#endif
#endif // LATENCY_H_
