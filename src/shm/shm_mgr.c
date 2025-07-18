/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "common.h"
#include "log.h"
#include "shm_ub.h"
#include "shm_mgr.h"

static SHM_TYPE g_shmType;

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

    if (shm->len < SHM_ALLOC_UNIT_SIZE || (shm->len & (SHM_ALLOC_UNIT_SIZE - 1)) != 0) {
        HLC_LOG_ERROR("Shm length=%ld need to be (1..n) * 2MB.", shm->len);
        return false;
    }

    return true;
}

RETURN_CODE ShmMgrInit()
{
    g_shmType = SHM_TYPE_UB;
    // 从配置模块加载配置
    HLC_LOG_INFO("shm mgr init success, shm type=%d.", g_shmType);
    return HLC_OK;
}

void SetShmType(SHM_TYPE type)
{
    g_shmType = type;
}

RETURN_CODE ShmLocalMalloc(SHM *shm)
{
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        return SHM_ERR_INPUT_INVALID;
    }

    switch (g_shmType) {
        case SHM_TYPE_UB:
            return UbShmLocalMalloc(shm);
        default:
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }

    return SHM_ERR;
}

RETURN_CODE ShmLocalFree(SHM *shm)
{
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        return SHM_ERR_INPUT_INVALID;
    }

    switch (g_shmType) {
        case SHM_TYPE_UB:
            return UbShmLocalFree(shm);
        default:
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }

    return SHM_ERR;
}

RETURN_CODE ShmRemoteMalloc(SHM *shm)
{
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        return SHM_ERR_INPUT_INVALID;
    }

    switch (g_shmType) {
        case SHM_TYPE_UB:
            return UbShmRemoteMalloc(shm);
        default:
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }

    return SHM_ERR;
}

RETURN_CODE ShmRemoteFree(SHM *shm)
{
    if (UNLIKELY(!CheckInputShmParam(shm))) {
        HLC_LOG_ERROR("Input param shm is invalid.");
        return SHM_ERR_INPUT_INVALID;
    }

    switch (g_shmType) {
        case SHM_TYPE_UB:
            return UbShmRemoteFree(shm);
        default:
            HLC_LOG_ERROR("Unsupported shm type."); // can not run here
    }

    return SHM_ERR;
}