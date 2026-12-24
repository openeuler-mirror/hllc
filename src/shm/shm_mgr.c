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

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "securec.h"
#include "common.h"
#include "log.h"
#include "hlc_config.h"
#include "latency_mgr.h"
#include "shm_ipc.h"
#include "shm_ubs.h"
#include "shm_mgr.h"
#include "ubr_trx.h"

static SHM_TYPE g_shmType;

// 共享内存最大分配长度，与配置 dataQueueSize 上限对齐(128MB)
#define SHM_MAX_ALLOC_UNIT (((size_t)DATA_QUEUE_MAX_SIZE) * 1024 * 1024)

static bool CheckInputShmParam(SHM *shm)
{
    if (shm == NULL) {
        HLC_LOG_ERROR("Input Param shm is NULL.");
        return false;
    }

    size_t nameLen = strlen(shm->name);
    if (nameLen <= 0 || nameLen > SHM_MAX_NAME_LEN) {
        HLC_LOG_ERROR("Shm name=\"%s\", length=%ld, which is not between 1 and %d.", shm->name, nameLen,
            SHM_MAX_NAME_LEN);
        return false;
    }

    if (shm->len <= 0) {
        HLC_LOG_ERROR("Shm length=%ld is invalid.", shm->len);
        return false;
    }

    if (shm->len < SHM_ALLOC_UNIT_SIZE || (shm->len & (SHM_ALLOC_UNIT_SIZE - 1)) != 0 ||
        shm->len > DATA_QUEUE_MAX_SIZE * MB_TO_BYTE) {
        HLC_LOG_ERROR("Shm length=%ld need to be (1..n) * 4MB and not exceed 1GB.", shm->len);
        return false;
    }

    if (shm->len > SHM_MAX_ALLOC_UNIT) {
        HLC_LOG_ERROR("Shm length=%ld exceeds the maximum %ld, reject to avoid resource exhaustion.",
            shm->len, (long)SHM_MAX_ALLOC_UNIT);
        return false;
    }

    return true;
}

static inline void ShmLatencyEnd(SHM *shm, LatencyTaskType type, uint64_t start)
{
    if (UNLIKELY(g_latencyStats == NULL || shm == NULL || g_hlcConfig == NULL ||
        shm->fd >= g_hlcConfig->maxSystemFd || (uint32_t)type >= LATENCY_TASK_TYPE_NUM ||
        g_latencyStats[shm->fd].tasks == NULL ||
        g_latencyStats[shm->fd].tasks[type].slots == NULL)) {
        return; // no log here, no lat stat here
    }

    LatencyEnd(shm->fd, type, start);
}

RETURN_CODE ShmMgrInit(void)
{
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Get Shm module's config failed, config is NULL.");
        return HLC_ERR;
    }

    if (UNLIKELY(g_hlcConfig->shmType >= (uint32_t)SHM_TYPE_UNSUPPORT)) {
        HLC_LOG_ERROR("Shm type config=%d is not supported.", g_hlcConfig->shmType);
        return HLC_ERR;
    }

    // RackMem(UB) 后端已废弃: 代码已移除, 此处显式拒绝, 避免启动后在各业务接口上延迟失败
    if (UNLIKELY(g_hlcConfig->shmType == (uint32_t)SHM_TYPE_UB)) {
        HLC_LOG_ERROR("Shm type 0 (RackMem/UB) is deprecated and has been removed, "
            "please configure shm_type=1 (IPC) or 2 (UBS).");
        return HLC_ERR;
    }

    g_shmType = (SHM_TYPE)g_hlcConfig->shmType;
    // 从配置模块加载配置
    // 初始化配置
    if (g_shmType == SHM_TYPE_UBS) {
        if (UbsShmInit() != HLC_OK) {
            HLC_LOG_ERROR("Init beiming ubs shm failed.");
            return HLC_ERR;
        }
    }

    HLC_LOG_INFO("Init shm mgr success, shm type=%u.", g_shmType);
    return HLC_OK;
}

void ShmMgrFini(void)
{
    // 当前只有UBS模式需要去初始化
    if (g_shmType == SHM_TYPE_UBS) {
        if (UbsShmFini() != HLC_OK) {
            HLC_LOG_ERROR("Fini beiming ubs shm failed.");
            return;
        }
    }
    HLC_LOG_INFO("Shm Mgr fini success, shm type=%d.", g_shmType);
}

void SetShmType(SHM_TYPE type)
{
    g_shmType = type;
}

RETURN_CODE ShmLocalMalloc(SHM *shm)
{
    uint64_t ts = LatencyStart();
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        ShmLatencyEnd(shm, SHM_LOCAL_MALLOC_LATENCY, ts);
        return SHM_ERR_INPUT_INVALID;
    }

    RETURN_CODE rc = HLC_OK;
    switch (g_shmType) {
        case SHM_TYPE_IPC:
            rc = IpcShmLocalMalloc(shm);
            break;
        case SHM_TYPE_UBS:
            rc = UbsShmLocalMalloc(shm);
            break;
        default:
            rc = SHM_ERR;
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }

    ShmLatencyEnd(shm, SHM_LOCAL_MALLOC_LATENCY, ts);
    return rc;
}

RETURN_CODE ShmLocalCalloc(SHM *shm)
{
    RETURN_CODE rc = ShmLocalMalloc(shm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Failed to alloc local shm.");
        return rc;
    }
    errno_t ret = memset_s(shm->addr, shm->len, 0, shm->len);
    if (UNLIKELY(ret != EOK)) {
        (void)ShmLocalFree(shm);
        HLC_LOG_ERROR("Failed to memset_s, ret=%d, errno=%d.", ret, errno);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE ShmLocalFree(SHM *shm)
{
    uint64_t ts = LatencyStart();
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        ShmLatencyEnd(shm, SHM_LOCAL_FREE_LATENCY, ts);
        return SHM_ERR_INPUT_INVALID;
    }

    RETURN_CODE rc = HLC_OK;
    switch (g_shmType) {
        case SHM_TYPE_IPC:
            rc = IpcShmLocalFree(shm);
            break;
        case SHM_TYPE_UBS:
            rc = UbsShmLocalFree(shm);
            break;
        default:
            rc = SHM_ERR;
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }

    ShmLatencyEnd(shm, SHM_LOCAL_FREE_LATENCY, ts);
    return rc;
}

RETURN_CODE ShmRemoteMalloc(SHM *shm)
{
    uint64_t ts = LatencyStart();
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        ShmLatencyEnd(shm, SHM_REMOTE_MALLOC_LATENCY, ts);
        return SHM_ERR_INPUT_INVALID;
    }

    RETURN_CODE rc = HLC_OK;
    switch (g_shmType) {
        case SHM_TYPE_IPC:
            rc = IpcShmRemoteMalloc(shm);
            break;
        case SHM_TYPE_UBS:
            rc = UbsShmRemoteMalloc(shm);
            break;
        default:
            rc = SHM_ERR;
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }

    ShmLatencyEnd(shm, SHM_REMOTE_MALLOC_LATENCY, ts);
    return rc;
}

RETURN_CODE ShmRemoteFree(SHM *shm)
{
    uint64_t ts = LatencyStart();
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        ShmLatencyEnd(shm, SHM_REMOTE_FREE_LATENCY, ts);
        return SHM_ERR_INPUT_INVALID;
    }

    RETURN_CODE rc = HLC_OK;
    switch (g_shmType) {
        case SHM_TYPE_IPC:
            rc = IpcShmRemoteFree(shm);
            break;
        case SHM_TYPE_UBS:
            rc = UbsShmRemoteFree(shm);
            break;
        default:
            rc = SHM_ERR;
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }

    ShmLatencyEnd(shm, SHM_REMOTE_FREE_LATENCY, ts);
    return rc;
}

RETURN_CODE ShmLocalMmap(SHM *shm, int prot)
{
    uint64_t t = LatencyStart();
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        ShmLatencyEnd(shm, SHM_MMAP_LATENCY, t);
        return SHM_ERR_INPUT_INVALID;
    }

    RETURN_CODE rc = HLC_OK;
    switch (g_shmType) {
        case SHM_TYPE_IPC:
            rc = IpcShmLocalMmap(shm, prot);
            break;
        case SHM_TYPE_UBS:
            rc = UbsShmLocalMmap(shm, prot);
            break;
        default:
            rc = SHM_ERR;
            HLC_LOG_ERROR("Unsupported shm type.");
    }
    ShmLatencyEnd(shm, SHM_MMAP_LATENCY, t);
    return rc;
}

RETURN_CODE ShmMunmap(SHM *shm)
{
    uint64_t ts = LatencyStart();
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        ShmLatencyEnd(shm, SHM_MUNMAP_LATENCY, ts);
        return SHM_ERR_INPUT_INVALID;
    }
 
    RETURN_CODE rc = HLC_OK;
    switch (g_shmType) {
        case SHM_TYPE_IPC:
            rc = IpcShmMunmap(shm);
            break;
        case SHM_TYPE_UBS:
            rc = UbsShmMunmap(shm);
            break;
        default:
            rc = SHM_ERR;
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }
 
    ShmLatencyEnd(shm, SHM_MUNMAP_LATENCY, ts);
    return rc;
}
 
RETURN_CODE ShmFree(SHM *shm)
{
    uint64_t ts = LatencyStart();
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        ShmLatencyEnd(shm, SHM_FREE_LATENCY, ts);
        return SHM_ERR_INPUT_INVALID;
    }
 
    RETURN_CODE rc = HLC_OK;
    switch (g_shmType) {
        case SHM_TYPE_IPC:
            rc = IpcShmFree(shm);
            break;
        case SHM_TYPE_UBS:
            rc = UbsShmFree(shm);
            break;
        default:
            rc = SHM_ERR;
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }
 
    ShmLatencyEnd(shm, SHM_FREE_LATENCY, ts);
    return rc;
}