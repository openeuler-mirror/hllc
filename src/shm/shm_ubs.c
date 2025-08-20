/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/
#include <stdlib.h>
#include <assert.h>
#include <errno.h>
#include "log.h"
#include "common.h"
#include "shm_def.h"
#include "ubs_mem.h"
#include "shm_ubs.h"

#define SHM_RIGHT_MODE 0666

RETURN_CODE UbsShmLocalMalloc(SHM *shm)
{
    ubsmem_regions_t regions = {0};
    int ret = ubsmem_lookup_regions(&regions);
    if (ret != UBSM_OK || regions.region[0].host_num <= 0) { // [ubs] region的host_num
        HLC_LOG_ERROR("Ubs lookup share region failed, ret=%d, region.num=%d.", ret, regions.region[0].host_num);
        return SHM_ERR;
    }
    // [ubs] region name存在问题
    ret = ubsmem_shmem_allocate("regions.region[0].name", shm->name, shm->len, SHM_RIGHT_MODE, UBSM_FLAG_NONCACHE);
    if (ret == UBSM_ERR_ALREADY_EXIST) {
        HLC_LOG_ERROR("Ubs create shm name=\"%s\" failed, shm exists, ret=%d.", shm->name, ret);
        return SHM_ERR_EXIST;
    } else if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs create shm name=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }

    ret = ubsmem_shmem_map(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED, shm->name, 0, (void**)&(shm->addr));
    if (ret != UBSM_OK) {
        ret = errno;
        HLC_LOG_ERROR("Ubs map shm=\"%s\" failed, ret=%d.", shm->name, ret);

        // 调用free
        // 要保证能够强制删除
        ubsmem_shmem_deallocate(shm->name);
        return SHM_ERR;
    }

    // 通过MXE获取memid
    shm->memid = 1; // 暂时打桩
    HLC_LOG_INFO("Ubs malloc local shm=\"%s\" length=%ld memid=%lu success.", shm->name, shm->len, shm->memid);
    return HLC_OK;
}

RETURN_CODE UbsShmLocalFree(SHM *shm)
{
    // unmap
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Ubs input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = ubsmem_shmem_unmap(shm->addr, shm->len);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret);
        return SHM_ERR;
    }

    // free
    ret = ubsmem_shmem_deallocate(shm->name);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs delete shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Ubs free local shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbsShmRemoteMalloc(SHM *shm)
{
    int ret = ubsmem_shmem_map(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED, shm->name, 0, (void**)&(shm->addr));
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs map Shm=\"%s\" failed, ret=%d.", shm->name, errno);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Ubs malloc remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbsShmRemoteFree(SHM *shm)
{
    // unmap
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Ubs input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = ubsmem_shmem_unmap(shm->addr, shm->len);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Ubs free Remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}