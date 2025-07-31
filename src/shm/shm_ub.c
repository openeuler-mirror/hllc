/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdlib.h>
#include <assert.h>
#include <errno.h>
#include "log.h"
#include "common.h"
#include "rack_mem_shm.h"
#include "shm_def.h"
#include "shm_ub.h"

// Param check will be done by shm_mgr's interface, no check this file.
RETURN_CODE UbShmLocalMalloc(SHM *shm)
{
    // create
    const char* baseNid = "";
    SHMRegions regions = {0};
    // 需要验证ONE2ALL模式
    int ret = RackMemShmLookupShareRegions(baseNid, ONE2ALL_SHARE, &regions);
    if (ret != HOK || regions.region[0].num <= 0) {
        HLC_LOG_ERROR("Lookup share region failed, ret=%d, region.num=%d.", ret, regions.region[0].num);
        return SHM_ERR;
    }

    ret = RackMemShmCreate(shm->name, shm->len, baseNid, &regions.region[0]);
    if (ret == E_CODE_RESOURCE_EXIST) {
        HLC_LOG_ERROR("Create Shm name=\"%s\" failed, shm exists, ret=%d.", shm->name, ret);
        return SHM_ERR_EXIST;
    } else if (ret != HOK) {
        HLC_LOG_ERROR("Create Shm name=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }

    shm->addr = (uint8_t*)RackMemShmMmap(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED, shm->name, 0);
    if (shm->addr == NULL) {
        ret = errno;
        HLC_LOG_ERROR("Map Shm=\"%s\" failed, ret=%d.", shm->name, ret);

        // 调用free
        // 要保证能够强制删除
        UbShmLocalFree(shm);
        return SHM_ERR;
    }

    // 通过MXE获取memid
    shm->memid = 1; // 暂时打桩

    HLC_LOG_INFO("Malloc Local shm=\"%s\" length=%ld memid=%lu success.", shm->name, shm->len, shm->memid);
    return HLC_OK;
    // map
}

RETURN_CODE UbShmLocalFree(SHM *shm)
{
    // unmap
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = RackMemShmUnmmap(shm->addr, shm->len);
    if (ret != HOK) {
        HLC_LOG_ERROR("Unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret);
        return SHM_ERR;
    }

    // free
    ret = RackMemShmDelete(shm->name);
    if (ret != HOK) {
        HLC_LOG_ERROR("Delete shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Free Local shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbShmRemoteMalloc(SHM *shm)
{
    // map, 不给读权限
    shm->addr = (uint8_t*)RackMemShmMmap(NULL, shm->len, PROT_WRITE, MAP_SHARED, shm->name, 0);
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Map Shm=\"%s\" failed, ret=%d.", shm->name, errno);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Malloc remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbShmRemoteFree(SHM *shm)
{
    // unmap
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = RackMemShmUnmmap(shm->addr, shm->len);
    if (ret != HOK) {
        HLC_LOG_ERROR("Unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Free Remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}