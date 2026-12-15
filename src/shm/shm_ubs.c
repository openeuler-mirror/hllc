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
#include <stdlib.h>
#include <stdbool.h>
#include <unistd.h>
#include <assert.h>
#include <errno.h>
#include <dlfcn.h>
#include <time.h>
#include <sys/mman.h>
#include <timer_mgr.h>
#include <thread_lock.h>
#include <sched.h>
#include <numa.h>
#include "securec.h"
#include "hlc_config.h"
#include "log.h"
#include "common.h"
#include "shm_def.h"
#include "ubs_mem_def.h"
#ifdef UT
#include "ubs_mem.h"
#endif
#include "ub_event_cb.h"
#include "ubr_trx.h"
#include "ubr_mgr.h"
#include "udp_mcast.h"
#include "hlc_runtime.h"
#include "shm_ubs.h"

#include <ubs_engine.h>
#include <ubs_engine_mem.h>
#include <ubs_error.h>

#define UBSE_CLIENT_SONAME  "libubse-client.so.1"
#define UBSE_CLIENT_FALLBACK "/usr/lib64/libubse-client.so.1"
#ifndef UT
#define UBSE_DEFAULT_UDS_PATH "/var/run/ubse/ubse.sock"
#endif
#define SHM_RIGHT_MODE 0660  // 仅属主可读写，同组只读，收紧权限避免全局可写（CWE-276/732）
#define HLC_REGION_NAME_PREFIX "HlcONE2ALLRegion"

static RETURN_CODE UbsShmInterfacesLoad(void);
#ifndef UT
static RETURN_CODE UbsShmInterfacesLoadUbse(void);
#endif
static RETURN_CODE EnsureUbsShmReady(void);

/*
 * 惰性初始化守卫：确保首次使用共享内存前完成 ubsmem_initialize 等重操作。
 * 延迟初始化可避免 HlcInit 持锁期间触发 HCOM socket 劫持导致的循环依赖死锁。
 * 返回 true 表示 shm 已就绪，可继续后续操作；返回 false 表示初始化失败，调用方应返回 SHM_ERR。
 */
bool UbsShmReadyGuard(void)
{
    if (UNLIKELY(EnsureUbsShmReady() != HLC_OK)) {
        HLC_LOG_ERROR("EnsureUbsShmReady failed, shm not initialized.");
        return false;
    }
    return true;
}

char g_regionName[MAX_REGION_NAME_DESC_LENGTH] = {0};
ubsmem_region_attributes_t g_regionAttr = {0};
int g_shmTimerFd = 0;
static pid_t g_shmTimerOwnerPid = 0;
ShmList *g_shmList = NULL;
static volatile bool g_ubsShmReady = false;
static pthread_mutex_t g_ubsShmReadyLock = PTHREAD_MUTEX_INITIALIZER;

#ifndef UT
// 定义ubs相关接口, 同时解耦ubs相关so
#define HLC_MK_UBSM(ret, fn, args) ret (*fn) args = NULL
#include "declare_shm_ubs.h.tmpl"

static int32_t (*g_ubs_mem_shm_get)(const char *name, ubs_mem_shm_desc_t **shm_desc) = NULL;
static int32_t (*g_ubs_engine_client_initialize)(const char *uds_path) = NULL;
static bool g_ubsEngineInitialized = false;
static pthread_mutex_t g_ubsEngineInitLock = PTHREAD_MUTEX_INITIALIZER;
#endif

RETURN_CODE UbsShmInterfacesLoad(void)
{
#ifndef UT
    // dlmopen存在问题，使用dlopen在主命名空间加载ubs_mem相关的接口指针，隔离HCOM
    const char *ubsmSdkLocations[] = {
        "/usr/lib64/libubsm_sdk.so",
        "/usr/lib/aarch64-linux-gnu/libubsm_sdk.so",
        "/usr/local/ubs_mem/lib/libubsm_sdk.so",   /* 保留原路径兜底，不需要可删掉 */
    };
    void *dlhandler = NULL;
    const char *loadErr = NULL;

    for (size_t i = 0; i < sizeof(ubsmSdkLocations) / sizeof(ubsmSdkLocations[0]); i++) {
        dlhandler = dlopen(ubsmSdkLocations[i], RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE | HLC_DLOPEN_DEEPBIND);
        if (dlhandler != NULL) {
            HLC_LOG_INFO("Dlopen libubsm_sdk.so in \"%s\" success.", ubsmSdkLocations[i]);
            break;
        }
        loadErr = dlerror();
    }

    if (dlhandler == NULL) {
        HLC_LOG_ERROR("Dlopen libubsm_sdk.so failed in all candidate paths, last error:%s.",
                      loadErr ? loadErr : "unknown");
        return HLC_ERR;
    }

#define HLC_MK_UBSM_OPTIONAL(ret, fn, args)                                          \
    do {                                                                             \
        fn = dlsym(dlhandler, #fn);                                                  \
    } while (0)

#define HLC_MK_UBSM(ret, fn, args)                                                   \
    do {                                                                             \
        if ((fn) != NULL) {                                                          \
            break;                                                                   \
        }                                                                            \
        HLC_MK_UBSM_OPTIONAL(ret, fn, args);                                         \
        if ((fn) == NULL) {                                                          \
            HLC_LOG_ERROR("Fail load ubs_mem func \"%s\" error:%s", #fn, dlerror()); \
            (void)dlclose(dlhandler);                                                      \
            dlhandler = NULL;                                                        \
            return HLC_ERR;                                                          \
        }                                                                            \
    } while (0)
    #include "declare_shm_ubs.h.tmpl"

    (void)dlclose(dlhandler);
    dlhandler = NULL;

    RETURN_CODE ubseLoadRet = UbsShmInterfacesLoadUbse();
    if (ubseLoadRet != HLC_OK) {
        HLC_LOG_WARN("UbsShmInterfacesLoadUbse failed, liveness probe disabled.");
    }
#endif
    return HLC_OK;
}

#ifndef UT
static RETURN_CODE UbsShmInterfacesLoadUbse(void)
{
    const char *ubseClientLocations[] = {
        "/usr/lib64/libubse-client.so.1",
        UBSE_CLIENT_FALLBACK,
    };
    void *ubseHandler = NULL;
    const char *ubseLoadErr = NULL;
    for (size_t i = 0; i < sizeof(ubseClientLocations) / sizeof(ubseClientLocations[0]); i++) {
        ubseHandler = dlopen(ubseClientLocations[i], RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE | HLC_DLOPEN_DEEPBIND);
        if (ubseHandler != NULL) {
            HLC_LOG_INFO("Dlopen libubse-client.so.1 in \"%s\" success.", ubseClientLocations[i]);
            break;
        }
        ubseLoadErr = dlerror();
    }
    if (ubseHandler == NULL) {
        HLC_LOG_WARN("Dlopen libubse-client.so.1 failed in all candidate paths, last error:%s. "
                     "Liveness probe disabled.", ubseLoadErr ? ubseLoadErr : "unknown");
        return HLC_ERR;
    }
    g_ubs_mem_shm_get = (int32_t (*)(const char *, ubs_mem_shm_desc_t **))
        dlsym(ubseHandler, "ubs_mem_shm_get");
    g_ubs_engine_client_initialize = (int32_t (*)(const char *))
        dlsym(ubseHandler, "ubs_engine_client_initialize");
    if (g_ubs_mem_shm_get == NULL) {
        HLC_LOG_WARN("ubs_mem_shm_get not available in libubse-client, liveness probe disabled. "
                     "errno=%s", dlerror());
    }
    (void)dlclose(ubseHandler);
    ubseHandler = NULL;
    return HLC_OK;
}
#endif

static RETURN_CODE CompareUbsShmRegionAttr(const ubsmem_region_attributes_t *oldAttr,
    const ubsmem_region_attributes_t *newAttr)
{
    if (oldAttr == NULL || newAttr == NULL) {
        HLC_LOG_ERROR("Ubs region attr is null.");
        return HLC_ERR;
    }
    if (oldAttr->host_num != newAttr->host_num) {
        HLC_LOG_ERROR("Ubs region attr host_num changed, old=%d, new=%d.", oldAttr->host_num, newAttr->host_num);
        return HLC_ERR;
    }
    if (oldAttr->host_num > MAX_REGION_NODE_NUM) {
        HLC_LOG_ERROR("Ubs region attr host_num is out of range, host_num=%d.", oldAttr->host_num);
        return HLC_ERR;
    }

    for (int i = 0; i < oldAttr->host_num; i++) {
        if (oldAttr->hosts[i].affinity != newAttr->hosts[i].affinity) {
            HLC_LOG_ERROR("Ubs region attr host[%d] affinity changed, old=%d, new=%d.", i, oldAttr->hosts[i].affinity,
                newAttr->hosts[i].affinity);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

static RETURN_CODE UpdateUbsShmRegionAttr(void)
{
    int ret = HLC_OK;
    ret = ubsmem_destroy_region(g_regionName);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs destroy region failed, region_name=\"%s\", ret=%d.", g_regionName, ret);
        return HLC_ERR;
    }
    ret = ubsmem_create_region(g_regionName, 0, &g_regionAttr);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs update region failed, region_name=\"%s\",ret=%d.", g_regionName, ret);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE GetCurrentRegionAttr(ubsmem_region_attributes_t *regionAttr)
{
    ubsmem_regions_t regions = {0}; // 16 * (48 + 1) bytes, 约0.8k
    int ret = ubsmem_lookup_regions(&regions);
    if (ret != UBSM_OK || regions.region[0].host_num <= 0 ||
        regions.region[0].host_num > MAX_REGION_NODE_NUM) {
        HLC_LOG_ERROR("Ubs lookup share region failed, ret=%d, region.num=%d.", ret, regions.region[0].host_num);
        return HLC_ERR;
    }
    regionAttr->host_num = regions.region[0].host_num;
    for (int i = 0; i < regionAttr->host_num; i++) {
        ret = strcpy_s(regionAttr->hosts[i].host_name, MAX_HOST_NAME_DESC_LENGTH,
            regions.region[0].hosts[i].host_name);
        if (ret != EOK) {
            HLC_LOG_ERROR("Copy hostname failed, ret=%d.", ret);
            return HLC_ERR;
        }
        regionAttr->hosts[i].affinity = (strcmp(regionAttr->hosts[i].host_name, g_hlcConfig->hostname) == 0) ?
            true : false;
    }
    return HLC_OK;
}

static RETURN_CODE CreateUbsShmRegion(const char *regionName)
{
    int ret = snprintf_s(g_regionName, MAX_REGION_NAME_DESC_LENGTH, MAX_REGION_NAME_DESC_LENGTH - 1, "%s_%u",
        HLC_REGION_NAME_PREFIX, g_hlcConfig->nodeLocation);
    if (ret < 0) {
        HLC_LOG_ERROR("Snprintf_s region name failed, ret=%d.", ret);
        return HLC_ERR;
    }

    if (GetCurrentRegionAttr(&g_regionAttr) != HLC_OK) {
        HLC_LOG_ERROR("Get current region attr failed, region_name=\"%s\".", regionName);
        return HLC_ERR;
    }

    ret = ubsmem_create_region(regionName, 0, &g_regionAttr);
    if (ret == UBSM_ERR_ALREADY_EXIST) { // region存在，不重复创建
        ubsmem_region_desc_t regionDesc;
        if (ubsmem_lookup_region(regionName, &regionDesc) != UBSM_OK) {
            HLC_LOG_ERROR("Ubs lookup region failed, region_name=\"%s\".", regionName);
            return HLC_ERR;
        }
        // 比较old region和new region是否一致
        if (CompareUbsShmRegionAttr(&regionDesc.region_attr, &g_regionAttr) == HLC_OK) {
            HLC_LOG_WARN("Ubs region exists, region_name=\"%s\".", regionName);
            return HLC_OK;
        }
        return UpdateUbsShmRegionAttr();
    } else if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubsmem create region failed, ret=%d.", ret);
        return HLC_ERR;
    }

    return HLC_OK;
}

static uint64_t AquireFlagIfWrDelayComp(const uint64_t flag)
{
    if (g_hlcConfig == NULL || g_hlcConfig->shmWrDelayComp == 0) {
        return flag;
    }
    return flag | UBSM_FLAG_WR_DELAY_COMP;
}

static void HlcDlopenUbseClient(void)
{
    void *dlhandler = dlopen(UBSE_CLIENT_SONAME, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE | HLC_DLOPEN_DEEPBIND);
    if (dlhandler == NULL) {
        const char *soPath = getenv("HLC_UBSE_CLIENT_PATH");
        dlhandler = dlopen(soPath ? soPath : UBSE_CLIENT_FALLBACK,
                           RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE | HLC_DLOPEN_DEEPBIND);
    }
    if (dlhandler == NULL) {
        HLC_LOG_ERROR("preload libubse-client failed: %s", dlerror());
    }
}

static int GetAffinityNumaId(void)
{
    if (g_hlcConfig != NULL && g_hlcConfig->bindNuma >= 0) {
        return g_hlcConfig->bindNuma;
    }

    int mainCore = sched_getcpu();
    if (UNLIKELY(mainCore < 0)) {
        return -1;
    }
    int currentNode = numa_node_of_cpu(mainCore);
    return (currentNode < 0) ? -1 : currentNode;
}

static RETURN_CODE UbsShmMemAllocateWithProvider(SHM *shm, ubs_mem_provider_t* srcLoc)
{
    if (shm == NULL || srcLoc == NULL) {
        HLC_LOG_ERROR("Ubs create shm failed, numa flag is set, but srcLoc is NULL.");
        return HLC_ERR;
    }
    int ret = ubsmem_shmem_allocate_with_provider(srcLoc, shm->name, shm->len, SHM_RIGHT_MODE,
        AquireFlagIfWrDelayComp(UBSM_FLAG_ONLY_IMPORT_NONCACHE | UBSM_FLAG_MEM_ANONYMOUS));
    if (ret == UBSM_ERR_ALREADY_EXIST) {
        if ((ret = ubsmem_shmem_deallocate(shm->name)) != UBSM_OK) {
            HLC_LOG_ERROR("Ubs create shm name=\"%s\" failed, shm exists, and failed to delete ret=%d fd=%d.",
                shm->name, ret, shm->fd);
            return SHM_ERR_EXIST;
        }
        HLC_LOG_INFO("Ubs delete shm name=\"%s\" success, try to recreate.", shm->name);
        ret = ubsmem_shmem_allocate_with_provider(srcLoc, shm->name, shm->len, SHM_RIGHT_MODE,
            AquireFlagIfWrDelayComp(UBSM_FLAG_ONLY_IMPORT_NONCACHE | UBSM_FLAG_MEM_ANONYMOUS));
        if (ret != UBSM_OK) {
            HLC_LOG_ERROR("Ubs recreate shm name=\"%s\" failed, ret=%d.", shm->name, ret);
            return SHM_ERR;
        }
    }
    return ret;
}

static RETURN_CODE UbsShmMemAllocate(SHM *shm)
{
    if (shm == NULL) {
        HLC_LOG_ERROR("Ubs create shm failed, numa flag is set, but srcLoc is NULL.");
        return HLC_ERR;
    }
    int ret = ubsmem_shmem_allocate(g_regionName, shm->name, shm->len, SHM_RIGHT_MODE,
        AquireFlagIfWrDelayComp(UBSM_FLAG_ONLY_IMPORT_NONCACHE | UBSM_FLAG_MEM_ANONYMOUS));
    if (ret == UBSM_ERR_ALREADY_EXIST) {
        if ((ret = ubsmem_shmem_deallocate(shm->name)) != UBSM_OK) {
            HLC_LOG_ERROR("Ubs create shm name=\"%s\" failed, shm exists, and failed to delete ret=%d fd=%d.",
                shm->name, ret, shm->fd);
            return SHM_ERR_EXIST;
        }
        HLC_LOG_INFO("Ubs delete shm name=\"%s\" success, try to recreate.", shm->name);
        ret = ubsmem_shmem_allocate(g_regionName, shm->name, shm->len, SHM_RIGHT_MODE,
            AquireFlagIfWrDelayComp(UBSM_FLAG_ONLY_IMPORT_NONCACHE | UBSM_FLAG_MEM_ANONYMOUS));
        if (ret != UBSM_OK) {
            HLC_LOG_ERROR("Ubs recreate shm name=\"%s\" failed, ret=%d.", shm->name, ret);
            return SHM_ERR;
        }
    } else if (ret != UBSM_OK) {
        ubsmem_region_attributes_t regionAttr = {0};
        if (GetCurrentRegionAttr(&regionAttr) != HLC_OK) {
            HLC_LOG_ERROR("Get current region attr failed, region_name=\"%s\".", g_regionName);
            return HLC_ERR;
        }
        // 比较old region和new region是否一致, 如果不一致则更新region后, 重新创建共享内存
        if (CompareUbsShmRegionAttr(&g_regionAttr, &regionAttr) != HLC_OK && UpdateUbsShmRegionAttr() == HLC_OK) {
            ret = ubsmem_shmem_allocate(g_regionName, shm->name, shm->len, SHM_RIGHT_MODE,
                AquireFlagIfWrDelayComp(UBSM_FLAG_ONLY_IMPORT_NONCACHE | UBSM_FLAG_MEM_ANONYMOUS));
            if (ret != UBSM_OK) {
                HLC_LOG_ERROR("Ubs recreate shm name=\"%s\" failed, ret=%d.", shm->name, ret);
                return SHM_ERR;
            }
        } else {
            HLC_LOG_ERROR("Ubs create shm name=\"%s\" failed, ret=%d.", shm->name, ret);
            return SHM_ERR;
        }
    }
    return HLC_OK;
}

RETURN_CODE UbsShmLocalMalloc(SHM *shm)
{
    if (!UbsShmReadyGuard()) {
        return SHM_ERR;
    }
    ubs_mem_provider_t srcLoc;
    int rc = strncpy_s(srcLoc.host_name, MAX_HOST_NAME_DESC_LENGTH,
        g_hlcConfig->hostname, MAX_HOST_NAME_DESC_LENGTH - 1);
    if (rc != 0) {
        HLC_LOG_ERROR("Copy region name failed, rc=%d.", rc);
        return HLC_ERR;
    }

    uint32_t numaId = (GetAffinityNumaId() < 0) ? UINT32_MAX : (uint32_t)GetAffinityNumaId();
    srcLoc.numa_id = numaId;
    srcLoc.port_id = UINT32_MAX;
    srcLoc.socket_id = UINT32_MAX;

    int ret = UbsShmMemAllocateWithProvider(shm, &srcLoc);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Ubs malloc shm name=\"%s\" failed, numa id=%u, ret=%d.", shm->name, srcLoc.numa_id, ret);
        ret = UbsShmMemAllocate(shm);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Ubs malloc shm name=\"%s\" failed, ret=%d.", shm->name, ret);
            return ret;
        }
    }

    int ubsmShmemRet = ubsmem_shmem_map(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED,
        shm->name, 0, (void**)&(shm->addr));
    if (ubsmShmemRet != UBSM_OK) {
        HLC_LOG_ERROR("Ubs map shm=\"%s\" failed, ret=%d.", shm->name, ubsmShmemRet);
        if (ubsmShmemRet == UBSM_ERR_NOT_FOUND) {
            return SHM_ERR_NOT_FOUND;
        }
        ubsmem_shmem_deallocate(shm->name);
        return SHM_ERR;
    }

    // 通过MXE获取memid
    shm->memid = 1; // 暂时打桩
    HLC_LOG_INFO("Ubs malloc local shm=\"%s\" length=%ld memid=%lu, fd=%d success.",
        shm->name, shm->len, shm->memid, shm->fd);
    return HLC_OK;
}

RETURN_CODE UbsShmMunmap(SHM *shm)
{
    if (!UbsShmReadyGuard()) {
        return SHM_ERR;
    }
    // unmap
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Ubs input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = ubsmem_shmem_unmap(shm->addr, shm->len);
    if (ret != UBSM_OK) {
        if (ret == UBSM_ERR_NET || ret == UBSM_ERR_UBSE) {
            HLC_LOG_ERROR("Ubs unmap shm=\"%s\" failed, ubsm net err=%d.", shm->name, ret);
            AddShmToList(g_shmList, shm);
            return SHM_ERR_UBSM_NET_ERR;
        }
        HLC_LOG_ERROR("Ubs unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Ubs unmap shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbsShmFree(SHM *shm)
{
    if (!UbsShmReadyGuard()) {
        return SHM_ERR;
    }
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Ubs input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    // free
    int ret = ubsmem_shmem_deallocate(shm->name);
    if (ret != UBSM_OK) {
        if (ret == UBSM_ERR_IN_USING) {
            HLC_LOG_INFO("Ubs free shm=\"%s\" failed, resource attached=%d.", shm->name, ret);
            return SHM_ERR_RESOURCE_ATTACHED;
        } else if (ret == UBSM_ERR_NOT_FOUND) {
            HLC_LOG_INFO("Ubs free shm=\"%s\" failed, resource not found=%d.", shm->name, ret);
            return SHM_ERR_NOT_FOUND;
        }
        HLC_LOG_ERROR("Ubs free shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }
    shm->addr = NULL;
    HLC_LOG_INFO("Ubs free shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbsShmLocalFree(SHM *shm)
{
    if (!UbsShmReadyGuard()) {
        return SHM_ERR;
    }
    // unmap
    int ret = UBSM_OK;
    if (shm->addr != NULL) {
        ret = ubsmem_shmem_unmap(shm->addr, shm->len);
        if (ret != UBSM_OK) {
            if (ret == UBSM_ERR_NET || ret == UBSM_ERR_UBSE) {
                HLC_LOG_ERROR("Ubs unmap shm=\"%s\" failed, ubsm net err=%d.", shm->name, ret);
                AddShmToList(g_shmList, shm);
                return SHM_ERR_UBSM_NET_ERR;
            }
            HLC_LOG_ERROR("Ubs unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret); // 不返回
        } else {
            // 映射已解除，置空避免后续继续访问悬空地址
            shm->addr = NULL;
        }
    }

    // free
    ret = ubsmem_shmem_deallocate(shm->name);
    if (ret != UBSM_OK) {
        if (ret == UBSM_ERR_IN_USING) {
            HLC_LOG_INFO_LIMIT("Ubs delete shm=\"%s\" failed, resource attached=%d.", shm->name, ret);
            return SHM_ERR_RESOURCE_ATTACHED;
        }
        HLC_LOG_ERROR("Ubs delete shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }
    shm->addr = NULL;
    HLC_LOG_INFO("Ubs free local shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbsShmRemoteMalloc(SHM *shm)
{
    if (!UbsShmReadyGuard()) {
        return SHM_ERR;
    }
    int ret = ubsmem_shmem_map(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED, shm->name, 0, (void**)&(shm->addr));
    if (ret == UBSM_ERR_NOT_FOUND) {
        HLC_LOG_WARN_LIMIT("Ubs map Shm=\"%s\" failed, ret=%d. retry later.", shm->name, ret);
        return SHM_RETRY;
    }
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs map Shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO_LIMIT("Ubs malloc remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE UbsShmLocalMmap(SHM *shm, int prot)
{
    if (!UbsShmReadyGuard()) {
        return SHM_ERR;
    }
    int ret = ubsmem_shmem_map(NULL, shm->len, prot, MAP_SHARED, shm->name, 0, (void**)&(shm->addr));
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs map Shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("Ubs mmap remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

#ifndef UT
static bool EnsureUbsEngineClientReady(void)
{
    if (g_ubsEngineInitialized) {
        return true;
    }
    LOCK_GUARD(g_ubsEngineInitLock);
    if (g_ubsEngineInitialized) {
        return true;
    }
    if (UNLIKELY(g_ubs_engine_client_initialize == NULL)) {
        HLC_LOG_WARN("ubs_engine_client_initialize not loaded, liveness probe disabled.");
        return false;
    }
    const char *udsPath = getenv("UBSE_UDS_PATH");
    if (udsPath == NULL || udsPath[0] == '\0') {
        udsPath = UBSE_DEFAULT_UDS_PATH;
    }
    int32_t ret = g_ubs_engine_client_initialize(udsPath);
    if (ret != UBS_SUCCESS) {
        HLC_LOG_WARN("ubs_engine_client_initialize(%s) failed, ret=%d. Liveness probe disabled.",
            udsPath, ret);
        return false;
    }
    g_ubsEngineInitialized = true;
    HLC_LOG_INFO("ubs_engine client initialized, uds_path=%s.", udsPath);
    return true;
}
#endif

UbsShmLiveness UbsShmLivenessProbe(const char *shmName)
{
#ifdef UT
    (void)shmName;
    return UBS_SHM_UNKNOWN;
#else
    if (UNLIKELY(shmName == NULL || g_ubs_mem_shm_get == NULL)) {
        return UBS_SHM_UNKNOWN;
    }
    if (!UbsShmReadyGuard()) {
        return UBS_SHM_UNKNOWN;
    }
    if (!EnsureUbsEngineClientReady()) {
        return UBS_SHM_UNKNOWN;
    }
    ubs_mem_shm_desc_t *desc = NULL;
    int32_t ret = g_ubs_mem_shm_get(shmName, &desc);
    if (ret != UBS_SUCCESS || desc == NULL) {
        if (desc != NULL) {
            free(desc);
        }
        return UBS_SHM_UNKNOWN;
    }
    UbsShmLiveness result;
    if (desc->mem_stage == UBSE_EXIST || desc->mem_size != 0) {
        result = UBS_SHM_LIVE;
    } else if (desc->mem_stage == UBSE_NOT_EXIST && desc->mem_size == 0) {
        result = UBS_SHM_DEAD;
    } else {
        result = UBS_SHM_UNKNOWN;
    }
    free(desc);
    return result;
#endif
}

RETURN_CODE UbsShmRemoteFree(SHM *shm)
{
    if (!UbsShmReadyGuard()) {
        return SHM_ERR;
    }
    // unmap
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Ubs input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = ubsmem_shmem_unmap(shm->addr, shm->len);
    if (ret != UBSM_OK) {
        if (ret == UBSM_ERR_NET || ret == UBSM_ERR_UBSE) {
            HLC_LOG_ERROR("Ubs unmap shm=\"%s\" failed, ubsm net err=%d.", shm->name, ret);
            AddShmToList(g_shmList, shm);
            return SHM_ERR_UBSM_NET_ERR;
        }
        HLC_LOG_ERROR("Ubs unmap shm=\"%s\" length=%ld failed, ret=%d.", shm->name, shm->len, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO_LIMIT("Ubs free Remote shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

void UbsMemLoggerPrint(int level, const char *msg)
{
    if (level == UBSM_LOG_ERROR_LEVEL) {
        HLC_LOG_ERROR("%s", msg);
    } else if (level == UBSM_LOG_WARN_LEVEL) {
        HLC_LOG_WARN("%s", msg);
    } else {
        HLC_LOG_INFO_LIMIT("%s", msg);
    }
    return;
}

RETURN_CODE UbsShmInit(void)
{
    HlcDlopenUbseClient();
    RETURN_CODE retCode = UbsShmInterfacesLoad();
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Load ubs shm functions failed, ret=%d.", retCode);
        return HLC_ERR;
    }

    HLC_LOG_INFO("Ubs shm interfaces loaded, lazy init pending.");
    return HLC_OK;
}

static RETURN_CODE UbsmSetupLoggerAndCallback(void)
{
    int ret = ubsmem_set_extern_logger(UbsMemLoggerPrint);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs set logger failed, ret=%d.", ret);
        return HLC_ERR;
    }

    ret = ubsmem_set_logger_level(UBSM_LOG_CLOSED_LEVEL);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs set logger level failed, ret=%d.", ret);
        return HLC_ERR;
    }

    if (UNLIKELY(ubsmem_shmem_faults_register(UbEventCallback) != UBSM_OK)) {
        HLC_LOG_ERROR("Failed to register the ub event callback function.");
        return HLC_ERR;
    }
    return  HLC_OK;
}

static RETURN_CODE UbsShmInitSdk(void)
{
    ubsmem_options_t options = {};
    int ret = ubsmem_set_extern_logger(UbsMemLoggerPrint);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs set logger failed, ret=%d.", ret);
        return HLC_ERR;
    }

    ret = ubsmem_set_logger_level(UBSM_LOG_CLOSED_LEVEL);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs set logger level failed, ret=%d.", ret);
        return HLC_ERR;
    }

    if (UNLIKELY(ubsmem_shmem_faults_register(UbEventCallback) != UBSM_OK)) {
        HLC_LOG_ERROR("Failed to register the ub event callback function.");
        return HLC_ERR;
    }

    ret = ubsmem_init_attributes(&options);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs shm init attributes failed, ret=%d.", ret);
        return HLC_ERR;
    }

    ret = ubsmem_initialize(&options);
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs shm initialize failed, ret=%d.", ret);
        return HLC_ERR;
    }

    return HLC_OK;
}

static RETURN_CODE UbsShmInitRegionAndTimer(void)
{
    if (UNLIKELY(ubsmem_local_nid_query(&g_hlcConfig->nodeLocation) != UBSM_OK)) {
        HLC_LOG_ERROR("Get local nid failed.");
        (void)ubsmem_finalize();
        return HLC_ERR;
    }
    /* 此处用超节点 nid 覆盖配置值，绕过了 HlcConfigParse 的 [1, MAX_NODE_NUM] 校验，
     * 而 nodeLocation 会作为组播状态表下标和 g_multicastShms 下标（nodeLocation - 1）使用，
     * 超界会导致越界写/下标下溢，必须在覆盖后重新校验。 */
    if (UNLIKELY(g_hlcConfig->nodeLocation < 1 || g_hlcConfig->nodeLocation > MAX_NODE_NUM)) {
        HLC_LOG_ERROR("Ubs local nid=%u out of range [1, %d].",
            g_hlcConfig->nodeLocation, MAX_NODE_NUM);
        (void)ubsmem_finalize();
        return HLC_ERR;
    }

    if (CreateUbsShmRegion(g_regionName) != HLC_OK) {
        HLC_LOG_ERROR("Create Ubs region failed.");
        (void)ubsmem_finalize();
        return HLC_ERR;
    }

    if (InitShmTimer(&g_shmList) != HLC_OK) {
        HLC_LOG_ERROR("Ubs shm list init failed.");
        (void)ubsmem_finalize();
        g_shmList = NULL;
        return HLC_ERR;
    }

    return HLC_OK;
}

RETURN_CODE UbsMemForkPrepare(void)
{
#ifndef UT
    if (ubsmem_fork_prepare == NULL) {
        return HLC_OK;
    }
    int ret = ubsmem_fork_prepare();
#else
    int ret = ubsmem_fork_prepare();
#endif
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs fork prepare failed, ret=%d.", ret);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE UbsMemForkParent(void)
{
#ifndef UT
    if (ubsmem_fork_parent == NULL) {
        return HLC_OK;
    }
    int ret = ubsmem_fork_parent();
#else
    int ret = ubsmem_fork_parent();
#endif
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs fork parent failed, ret=%d.", ret);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE UbsMemForkChild(void)
{
#ifndef UT
    if (ubsmem_fork_child == NULL) {
        return HLC_OK;
    }
    int ret = ubsmem_fork_child();
#else
    int ret = ubsmem_fork_child();
#endif
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs fork child failed, ret=%d.", ret);
        return HLC_ERR;
    }

    (void)UbsmSetupLoggerAndCallback();
    return HLC_OK;
}

void ShmUbsResetLockAfterFork(void)
{
    (void)pthread_mutex_init(&g_ubsShmReadyLock, NULL);
}

/*
 * fork-per-connection keep-mode 的子进程路径 ：
 * 子进程复用父进程已建立的连接/共享内存：先走标准 ubsmem_fork_child()（卸载全部继承映射、关闭继承 fd、
 * 清空本地元数据、重建本进程 ubse-client 通道、ForkLifecycle=RUNNING），再对每个活动继承连接的本端 shm
 * （localShm/localMetaShm/listenerShm 及 UDP 组播状态表，取自 HLC 继承的 trx/listener 表与 udp_mcast 表）
 * 用公开接口 ubsmem_shmem_map(继承addr, len, PROT_READ|PROT_WRITE, MAP_SHARED, name, 0, &out) 重映射：
 *   - 不带 MAP_FIXED，沿用 SDK 原 map 方式：SDK 优先尝试在继承地址处匿名映射（fork_child 后该区域空闲，
 *     通常仍返回原地址），返回地址可能与原地址不同；成功后将实际地址写回 *shm，并由调用方对
 *     UDP 组播状态缓存（g_multicastShms[]/g_statusTable）做刷新，避免 fork 后组播路径解引用悬挂地址；
 *   - map 经 IPC 把子进程 pid 登记进该 shm 的保留列表（等价于 attach 的效果）并重建本地元数据，
 *     物理页在父进程后续 close/unmap（只移除父进程 pid）时依然存活。
 * 重映射为 best-effort：单个失败仅告警并置空该 shm 地址，不阻断。
 */
/* keep-mode 子进程对单个继承shm重映射（best-effort）：不带 MAP_FIXED，沿用 SDK 原 map 方式；
 * 返回地址可能与继承地址不同，成功后将实际映射地址写回 *shm（上层缓存据此刷新）；
 * 失败则置空 shm->addr，避免上层继续持有 fork_child 后已悬挂的旧地址。 */
static void UbsRemapInheritedShm(SHM *shm)
{
    void *mappedAddr = shm->addr;
    int mapRet = ubsmem_shmem_map(shm->addr, shm->len, PROT_READ | PROT_WRITE,
        MAP_SHARED, shm->name, 0, &mappedAddr);
    if (mapRet != UBSM_OK) {
        HLC_LOG_ERROR("Ubs remap shm=\"%s\" in keep-mode child failed, ret=%d.", shm->name, mapRet);
        shm->addr = NULL;
        return;
    }
    if (mappedAddr != shm->addr) {
        /* 地址变化是偏离 SDK 常规定位返回假设的非典型事件，但已由上层 delta 平移回写正确处理，
         * 故仅 INFO 记录地址已变化供排查，不作警告（不打印具体地址，避免泄露进程内存布局）。 */
        HLC_LOG_INFO("Ubs remap shm=\"%s\" returned a different address; write back (len=%zu).",
            shm->name, shm->len);
    }
    shm->addr = (uint8_t *)mappedAddr;
    HLC_LOG_INFO("Ubs remap shm=\"%s\" len=%zu in keep-mode child success.", shm->name, shm->len);
}

RETURN_CODE UbsMemForkChildKeep(void)
{
#ifndef UT
    if (ubsmem_fork_child == NULL) {
        return HLC_OK;
    }
    int ret = ubsmem_fork_child();
#else
    int ret = ubsmem_fork_child();
#endif
    if (ret != UBSM_OK) {
        HLC_LOG_ERROR("Ubs fork child (keep-mode) failed, ret=%d.", ret);
        return HLC_ERR;
    }

    SHM *shms = NULL;
    uint32_t shmNum = UbrCollectLocalInheritedShm(&shms);
    for (uint32_t i = 0; i < shmNum; i++) {
        UbsRemapInheritedShm(&shms[i]);
    }
    /* 把实际重映射地址回写进 g_ubrMgr 活动 trx/listener 的 SHM 槽位与派生的数据面指针（delta 平移），
     * 避免子进程 recv/send 解引用 fork_child 卸载后仍持 fork 前旧地址。 */
    (void)UbrReinitInheritedShmAddrs(shms, shmNum);
    FREE_PTR(shms);

    (void)UbsRemapMulticastInheritedShm();

    return HLC_OK;
}

/* fork 后子进程重映射继承的组播状态 shm（各远程节点状态表 g_multicastShms[] + 本端状态表 g_statusTable）
 * 并把实际重映射地址写回组播缓存：
 *  - keep-mode：UbsMemForkChildKeep 末尾调用（先 ubsmem_fork_child 再重映射）；
 *  - non-keep（标准）子进程：fork_intercept 在 UbsMemForkChild() 之后调用，恢复组播状态表，避免随后重新
 *    JoinMulticastGroup 新建的 notify 定时器解引用 fork 前悬挂地址（mcast_server 实测 SIGSEGV）。
 * 与单块 UbsRemapInheritedShm 一致：重映射成功回写实际地址（SDK 返回地址可能变化）、失败置空，
 * best-effort（整体仍返回 HLC_OK）；无任何组播状态表时安全返回。复用 UdpReinitMulticastInheritedShm
 * 回写缓存：失败条目 addr 已置空 → 缓存同步置空，由 MulticastMapProc 防御性重建。
 * 子进程为单线程副本，不加锁；只改内存快照，不触碰 ubs-mem 侧。 */
RETURN_CODE UbsRemapMulticastInheritedShm(void)
{
    SHM *mcastShms = NULL;
    uint32_t mcastNum = UdpCollectMulticastInheritedShm(&mcastShms);
    for (uint32_t i = 0; i < mcastNum; i++) {
        UbsRemapInheritedShm(&mcastShms[i]);
    }
    /* 组播缓存（g_multicastShms[]/g_statusTable）持有 fork 前地址，fork_child 卸载后已悬挂；
     * 把本次实际重映射地址写回缓存，避免组播 timer/发送路径解引用悬挂地址。 */
    UdpReinitMulticastInheritedShm(mcastShms, mcastNum);
    FREE_PTR(mcastShms);

    return HLC_OK;
}

static RETURN_CODE EnsureUbsShmReady(void)
{
    if (g_ubsShmReady) {
        return HLC_OK;
    }

    LOCK_GUARD(g_ubsShmReadyLock);
    if (g_ubsShmReady) {
        return HLC_OK;
    }

    if (UbsShmInitSdk() != HLC_OK) {
        return HLC_ERR;
    }

    if (UbsShmInitRegionAndTimer() != HLC_OK) {
        return HLC_ERR;
    }

    g_ubsShmReady = true;
    /* ubs_mem 通过 dlopen 延迟加载，其自身注册的 atexit（ubsmem_finalize）晚于 HlcInit 时
     * 注册的 HlcFini。atexit 后进先出，ubsmem_finalize 会先于 HlcFini 执行，在 HLC 定时器
     * 回调仍轮询 shm（如组播后台建链等对端 accept）时就提前卸载共享内存，导致回调解引用
     * 已失效地址崩溃。此处加载完成后再登记一次 HlcFini，使其排在 ubsm 之前执行。 */
    (void)HlcAtexitRegister();
    HLC_LOG_INFO("Ubs shm lazy init success.");
    return HLC_OK;
}

RETURN_CODE UbsShmFini(void)
{
    /* atexit在主进程退出时调用ubsmem_finalize，存在动态库卸载和资源调用顺序上的问题，此处先删除
     * ubsm_sdk的资源释放，在进程退出后由os自动回收
     */

    LOCK_GUARD(g_ubsShmReadyLock);
    if (!g_ubsShmReady) {
        HLC_LOG_INFO("Ubs shm not ready, skip fini.");
        return HLC_OK;
    }

    if (UNLIKELY(DestroyShmTimer(g_shmList) != HLC_OK)) {
        HLC_LOG_ERROR("Ubs shm list finalize failed.");
        return HLC_ERR;
    }

    g_shmList = NULL;
    g_shmTimerFd = 0;
    g_ubsShmReady = false;
    HLC_LOG_INFO("Ubs shm finalize success.");
    return HLC_OK;
}

static void DeleteShmToList(ShmList* shmList)
{
    if (shmList == NULL || shmList->head == NULL) {
        return;
    }

    ShmListNode *curNode = shmList->head;
    shmList->head = curNode->next;
    if (shmList->head != NULL) {
        shmList->head->prev = NULL;
    } else {
        shmList->tail = NULL;
    }
    HLC_LOG_INFO("Delete shm to list, name=%s, size=%lu.", curNode->shm.name, shmList->size);
    FREE_PTR(curNode);
    shmList->size--;
}

void *UbsShmCallback(void* args)
{
    ShmList *shmList = (ShmList*)args;
    if (UNLIKELY(shmList == NULL)) {
        HLC_LOG_ERROR("Shm list is null.");
        return NULL;
    }

    LOCK_GUARD(shmList->shmLock);
    while (shmList->head != NULL) {
        SHM shm = shmList->head->shm;
        if (shm.addr == NULL) {
            HLC_LOG_ERROR("Ubs input shm param is invalid, addr is NULL.");
            return NULL;
        }

        int ret = ubsmem_shmem_unmap(shm.addr, shm.len);
        if (ret != UBSM_OK) {
            if (ret == UBSM_ERR_NET || ret == UBSM_ERR_UBSE) {
                return NULL;
            }
            HLC_LOG_ERROR("Ubs unmap shm=\"%s\" length=%ld failed, ret=%d.", shm.name, shm.len, ret);
            return NULL;
        }
        HLC_LOG_INFO("Ubs unmap shm=\"%s\" length=%ld success.", shm.name, shm.len);

        ret = ubsmem_shmem_deallocate(shm.name);
        if (ret != UBSM_OK) {
            DeleteShmToList(shmList);
            HLC_LOG_ERROR("Ubs delete shm=\"%s\" failed, ret=%d.", shm.name, ret);
            return NULL;
        }
        DeleteShmToList(shmList);
        HLC_LOG_INFO("Ubs free local shm=\"%s\" length=%ld success.", shm.name, shm.len);
    }

    return NULL;
}

RETURN_CODE UbsShmAddTimer(ShmList *shmList)
{
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("SHM add timer failed, hlc config is null.");
        return HLC_ERR;
    }

    if (g_shmTimerOwnerPid == getpid() && g_shmTimerFd >= 0) {
        return HLC_OK;  // 本进程已创建 shm 清理定时器，避免重复注册
    }
    if (g_shmTimerOwnerPid != 0 && g_shmTimerOwnerPid != getpid()) {
        /* fork 子进程：继承的 timer fd 已由 TimerReinitAfterFork 回收，不能继续使用 */
        g_shmTimerFd = -1;
    }

    uint32_t timerInterval = g_hlcConfig->flyingIoTimeOut;
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = timerInterval, .tv_nsec = 0},
        .it_value = {.tv_sec = 0, .tv_nsec = 1}
    };
    int timerFd = TimerStart(&timeSpec, UbsShmCallback, (void*)shmList, NULL);
    if (UNLIKELY(timerFd == -1)) {
        HLC_LOG_ERROR("Start shm timer failed.");
        return HLC_ERR;
    }
    g_shmTimerFd = timerFd;
    g_shmTimerOwnerPid = getpid();

    return HLC_OK;
}

RETURN_CODE InitShmTimer(ShmList **shmList)
{
    *shmList = (ShmList *)malloc(sizeof(ShmList));
    if (*shmList == NULL) {
        HLC_LOG_ERROR("Malloc shm list failed.");
        return HLC_ERR;
    }
    (*shmList)->head = NULL;
    (*shmList)->tail = NULL;
    (*shmList)->size = 0;

    if (pthread_mutex_init(&(*shmList)->shmLock, NULL) != 0) {
        HLC_LOG_ERROR("Init shm list mutex failed.");
        FREE_PTR(*shmList);
        return HLC_ERR;
    }

    if (UbsShmAddTimer(*shmList) == HLC_ERR) {
        HLC_LOG_ERROR("Ubs add timer failed.");
        FREE_PTR(*shmList);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE DestroyShmTimer(ShmList *shmList)
{
    if (g_shmTimerOwnerPid == getpid()) {
        DeleteTimerSafe((uint32_t)g_shmTimerFd);
    }
    g_shmTimerFd = -1;
    g_shmTimerOwnerPid = 0;
    if (shmList == NULL) {
        HLC_LOG_WARN("Shm list is null.");
        return HLC_ERR;
    }
    ShmListNode* current = shmList->head;
    ShmListNode* next;

    while (current != NULL) {
        next = current->next;
        free(current);
        current = next;
    }
    (void)pthread_mutex_destroy(&shmList->shmLock);
    FREE_PTR(shmList);
    return HLC_OK;
}

RETURN_CODE IsExistInShmList(ShmList *shmList, const SHM *shm)
{
    if (UNLIKELY(shmList == NULL)) {
        HLC_LOG_INFO("Shm list is null.");
        return HLC_ERR;
    }
    LOCK_GUARD(shmList->shmLock);

    ShmListNode *curNode = shmList->head;
    while (curNode != NULL) {
        if (strcmp(curNode->shm.name, shm->name) == 0 && curNode->shm.len == shm->len) {
            return HLC_OK;
        }
        curNode = curNode->next;
    }
    return HLC_ERR;
}

/* fork 子进程：父进程的 shm 清理定时器线程已丢失，列表内容与锁也属于父进程上下文。
 * 丢弃继承的待清理节点（不能替父进程删除其 shm），重置锁并重建本进程的清理定时器。 */
void UbsShmReinitAfterFork(void)
{
    if (!g_ubsShmReady || g_shmList == NULL) {
        return;
    }

    if (g_shmTimerOwnerPid == getpid() && g_shmTimerFd >= 0) {
        return;
    }

    (void)pthread_mutex_init(&g_shmList->shmLock, NULL);
    ShmListNode *cur = g_shmList->head;
    while (cur != NULL) {
        ShmListNode *next = cur->next;
        free(cur);
        cur = next;
    }
    g_shmList->head = NULL;
    g_shmList->tail = NULL;
    g_shmList->size = 0;
    g_shmTimerFd = -1;
    g_shmTimerOwnerPid = 0;

    if (UbsShmAddTimer(g_shmList) != HLC_OK) {
        HLC_LOG_ERROR("Ubs reinit shm timer after fork failed.");
        return;
    }
    HLC_LOG_INFO("Ubs reinit shm timer after fork success, pid=%d.", (int)getpid());
}

RETURN_CODE AddShmToList(ShmList *shmList, SHM *shm)
{
    if (shmList == NULL || shm == NULL) {
        HLC_LOG_ERROR("Shm list or shm is null.");
        return HLC_ERR;
    }

    /* 兜底：未经 hlc_fork 的原始 fork（如 glibc daemon 内部 fork）后，首次需要清理
     * shm 时惰性重建本进程的 shm 清理定时器。 */
    if (g_ubsShmReady && g_shmTimerOwnerPid != getpid()) {
        UbsShmReinitAfterFork();
    }

    if (IsExistInShmList(shmList, shm) == HLC_OK) {
        HLC_LOG_INFO("Shm name=%s is exist in shm list.", shm->name);
        return HLC_ERR;
    }

    ShmListNode *newShmNode = (ShmListNode *)malloc(sizeof(ShmListNode));
    if (newShmNode == NULL) {
        HLC_LOG_ERROR("Malloc shm node failed.");
        return HLC_ERR;
    }

    if (memcpy_s(&newShmNode->shm, sizeof(SHM), shm, sizeof(SHM)) != EOK) {
        HLC_LOG_ERROR("Memcpy shm name %s fail.", shm->name);
        FREE_PTR(newShmNode);
        return HLC_ERR;
    }

    LOCK_GUARD(shmList->shmLock);
    newShmNode->next = NULL;
    newShmNode->prev = shmList->tail;
    if (shmList->tail) {
        shmList->tail->next = newShmNode;
        shmList->tail = newShmNode;
    } else {
        shmList->head = newShmNode;
        shmList->tail = newShmNode;
    }
    shmList->size++;
    HLC_LOG_INFO("Add shm to list success, shm name=%s, size=%lu.", shm->name, shmList->size);
    return HLC_OK;
}