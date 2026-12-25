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

#include "common.h"
#include <errno.h>
#include <pthread.h>
#include "securec.h"
#include "latency.h"
#include "hlc_config.h"
#include "latency_util.h"
#include "thread_lock.h"
#include "latency_mgr.h"

LatencyFdStat *g_latencyStats = NULL;
uint64_t g_cntFrq = 0;
static uint32_t GetTotalSlotsNum(const LatencyStatSlot *slots, uint32_t cap)
{
    if (!slots) {
        return 0;
    }
    uint32_t count = 0;
    for (uint32_t i = 0; i < cap; i++) {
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
STATIC uint32_t SortSlots(LatencyStatSlot *slots, uint32_t cap)
{
    for (int64_t i = 1; i < (int64_t)cap; i++) {
        LatencyStatSlot tmp = {0};
        LatencySlotCopy(&tmp, slots + i);
        int64_t j = i - 1;
        uint8_t greater = !(slots[j].latency) || (tmp.latency != 0 && slots[j].latency > tmp.latency);
        while (j >= 0 && greater) {
            LatencySlotCopy(slots + (j + 1), slots + j);
            j--;
            greater = (j >= 0) && (!(slots[j].latency) || (tmp.latency != 0 && slots[j].latency > tmp.latency));
        }
        LatencySlotCopy(slots + j + 1, &tmp);
    }
    return HLC_OK;
}

STATIC void FreeFdStats(uint32_t fd)
{
    if (UNLIKELY(fd >= g_hlcConfig->maxSystemFd)) {
        HLC_LOG_ERROR("Invalid fd num.");
        return;
    }

    if (!g_latencyStats[fd].tasks) {
        return;
    }

    for (uint32_t j = 0; j < LATENCY_TASK_TYPE_NUM; j++) {
        if (!g_latencyStats[fd].tasks[j].slots) {
            continue;
        }
        FREE_PTR(g_latencyStats[fd].tasks[j].slots);
        g_latencyStats[fd].tasks[j].cur = 0;
    }
    FREE_PTR(g_latencyStats[fd].tasks);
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
    for (uint32_t fd = 0; fd < maxFd; fd++) {
        int rc = pthread_mutex_init(&g_latencyStats[fd].fdLock, NULL);
        if (UNLIKELY(rc != 0)) {
            HLC_LOG_ERROR("Failed to init fd stats lock. fd=%u, rc=%d, err=%s.", fd, rc, HLC_STRERROR(rc));
            /* 回滚：销毁已初始化的锁，释放数组，恢复未初始化状态 */
            for (uint32_t i = 0; i < fd; i++) {
                (void)pthread_mutex_destroy(&g_latencyStats[i].fdLock);
            }
            free(g_latencyStats);
            g_latencyStats = NULL;
            return HLC_ERR;
        }
    }

    HLC_LOG_INFO("Init hlc latency module success.");
    return HLC_OK;
}

void LatencyDestroy(void)
{
    for (uint32_t fd = 0; fd < g_hlcConfig->maxSystemFd; fd++) {
        FreeFdStats(fd);
        (void)pthread_mutex_destroy(&g_latencyStats[fd].fdLock);
    }
    FREE_PTR(g_latencyStats);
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
    LOCK_GUARD(g_latencyStats[fd].fdLock);
    if (g_latencyStats[fd].tasks) {
        return HLC_OK;
    }

    g_latencyStats[fd].tasks = (LatencyTaskStat *)malloc(LATENCY_TASK_TYPE_NUM * sizeof(LatencyTaskStat));
    if (g_latencyStats[fd].tasks == NULL) {
        HLC_LOG_ERROR("Failed to malloc g_latencyStats second index during init. errno=%d", errno);
        FreeFdStats((uint32_t)fd);
        return HLC_ERR;
    }
    for (uint32_t j = 0; j < LATENCY_TASK_TYPE_NUM; j++) {
        uint32_t slotSize = LATENCY_TYPE_ATTR[j].runtimeSlotSize ? LATENCY_TYPE_ATTR[j].runtimeSlotSize : latencyMaxNum;

        g_latencyStats[fd].tasks[j].slots = (LatencyStatSlot *)malloc(slotSize * sizeof(LatencyStatSlot));
        if (g_latencyStats[fd].tasks[j].slots == NULL) {
            HLC_LOG_ERROR("Failed to malloc g_latencyStats slot during init. errno=%d", errno);
            FreeFdStats((uint32_t)fd);
            return HLC_ERR;
        }
        errno_t err = memset_s(g_latencyStats[fd].tasks[j].slots, slotSize * sizeof(LatencyStatSlot),
            0, slotSize * sizeof(LatencyStatSlot));
        if (err != EOK) {
            HLC_LOG_ERROR("Failed to initialize latency slots. errno=%d", err);
            FreeFdStats((uint32_t)fd);
            return HLC_ERR;
        }
        g_latencyStats[fd].tasks[j].cur = 0;
        g_latencyStats[fd].tasks[j].capacity = slotSize;
    }
    return HLC_OK;
}

RETURN_CODE EnlargeFdStats(uint32_t fd, LatencyTaskType type, uint32_t size)
{
    if (UNLIKELY(fd >= g_hlcConfig->maxSystemFd)) {
        HLC_LOG_ERROR("Invalid fd=%u, exceeds max system fd=%u.", fd, g_hlcConfig->maxSystemFd);
        return HLC_ERR;
    }
    if (UNLIKELY(type >= LATENCY_TASK_TYPE_NUM)) {
        HLC_LOG_ERROR("Invalid task type=%u.", type);
        return HLC_ERR;
    }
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
    if (fd < 0 || (uint32_t)fd >= g_hlcConfig->maxSystemFd) {
        HLC_LOG_ERROR("Invalid fd=%d", fd);
        return HLC_ERR;
    }

    LOCK_GUARD(g_latencyStats[fd].fdLock);
    FreeFdStats((uint32_t)fd);
    return HLC_OK;
}

RETURN_CODE LatencyFetchByPercentile(LatencyStatSlot *slots, const uint32_t cap, LatencyPercentileData *data)
{
    if (slots == NULL) {
        HLC_LOG_ERROR("The slot is null");
        return HLC_ERR;
    }

    uint32_t ret = SortSlots(slots, cap);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Sort task slots failed.");
        return ret;
    }

    uint32_t num = GetTotalSlotsNum(slots, cap);
    data->p50 = slots[(uint32_t)(num * P50)].latency;
    data->p90 = slots[(uint32_t)(num * P90)].latency;
    data->p95 = slots[(uint32_t)(num * P95)].latency;
    data->p99 = slots[(uint32_t)(num * P99)].latency;

    return HLC_OK;
}

uint64_t LatencyFetchAvg(LatencyStatSlot *slots, const uint32_t cap)
{
    if (slots == NULL) {
        HLC_LOG_ERROR("The slot is null");
        return 0;
    }

    uint32_t count = 0;
    uint64_t sum = 0;
    for (uint32_t k = 0; k < cap; k++) {
        LatencyStatSlot *slot = &slots[k];
        count = slot->latency > 0 ? count + 1 : count;
        sum = slot->latency > 0 ? sum + slot->latency : sum;
    }
    return (count == 0) ? 0 : (sum / count);
}

uint64_t LatencyPeek(const LatencyStatSlot *slots)
{
    if (slots == NULL) {
        HLC_LOG_ERROR("The slot is null");
        return 0;
    }
    return slots[0].latency;
}
uint64_t LatencyPeekByType(const uint32_t type, const uint32_t fd)
{
    if (type >= LATENCY_TASK_TYPE_NUM) {
        HLC_LOG_ERROR("The latency task type=%u is out of range.", type);
        return 0;
    }
    if (fd >= g_hlcConfig->maxSystemFd) {
        HLC_LOG_ERROR("The fd=%u exceeds the system's max fd=%u.", fd, g_hlcConfig->maxSystemFd);
        return 0;
    }

    LOCK_GUARD(g_latencyStats[fd].fdLock);
    if (g_latencyStats[fd].tasks == NULL) {
        HLC_LOG_ERROR("The fd=%u's latency stat is not initialized.", fd);
        return 0;
    }

    return g_latencyStats[fd].tasks[type].slots[0].latency;
}
/* 取走当前统计窗口的快照副本。
 *
 * 旧实现把 task->slots 整个换出交给调用方、调用方打印完 free，而数据面 LatencyEnd 是无锁
 * 写 slots 的（热路径不能加锁）。换出与打印之间存在窗口，业务线程仍会写旧 slots → UAF 写。
 *
 * 现改为：数据面的 slots 永远只由本模块持有并复用，这里在 fdLock 内 memcpy 出一份副本返回，
 * 调用方只读副本并 free 副本。代价是每次取数多一次内存拷贝（统计定时器周期级，非热路径），
 * 换来数据面完全无锁且无生命周期依赖。 */
LatencyStatSlot *LatencyPopFullData(const LatencyTaskType type, const uint32_t fd, uint32_t *size)
{
    if (size == NULL) {
        return NULL;
    }
    *size = 0;
    if (UNLIKELY(g_latencyStats == NULL || g_hlcConfig == NULL || fd >= g_hlcConfig->maxSystemFd)) {
        HLC_LOG_ERROR("fd=%u exceeds max system fd.", fd);
        return NULL;
    }
    LOCK_GUARD(g_latencyStats[fd].fdLock);
    if (g_latencyStats[fd].tasks == NULL) {
        return NULL;
    }

    LatencyTaskStat *task = &g_latencyStats[fd].tasks[type];
    if (UNLIKELY(task->slots == NULL || task->capacity == 0)) {
        return NULL;
    }

    LatencyStatSlot *snapshot = calloc(task->capacity, sizeof(LatencyStatSlot));
    if (UNLIKELY(snapshot == NULL)) {
        HLC_LOG_ERROR("Failed to create latency snapshot. errno=%d.", errno);
        return NULL;
    }
    /* 数据面可能正在写 slots[cur]，读到的是"某个时刻"的值，对统计而言可接受；
     * 关键是副本独立于数据面缓冲区，调用方 free 副本不会影响 LatencyEnd。 */
    (void)memcpy_s(snapshot, task->capacity * sizeof(LatencyStatSlot),
        task->slots, task->capacity * sizeof(LatencyStatSlot));

    /* 保持原语义：取走后开启新的统计窗口（旧实现靠换入全新 calloc 缓冲区达到同样效果）。
     * 清零期间数据面的并发写可能丢失，与原实现一致。 */
    (void)memset_s(task->slots, task->capacity * sizeof(LatencyStatSlot), 0,
        task->capacity * sizeof(LatencyStatSlot));
    task->cur = 0;
    *size = task->capacity;
    return snapshot;
}

