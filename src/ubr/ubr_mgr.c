/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdlib.h>
#include <pthread.h>
#include <errno.h>
#include "securec.h"
#include "common.h"
#include "log.h"
#include "hlc_config.h"
#include "thread_lock.h"
#include "ubr_mgr.h"

UbrMgr g_ubrMgr;
UbrLinkInfoMgr g_linkInfoMgr;
uint64_t g_ubrTrxNum = 0;
uint64_t g_ubrListenerNum = 0;

pthread_mutex_t g_ubrTrxMgrMtx = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_ubrListenerMgrMtx = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_linkInfoMgrMtx = PTHREAD_MUTEX_INITIALIZER;

RETURN_CODE GetHlcDealMsgMaxCnt(const uint32_t capacity, uint32_t *dealMsgMaxCnt)
{
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Get update factor failed, hlc config is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(dealMsgMaxCnt == NULL)) {
        HLC_LOG_ERROR("Get update factor failed, dealMsgMaxCnt is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(g_hlcConfig->updateTailReadData == 0)) {
        HLC_LOG_ERROR("Get update factor failed, factor is 0.");
        return HLC_ERR;
    }
    *dealMsgMaxCnt = capacity / g_hlcConfig->updateTailReadData;
    return HLC_OK;
}

static RETURN_CODE UbrMgrDefault(void)
{
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Init ubr manager failed, hlc config is null.");
        return HLC_ERR;
    }
    g_ubrMgr.trxNum = 0;
    g_ubrMgr.trxCap = g_hlcConfig->ubrMaxManagedNum;
    g_ubrMgr.listenerNum = 0;
    g_ubrMgr.listenerCap = g_hlcConfig->ubrMaxListenerNum;
    g_ubrMgr.trxMgrUnitStatus = NULL;
    g_ubrMgr.listenerMgrUnitStatus = NULL;
    g_ubrMgr.trxMgr = NULL;
    g_ubrMgr.listenerMgr = NULL;
    return HLC_OK;
}

static RETURN_CODE UbrListenerMgrInit(void)
{
    size_t listenerMgrSize = g_ubrMgr.listenerCap * sizeof(UbrListener);
    errno_t ret = memset_s(g_ubrMgr.listenerMgr, listenerMgrSize, 0, listenerMgrSize);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Ubr listener manager memset failed, ret=%d.", ret);
        return HLC_ERR;
    }
    for (uint32_t i = 0; i < g_ubrMgr.listenerCap; i++) {
        if (pthread_mutex_init(&g_ubrMgr.listenerMgr[i].listenerLock, NULL) != 0) {
            HLC_LOG_ERROR("Init listener mutex failed, listener idx=%u", i);
            return HLC_ERR;
        }
        g_ubrMgr.listenerMgr[i].isListenerLockInited = 1;
    }
    return HLC_OK;
}

RETURN_CODE UbrMgrInit(void)
{
    RETURN_CODE rc = UbrMgrDefault();
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Ubr manager set default values failed.");
        return rc;
    }

    size_t trxMgrSize = g_ubrMgr.trxCap * sizeof(UbrTrx);
    g_ubrMgr.trxMgr = (UbrTrx *)malloc(trxMgrSize);
    size_t listenerMgrSize = g_ubrMgr.listenerCap * sizeof(UbrListener);
    g_ubrMgr.listenerMgr = (UbrListener *)malloc(listenerMgrSize);
    size_t trxMgrStatusSize = g_ubrMgr.trxCap * sizeof(UbrMgrUnitStatus);
    g_ubrMgr.trxMgrUnitStatus = (UbrMgrUnitStatus *)malloc(trxMgrStatusSize);
    size_t listenerMgrStatusSize = g_ubrMgr.listenerCap * sizeof(UbrMgrUnitStatus);
    g_ubrMgr.listenerMgrUnitStatus = (UbrMgrUnitStatus *)malloc(listenerMgrStatusSize);
    if (UNLIKELY(g_ubrMgr.trxMgr == NULL || g_ubrMgr.listenerMgr == NULL ||
        g_ubrMgr.trxMgrUnitStatus == NULL || g_ubrMgr.listenerMgrUnitStatus == NULL)) {
        HLC_LOG_ERROR("Ubr manager memory allocation failed.");
        UbrMgrFini();
        return HLC_ERR;
    }

    errno_t ret = memset_s(g_ubrMgr.trxMgr, trxMgrSize, 0, trxMgrSize);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Ubr trx manager memset failed, ret=%d.", ret);
        UbrMgrFini();
        return HLC_ERR;
    }
    if (UNLIKELY(UbrListenerMgrInit() != HLC_OK)) {
        HLC_LOG_ERROR("Ubr listener manager init failed.");
        UbrMgrFini();
        return HLC_ERR;
    }
    ret = memset_s(g_ubrMgr.trxMgrUnitStatus, trxMgrStatusSize, UBR_MGR_UNIT_FREE, trxMgrStatusSize);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Ubr trx manager status memset failed, ret=%d.", ret);
        UbrMgrFini();
        return HLC_ERR;
    }
    ret = memset_s(g_ubrMgr.listenerMgrUnitStatus, listenerMgrStatusSize, UBR_MGR_UNIT_FREE, listenerMgrStatusSize);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Ubr listener manager memset failed, ret=%d.", ret);
        UbrMgrFini();
        return HLC_ERR;
    }
    LinkInfoInit();

    HLC_LOG_INFO("Init ubr manager success.");
    return HLC_OK;
}
static void UbrListenerMgrFree(void)
{
    if (g_ubrMgr.listenerMgr == NULL) {
        return;
    }
    for (uint32_t i = 0; i < g_ubrMgr.listenerCap; i++) {
        UbrListener *listener = &g_ubrMgr.listenerMgr[i];
        if (listener->isListenerLockInited == 1 && pthread_mutex_destroy(&listener->listenerLock) != 0) {
            HLC_LOG_ERROR("Failed to destroy listenerLock, listener index=%d.", i);
        }
    }

    FREE_PTR(g_ubrMgr.listenerMgr);
    return;
}
void UbrMgrFini(void)
{
    {
        LOCK_GUARD(g_ubrTrxMgrMtx);
        FREE_PTR(g_ubrMgr.trxMgr);
        FREE_PTR(g_ubrMgr.trxMgrUnitStatus);
    }
    {
        LOCK_GUARD(g_ubrListenerMgrMtx);
        UbrListenerMgrFree();
        FREE_PTR(g_ubrMgr.listenerMgrUnitStatus);
    }
    g_ubrMgr.trxNum = 0;
    g_ubrMgr.trxCap = 0;
    g_ubrMgr.listenerNum = 0;
    g_ubrMgr.listenerCap = 0;
    ListenerMutexListFree();
    LinkInfoFini();
}

RETURN_CODE AcquireUbrTrxFromMgr(UbrTrx **trx)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Acquire trx failed, trx is null.");
        return HLC_ERR;
    }

    if (UNLIKELY(g_ubrMgr.trxMgr == NULL)) {
        HLC_LOG_ERROR("Acquire trx failed, trxMgr is null.");
        return HLC_ERR;
    }

    LOCK_GUARD(g_ubrTrxMgrMtx);
    if (g_ubrMgr.trxNum >= g_ubrMgr.trxCap) {
        HLC_LOG_ERROR("Acquire trx failed, trx number is full.");
        return HLC_ERR;
    }

    for (uint32_t i = 0; i < g_ubrMgr.trxCap; ++i) {
        if (g_ubrMgr.trxMgrUnitStatus[i] == UBR_MGR_UNIT_FREE) {
            errno_t ret = memset_s(&g_ubrMgr.trxMgr[i], sizeof(UbrTrx), 0, sizeof(UbrTrx));
            if (UNLIKELY(ret != 0)) {
                HLC_LOG_ERROR("Ubr trxMgr manager memset failed, ret=%d.", ret);
                return HLC_ERR;
            }
            g_ubrMgr.trxMgrUnitStatus[i] = UBR_MGR_UNIT_USED;
            *trx = &g_ubrMgr.trxMgr[i];
            (*trx)->trxMgrIndex = i;
            (*trx)->ubrId = g_ubrTrxNum;
            (*trx)->closeState = UBR_CLOSE_FIRST;
            (*trx)->closeCnt = MAX_CLOSE_COUNT;
            ++g_ubrMgr.trxNum;
            ++g_ubrTrxNum;
            return HLC_OK;
        }
    }
    HLC_LOG_ERROR("Acquire trx failed, no available space.");
    return HLC_ERR;
}

RETURN_CODE ReleaseUbrTrxFromMgr(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Release trx failed, trx is null.");
        return HLC_ERR;
    }

    trx->localShm.addr = NULL;
    trx->localMetaShm.addr = NULL;
    trx->ubrTx.localTxEventQ.addr = NULL;
    trx->ubrTx.localDataStatusQ.addr = NULL;
    trx->ubrRx.localRxEventQ.addr = NULL;
    trx->ubrRx.remoteDataStatusQ.addr = NULL;
    if (UNLIKELY(g_ubrMgr.trxMgr == NULL)) {
        HLC_LOG_ERROR("Release trx failed, trxMgr is null.");
        return HLC_ERR;
    }

    LOCK_GUARD(g_ubrTrxMgrMtx);
    if (g_ubrMgr.trxNum == 0) {
        HLC_LOG_ERROR("Release trx failed, trx number is 0.");
        return HLC_ERR;
    }

    uint32_t idx = trx->trxMgrIndex;
    if (UNLIKELY(idx >= g_ubrMgr.trxCap)) {
        HLC_LOG_ERROR("Release trx failed, trx index is out of range, idx=%u, trxCap=%u.", idx, g_ubrMgr.trxCap);
        return HLC_ERR;
    }
    if (g_ubrMgr.trxMgrUnitStatus[idx] == UBR_MGR_UNIT_FREE) {
        HLC_LOG_ERROR("Release trx failed, trx is not in manager.");
        return HLC_ERR;
    }
    g_ubrMgr.trxMgrUnitStatus[idx] = UBR_MGR_UNIT_FREE;
    --g_ubrMgr.trxNum;
    return HLC_OK;
}

RETURN_CODE AcquireUbrListenerFromMgr(UbrListener **listener)
{
    if (UNLIKELY(listener == NULL)) {
        HLC_LOG_ERROR("Acquire listener failed, listener is null.");
        return HLC_ERR;
    }

    if (UNLIKELY(g_ubrMgr.listenerMgr == NULL)) {
        HLC_LOG_ERROR("Acquire listener failed, listenerMgr is null.");
        return HLC_ERR;
    }

    LOCK_GUARD(g_ubrListenerMgrMtx);
    if (g_ubrMgr.listenerNum >= g_ubrMgr.listenerCap) {
        HLC_LOG_ERROR("Acquire listener failed, listener number is full.");
        return HLC_ERR;
    }

    for (uint32_t i = 0; i < g_ubrMgr.listenerCap; ++i) {
        if (g_ubrMgr.listenerMgrUnitStatus[i] == UBR_MGR_UNIT_FREE) {
            errno_t ret = memset_s(&g_ubrMgr.listenerMgr[i], LISTENER_LOCK_OFFSET, 0, LISTENER_LOCK_OFFSET);
            if (UNLIKELY(ret != 0)) {
                HLC_LOG_ERROR("Ubr listenerMgr manager memset failed, ret=%d.", ret);
                return HLC_ERR;
            }
            g_ubrMgr.listenerMgrUnitStatus[i] = UBR_MGR_UNIT_USED;
            *listener = &g_ubrMgr.listenerMgr[i];
            (*listener)->listenerMgrIndex = i;
            (*listener)->readListenCurPos = 0;
            ++g_ubrMgr.listenerNum;
            return HLC_OK;
        }
    }
    HLC_LOG_ERROR("Acquire listener failed, no available space.");
    return HLC_ERR;
}

RETURN_CODE ReleaseUbrListenerFromMgr(UbrListener *listener)
{
    if (UNLIKELY(listener == NULL)) {
        HLC_LOG_ERROR("Release listener failed, listener is null.");
        return HLC_ERR;
    }

    if (UNLIKELY(g_ubrMgr.listenerMgr == NULL)) {
        HLC_LOG_ERROR("Release listener failed, listenerMgr is null.");
        return HLC_ERR;
    }

    LOCK_GUARD(g_ubrListenerMgrMtx);
    if (g_ubrMgr.listenerNum == 0) {
        HLC_LOG_ERROR("Release listener failed, listener number is 0.");
        return HLC_ERR;
    }

    uint32_t idx = listener->listenerMgrIndex;
    if (idx >= g_ubrMgr.listenerCap) {
        HLC_LOG_ERROR("Release listener failed, listener index is invalid, index=%u, cap=%u.", idx,
            g_ubrMgr.listenerCap);
        return HLC_ERR;
    }
    if (g_ubrMgr.listenerMgrUnitStatus[idx] == UBR_MGR_UNIT_FREE) {
        HLC_LOG_ERROR("Release listener failed, listener is not in manager.");
        return HLC_ERR;
    }
    g_ubrMgr.listenerMgrUnitStatus[idx] = UBR_MGR_UNIT_FREE;
    --g_ubrMgr.listenerNum;
    return HLC_OK;
}

void LinkInfoInit(void)
{
    if (g_hlcConfig == NULL) {
        HLC_LOG_INFO("g_hlcConfig is NULL");
        return;
    }

    size_t linkInfoMgrSize = g_hlcConfig->ubrMaxManagedNum * sizeof(UbrLinkInfo);
    g_linkInfoMgr.allLinkInfo = (UbrLinkInfo*) malloc(linkInfoMgrSize);
    if (g_linkInfoMgr.allLinkInfo == NULL) {
        HLC_LOG_INFO("allLinkInfo is NULL");
        LinkInfoFini();
        return;
    }

    g_linkInfoMgr.linkMgrUnitStatus = (UbrMgrUnitStatus*) malloc(linkInfoMgrSize);
    if (g_linkInfoMgr.linkMgrUnitStatus == NULL) {
        HLC_LOG_INFO("allLinkInfo is NULL");
        LinkInfoFini();
        return;
    }

    errno_t ret = memset_s(g_linkInfoMgr.allLinkInfo, linkInfoMgrSize, 0, linkInfoMgrSize);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_INFO("LinkInfo manager memset failed, ret=%d.", ret);
        LinkInfoFini();
        return;
    }

    ret = memset_s(g_linkInfoMgr.linkMgrUnitStatus, linkInfoMgrSize, 0, linkInfoMgrSize);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_INFO("LinkInfo manager memset failed, ret=%d.", ret);
        LinkInfoFini();
        return;
    }
}

void LinkInfoFini(void)
{
    if (g_linkInfoMgr.linkMgrUnitStatus == NULL && g_linkInfoMgr.allLinkInfo == NULL) {
        HLC_LOG_INFO("LinkInfo is NULL");
        return;
    }
    {
        LOCK_GUARD(g_linkInfoMgrMtx);
        FREE_PTR(g_linkInfoMgr.allLinkInfo);
        FREE_PTR(g_linkInfoMgr.linkMgrUnitStatus);
    }

    g_linkInfoMgr.linkNum = 0;
}

void AcquireLinkInfoToMgr(const char* listenerName, UbrTrx *trx)
{
    if (listenerName == NULL || trx == NULL) {
        HLC_LOG_ERROR("LinkInfo acquire fail.");
        return;
    }
    
    if (g_linkInfoMgr.linkMgrUnitStatus == NULL || g_linkInfoMgr.allLinkInfo == NULL) {
        HLC_LOG_ERROR("LinkInfo is NULL.");
        return;
    }
    uint32_t ubrIndex = trx->trxMgrIndex;
    char* connectName = trx->localShm.name;
    LOCK_GUARD(g_linkInfoMgrMtx);
    if (g_linkInfoMgr.linkMgrUnitStatus[ubrIndex] == UBR_MGR_UNIT_FREE) {
        if (strncpy_s(g_linkInfoMgr.allLinkInfo[ubrIndex].connectName, SHM_MAX_NAME_BUFF_LEN,
            connectName, SHM_MAX_NAME_BUFF_LEN - 1) != EOK) {
            HLC_LOG_ERROR("LinkInfo strncpy_s fail.");
            return;
        }
        if (strncpy_s(g_linkInfoMgr.allLinkInfo[ubrIndex].listenerName, SHM_MAX_NAME_BUFF_LEN,
            listenerName, SHM_MAX_NAME_BUFF_LEN - 1) != EOK) {
            HLC_LOG_ERROR("LinkInfo strncpy_s fail.");
            return;
        }
        g_linkInfoMgr.linkMgrUnitStatus[ubrIndex] = UBR_MGR_UNIT_USED;
        g_linkInfoMgr.linkNum++;
    }
}

void ReleaseLinkInfoFromMgr(UbrTrx* trx)
{
    if (trx == NULL || g_linkInfoMgr.linkMgrUnitStatus == NULL) {
        HLC_LOG_ERROR("LinkInfo release fail.");
        return;
    }

    LOCK_GUARD(g_linkInfoMgrMtx);
    if (g_linkInfoMgr.linkMgrUnitStatus[trx->trxMgrIndex] == UBR_MGR_UNIT_FREE) {
        HLC_LOG_ERROR("Release linkInfo failed, trx is not in manager.");
        return;
    }
    g_linkInfoMgr.linkMgrUnitStatus[trx->trxMgrIndex] = UBR_MGR_UNIT_FREE;
    g_linkInfoMgr.linkNum--;
    return;
}