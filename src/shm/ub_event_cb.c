/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <string.h>
#include <stdint.h>
#include "common.h"
#include "thread_lock.h"
#include "ubr_mgr.h"
#include "ubr_trx.h"
#include "ub_event_cb.h"

uint64_t g_ubEventCnt = 0;

static RETURN_CODE ClearTrxLocalResource(UbrTrx *trx)
{
    int fd = (int)trx->localShm.fd;
    HLC_LOG_INFO("Ub event callback, the fd of the faulty link is %d.", fd);
    return HLC_OK;
}

static RETURN_CODE ClearTrxRemoteResource(UbrTrx *trx)
{
    int fd = (int)trx->localShm.fd;
    HLC_LOG_INFO("Ub event callback, the fd of the faulty link is %d.", fd);
    return HLC_OK;
}

static RETURN_CODE ClearListenerLocalResource(UbrListener *listener)
{
    int fd = (int)listener->listenerShm.fd;
    HLC_LOG_INFO("Ub event callback, the fd of the faulty link is %d.", fd);
    return HLC_OK;
}

int32_t UbEventCallback(const char *shmName)
{
    if (UNLIKELY(shmName == NULL)) {
        HLC_LOG_ERROR("Ub event callback failed, shm name is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(g_ubrMgr.trxMgr == NULL)) {
        HLC_LOG_ERROR("Ub event callback failed, trx mgr is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(g_ubrMgr.listenerMgr == NULL)) {
        HLC_LOG_ERROR("Ub event callback failed, listener mgr is null.");
        return HLC_ERR;
    }
    HLC_LOG_INFO("Ub event callback is processing. shm name is \"%s\".", shmName);

    {   // 查找对应的trx资源
        LOCK_GUARD(g_ubrTrxMgrMtx);
        for (uint32_t i = 0; i < g_ubrMgr.trxCap; ++i) {
            if (g_ubrMgr.trxMgrUnitStatus[i] == UBR_MGR_UNIT_FREE) {
                continue;
            }

            if (strcmp(g_ubrMgr.trxMgr[i].localShm.name, shmName) == 0) {   // 故障链路为该trx的本端shm
                ++g_ubEventCnt;
                return ClearTrxLocalResource(&g_ubrMgr.trxMgr[i]);
            }

            if (strcmp(g_ubrMgr.trxMgr[i].remoteShm.name, shmName) == 0) {    // 故障链路为该trx的对端shm
                ++g_ubEventCnt;
                return ClearTrxRemoteResource(&g_ubrMgr.trxMgr[i]);
            }
        }
    }
    {   // 查找对应的listener资源
        LOCK_GUARD(g_ubrListenerMgrMtx);
        for (uint32_t i = 0; i < g_ubrMgr.listenerCap; ++i) {
            if (g_ubrMgr.listenerMgrUnitStatus[i] == UBR_MGR_UNIT_FREE) {
                continue;
            }

            if (strcmp(g_ubrMgr.listenerMgr[i].listenerShm.name, shmName) == 0) {
                ++g_ubEventCnt;
                return ClearListenerLocalResource(&g_ubrMgr.listenerMgr[i]);
            }
        }
    }
    return HLC_ERR;
}
