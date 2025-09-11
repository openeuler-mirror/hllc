/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Latency mgr 实现
* Created: 2025/07/18
*/

#include <errno.h>
#include "securec.h"
#include "latency.h"
#include "hlc_config.h"
#include "latency_util.h"
#include "latency_mgr.h"

LatencyFdStat *g_latencyStats = NULL;
uint64_t g_cntFrq = 0;
static uint32_t GetTotalSlotsNum(const LatencyStatSlot *slots)
{
    uint32_t latencyMaxNum = g_hlcConfig->latencyStatNum;
    if (!slots) {
        return 0;
    }
    uint32_t count = 0;
    for (uint32_t i = 0; i < latencyMaxNum; i++) {
        if (slots[i].latency > 0) {
            count++;
        }
    }
    return count;
}

/*
*   排序由小到大，并将not using的slot 放在最后
*   在一次排序后，序列基本为有序，故此处采用插入排序。
*/
STATIC uint32_t SortSlots(LatencyStatSlot *slots)
{
    int32_t maxStat = (int32_t)g_hlcConfig->latencyStatNum;

    for (int32_t i = 1; i < maxStat; i++) {
        LatencyStatSlot tmp = {0};
        LatencySlotCopy(&tmp, slots + i);
        int32_t j = i - 1;
        uint8_t greater = !(slots[j].latency) || (tmp.latency != 0 && slots[j].latency > tmp.latency);
        while (j >= 0 && greater) {
            LatencySlotCopy(slots + (j + 1), slots + j);
            j--;
            greater = !(slots[j].latency) || (tmp.latency != 0 && slots[j].latency > tmp.latency);
        }
        LatencySlotCopy(slots + j + 1, &tmp);
    }
    return HLC_OK;
}

STATIC void FreeStats(void)
{
    uint32_t maxFd = g_hlcConfig->maxSystemFd;
    
    /* 先将前 N - 1个一级索引释放，再根据seconIndexExcl释放最后一个一级索引 */
    for (uint32_t i = 0; i < maxFd; i++) {
        if (!g_latencyStats[i].tasks) {
            continue;
        }
        for (uint32_t j = 0; j < LATENCY_TASK_TYPE_NUM; j++) {
            if (!g_latencyStats[i].tasks[j].slots) {
                continue;
            }
            free(g_latencyStats[i].tasks[j].slots);
            g_latencyStats[i].tasks[j].slots = NULL;
            g_latencyStats[i].tasks[j].cur = 0;
        }
        free(g_latencyStats[i].tasks);
        g_latencyStats[i].tasks = NULL;
    }

    free(g_latencyStats);
    g_latencyStats = NULL;
}

static inline uint64_t GetCntFrq(void)
{
    uint64_t frq;
    asm volatile("mrs %0, cntfrq_el0" : "=r"(frq));
    return frq;
}

int LatencyInit(void)
{
    uint32_t maxFd = g_hlcConfig->maxSystemFd;

    if (g_latencyStats != NULL) {
        HLC_LOG_INFO("Latency module is already initialized.");
        return HLC_OK;
    }

    g_cntFrq = GetCntFrq();

    g_latencyStats = (LatencyFdStat *)malloc(maxFd * sizeof(LatencyFdStat));
    if (g_latencyStats == NULL) {
        HLC_LOG_ERROR("Failed to malloc g_latencyStats during init. errno=%d", errno);
        return HLC_ERR;
    }
    errno_t err = memset_s(g_latencyStats, maxFd * sizeof(LatencyFdStat), 0, maxFd * sizeof(LatencyFdStat));
    if (err != EOK) {
        HLC_LOG_ERROR("Failed to initialize latency stats. errno=%d", err);
        free(g_latencyStats);
        g_latencyStats = NULL;
        return HLC_ERR;
    }
    return HLC_OK;
}

void LatencyDestroy(void)
{
    FreeStats();
    g_cntFrq = 0;
}

RETURN_CODE InitFdStats(int32_t fd)
{
    int32_t maxFd = (int32_t)g_hlcConfig->maxSystemFd;
    uint32_t latencyMaxNum = g_hlcConfig->latencyStatNum;

    if (fd < 0 || fd >= maxFd) {
        HLC_LOG_ERROR("Invalid fd=%d", fd);
        return HLC_ERR;
    }

    if (g_latencyStats[fd].tasks) {
        HLC_LOG_INFO("The latency stat of fd(%d) already init", fd);
        return HLC_OK;
    }

    g_latencyStats[fd].tasks = (LatencyTaskStat *)malloc(LATENCY_TASK_TYPE_NUM * sizeof(LatencyTaskStat));
    if (g_latencyStats[fd].tasks == NULL) {
        HLC_LOG_ERROR("Failed to malloc g_latencyStats second index during init. errno=%d", errno);
        FreeStats();
        return HLC_ERR;
    }
    for (uint32_t j = 0; j < LATENCY_TASK_TYPE_NUM; j++) {
        uint32_t slotSize = LATENCY_TYPE_ATTR[j].runTimeSlotSize ? LATENCY_TYPE_ATTR[j].runTimeSlotSize : latencyMaxNum;

        g_latencyStats[fd].tasks[j].slots = (LatencyStatSlot *)malloc(latencyMaxNum * sizeof(LatencyStatSlot));
        if (g_latencyStats[fd].tasks[j].slots == NULL) {
            HLC_LOG_ERROR("Failed to malloc g_latencyStats slot during init. errno=%d", errno);
            FreeStats();
            return HLC_ERR;
        }
        errno_t err = memset_s(g_latencyStats[fd].tasks[j].slots, slotSize * sizeof(LatencyStatSlot),
            0, slotSize * sizeof(LatencyStatSlot));
        if (err != EOK) {
            HLC_LOG_ERROR("Failed to initialize latency slots. errno=%d", err);
            FreeStats();
            return HLC_ERR;
        }
        g_latencyStats[fd].tasks[j].cur = 0;
        g_latencyStats[fd].tasks[j].capacity = latencyMaxNum;
    }
    return HLC_OK;
}

RETURN_CODE EnlargeFdStats(uint32_t fd, LatencyTaskType type, uint32_t size)
{
    if (UNLIKELY(LATENCY_TYPE_ATTR[type].variableSize == 0)) {
        HLC_LOG_ERROR("Enlarging %s's stat table is not supported. fd=%d", LATENCY_TYPE_ATTR[type].name, fd);
        return HLC_ERR;
    }

    LatencyTaskStat *task = &g_latencyStats[fd].tasks[type];
    FREE_PTR(task->slots);

    task->slots = calloc(size, sizeof(LatencyStatSlot));
    if (task->slots == NULL) {
        HLC_LOG_ERROR("Failed to allocate new space for fd:%d task:%s, size:%d.", fd,
            LATENCY_TYPE_ATTR[type].name, size);
        return HLC_ERR;
    }
    task->cur = 0;
    task->capacity = size;
    return HLC_OK;
}

RETURN_CODE DestroyFdStats(int32_t fd)
{
    if (fd < 0) {
        HLC_LOG_ERROR("Invalid fd=%d", fd);
        return HLC_ERR;
    }

    if (!g_latencyStats[fd].tasks) {
        HLC_LOG_INFO("The latency stat of fd(%d) already destroyed", fd);
        return HLC_OK;
    }

    for (uint32_t i = 0; i < LATENCY_TASK_TYPE_NUM; i++) {
        if (!g_latencyStats[fd].tasks[i].slots) {
            continue;
        }
        free(g_latencyStats[fd].tasks[i].slots);
        g_latencyStats[fd].tasks[i].slots = NULL;
        g_latencyStats[fd].tasks[i].cur = 0;
    }
    free(g_latencyStats[fd].tasks);
    g_latencyStats[fd].tasks = NULL;
    return HLC_OK;
}

uint64_t LatencyFetchByPercentile(const LatencyTaskType type, const float percentile, const uint32_t fd)
{
    if (type < 0 || type > LATENCY_TASK_TYPE_NUM) {
        HLC_LOG_ERROR("Task type is incorrect type=%d", type);
        return 0;
    }

    uint32_t maxFd = g_hlcConfig->maxSystemFd;
    if (fd >= maxFd) {
        HLC_LOG_ERROR("Wrong fd num=%d", fd);
        return 0;
    }

    if (!g_latencyStats[fd].tasks) {
        return 0;
    }

    uint32_t ret = SortSlots(g_latencyStats[fd].tasks[type].slots);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Sort task slots failed. fd(%d) task(%s)", fd, LATENCY_TYPE_ATTR[type].name);
        return 0;
    }
    uint32_t slots = GetTotalSlotsNum(g_latencyStats[fd].tasks[type].slots);
    uint32_t position = (uint32_t)((double)slots * percentile);
    return g_latencyStats[fd].tasks[type].slots[position].latency;
}

uint64_t LatencyFetchAvg(const LatencyTaskType type, const uint32_t fd)
{
    uint32_t maxFd = g_hlcConfig->maxSystemFd;
    if (fd >= maxFd) {
        HLC_LOG_ERROR("Wrong fd num=%d", fd);
        return 0;
    }
    if (!g_latencyStats[fd].tasks) {
        return 0;
    }

    uint32_t latencyMaxNum = g_hlcConfig->latencyStatNum;
    uint32_t count = 0;
    uint64_t sum = 0;
    for (uint32_t k = 0; k < latencyMaxNum; k++) {
        LatencyStatSlot *slot = &g_latencyStats[fd].tasks[type].slots[k];
        count = slot->latency > 0 ? count + 1 : count;
        sum = slot->latency > 0 ? sum + slot->latency : sum;
    }
    return (count == 0) ? 0 : (sum / count);
}

uint64_t LatencyPeek(const LatencyTaskType type, const uint32_t fd)
{
    uint32_t maxFd = g_hlcConfig->maxSystemFd;
    if (fd >= maxFd) {
        HLC_LOG_ERROR("Wrong fd num=%d", fd);
        return 0;
    }
    if (!g_latencyStats[fd].tasks) {
        return 0;
    }

    return g_latencyStats[fd].tasks[type].slots[0].latency;
}

LatencyStatSlot *LatencyPopFullData(const LatencyTaskType type, const uint32_t fd, uint32_t *size)
{
    LatencyTaskStat *task = &g_latencyStats[fd].tasks[type];
    LatencyStatSlot *newSlots = calloc(task->capacity, sizeof(LatencyStatSlot));
    if (UNLIKELY(newSlots == NULL)) {
        HLC_LOG_ERROR("Failed to create space for new slots. errno=%d.", errno);
        return NULL;
    }

    LatencyStatSlot *oldSlot = task->slots;
    task->slots = newSlots;
    task->cur = 0;
    *size = task->capacity;
    return oldSlot;
}