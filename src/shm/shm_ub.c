/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/
#include <stdlib.h>
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdbool.h>
#include <sys/types.h>
#include <dlfcn.h>
#include "hlc_config.h"
#include "log.h"
#include "common.h"
#include "rack_mem_def.h"
#ifdef UT
// UT中使用dynamic link的方式加载so验证
#include "rack_mem_shm.h"
#endif
#include "shm_def.h"
#include "shm_ub.h"

#ifndef UT
#define HLC_MK_UB(ret, fn, args) ret (*fn) args = NULL
#include "declare_shm_ub.h.tmpl"
#endif

#ifdef NEW_RACK_SHM
static int AquireFlagIfWrDelayComp(const int flag)
{
    if (g_hlcConfig == NULL || g_hlcConfig->shmWrDelayComp == 0) {
        return flag;
    }
    return flag | MEM_FLAG_WR_DELAY_COMP;
}
#endif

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

#ifdef NEW_RACK_SHM
    int affinity[MEM_TOPOLOGY_MAX_HOSTS] = {0}; // 当前为全域共享，后续按需修改
    for (int i = 0; i < MEM_TOPOLOGY_MAX_HOSTS; i++) {
        affinity[i] = 1;
    }
    ret = RackMemShmCreate(shm->name, shm->len, baseNid, &regions.region[0], affinity);
#else
    ret = RackMemShmCreate(shm->name, shm->len, baseNid, &regions.region[0]);
#endif
do {
    if (ret == E_CODE_RESOURCE_EXIST) {
        if (RackMemShmDelete(shm->name) != HOK) {
            HLC_LOG_ERROR("Create Shm name=\"%s\" failed, shm exists, ret=%d.", shm->name, ret);
            return SHM_ERR_EXIST;
        }
        HLC_LOG_INFO("Delete Shm name=\"%s\" success, try to recreate.", shm->name);
        #ifdef NEW_RACK_SHM
            ret = RackMemShmCreate(shm->name, shm->len, baseNid, &regions.region[0], affinity);
        #else
            ret = RackMemShmCreate(shm->name, shm->len, baseNid, &regions.region[0]);
        #endif
        if (ret != HOK) {
            HLC_LOG_ERROR("Recreate Shm name=\"%s\" failed, ret=%d.", shm->name, ret);
            return SHM_ERR;
        }
    } else if (ret == E_CODE_INVALID_PAR) {
        HLC_LOG_ERROR("Failed to create shm. name=%s, shm len=%lu, baseNid=%s.", shm->name, shm->len, baseNid);
        return SHM_ERR_INPUT_INVALID;
    } else if (ret != HOK) {
        HLC_LOG_ERROR("Create Shm name=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }
} while (0);
#ifdef NEW_RACK_SHM
    shm->addr = (uint8_t*)RackMemShmMmap(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED,
        AquireFlagIfWrDelayComp(0), shm->name, 0);
#else
    shm->addr = (uint8_t*)RackMemShmMmap(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED, shm->name, 0);
#endif
    if (shm->addr == NULL) {
        ret = errno;
        HLC_LOG_ERROR("Map Shm=\"%s\" failed, ret=%d.", shm->name, ret);

        // 调用free
        // 要保证能够强制删除
        if (RackMemShmDelete(shm->name) != HOK) {
            HLC_LOG_ERROR("Delete Shm name=\"%s\" failed, ret=%d.", shm->name, errno);
        }
        return SHM_ERR;
    }

    // 通过MXE获取memid
    shm->memid = 1; // 暂时打桩

    HLC_LOG_INFO("Malloc Local shm=\"%s\" length=%ld memid=%lu success.", shm->name, shm->len, shm->memid);
    return HLC_OK;
    // map
}

RETURN_CODE UbShmMunmap(SHM *shm)
{
    // unmap
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Ub input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = RackMemShmUnmmap(shm->addr, shm->len);
    if (ret != HOK) {
        HLC_LOG_ERROR("Ub unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Ub unmap shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbShmFree(SHM *shm)
{
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Ub input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    // free
    int ret = RackMemShmDelete(shm->name);
    if (ret != HOK) {
        if (ret == E_CODE_RESOURCE_ATTACHED) {
            HLC_LOG_ERROR_LIMIT("Ub free shm=\"%s\" failed, resource attached=%d.", shm->name, ret);
            return SHM_ERR_RESOURCE_ATTACHED;
        }
        HLC_LOG_ERROR("Ub free shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }
    shm->addr = NULL;
    HLC_LOG_INFO("Ub free shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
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
        HLC_LOG_ERROR("Unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret); // 不返回
    }

    // free
    ret = RackMemShmDelete(shm->name);
    if (ret != HOK) {
        if (ret == E_CODE_RESOURCE_ATTACHED) {
            HLC_LOG_ERROR_LIMIT("Delete shm=\"%s\" failed, resource attached=%d.", shm->name, ret);
            return SHM_ERR_RESOURCE_ATTACHED;
        }
        HLC_LOG_ERROR("Delete shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }
    shm->addr = NULL;
    HLC_LOG_INFO("Free Local shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbShmRemoteMalloc(SHM *shm)
{
#ifdef NEW_RACK_SHM
    shm->addr = (uint8_t*)RackMemShmMmap(NULL, shm->len, PROT_WRITE, MAP_SHARED,
        AquireFlagIfWrDelayComp(MEM_FLAG_ONLY_IMPORT_NONCACHE), shm->name, 0); // 此处是否要接力读写
#else
    shm->addr = (uint8_t*)RackMemShmMmap(NULL, shm->len, PROT_WRITE, MAP_SHARED, shm->name, 0);
#endif
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Map Shm=\"%s\" failed, ret=%d.", shm->name, errno);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Malloc remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbShmLocalMmap(SHM *shm, int prot)
{
/* LOCAL ONLY */
#ifdef NEW_RACK_SHM
    shm->addr = (uint8_t*)RackMemShmMmap(NULL, shm->len, prot, MAP_SHARED,
        MEM_FLAG_WR_DELAY_COMP, shm->name, 0);
#else
    shm->addr = (uint8_t*)RackMemShmMmap(NULL, shm->len, prot, MAP_SHARED, shm->name, 0);
#endif
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Map Shm=\"%s\" failed, ret=%d.", shm->name, errno);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Map remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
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

RETURN_CODE UbShmInterfacesLoad(void)
{
#ifndef UT
    const char *memfabricLocation = "/usr/local/softbus/ctrlbus/lib/libmemfabric_client.so";
    void *dlhandler = dlopen(memfabricLocation, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE | HLC_DLOPEN_DEEPBIND);
    if (dlhandler == NULL) {
        HLC_LOG_ERROR("Dlopen libmemfabric_client.so in \"%s\" failed, error:%s.", memfabricLocation, dlerror());
        return HLC_ERR;
    }

#define HLC_MK_UB_OPTIONAL(ret, fn, args)                                            \
    do {                                                                             \
        fn = dlsym(dlhandler, #fn);                                                  \
    } while (0)

#define HLC_MK_UB(ret, fn, args)                                                      \
    do {                                                                              \
        if ((fn) != NULL) {                                                           \
            break;                                                                    \
        }                                                                             \
        HLC_MK_UB_OPTIONAL(ret, fn, args);                                            \
        if ((fn) == NULL) {                                                           \
            HLC_LOG_ERROR("Fail load rack_mem func \"%s\" error:%s", #fn, dlerror()); \
            (void)dlclose(dlhandler);                                                       \
            dlhandler = NULL;                                                         \
            return HLC_ERR;                                                           \
        }                                                                             \
    } while (0)
#include "declare_shm_ub.h.tmpl"

    (void)dlclose(dlhandler);
    dlhandler = NULL;
#endif
    return HLC_OK;
}