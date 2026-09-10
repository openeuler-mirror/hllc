/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <string.h>
#include <unistd.h>
#include <sys/timerfd.h>
#include <stdatomic.h>
#include "securec.h"
#include "ubr_mgr.h"
#include "shm_mgr.h"
#include "timer_mgr.h"
#include "ubr_trx.h"
#include "log.h"
#include "hlc_config.h"
#include "validation_utils.h"
#include "thread_lock.h"
#include "common.h"
#include "ubr_listener_util.h"
#include "ubr_listener.h"

UbrListener *UbrListenerCreate(const char *listenerName, const uint32_t fd)
{
    UbrListener *listener = NULL;
    RETURN_CODE rc = AcquireUbrListenerFromMgr(&listener);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Acquire listener failed.");
        return NULL;
    }

    if (UNLIKELY(listener == NULL || listener->listenerShm.name == NULL)) {
        HLC_LOG_ERROR("Listener is null or listener name is null, fd=%u.", fd);
        ReleaseUbrListenerFromMgr(listener);
        return NULL;
    }
    int result = snprintf_s(listener->listenerShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s_%s",
        SHM_NAME_PREFIX, listenerName, SERVER_LISTENER_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy listener shared memory name failed, ret=%d.", result);
        ReleaseUbrListenerFromMgr(listener);
        return NULL;
    }
    listener->listenerShm.len = SHM_ALLOC_SIZE;
    listener->listenerShm.fd = fd;

    rc = ShmLocalCalloc(&listener->listenerShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Listener apply local shared memory failed, ret=%d.", rc);
        ReleaseUbrListenerFromMgr(listener);
        return NULL;
    }
    return listener;
}

RETURN_CODE UbrListenerDestroy(UbrListener *listener)
{
    if (UNLIKELY(listener == NULL)) {
        HLC_LOG_ERROR("The listener is null.");
        return HLC_ERR;
    }
    LOCK_GUARD(listener->listenerLock);
    RETURN_CODE rc = ShmLocalFree(&listener->listenerShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Free listener shared memory failed, ret=%d.", rc);
    }
    ReleaseUbrListenerFromMgr(listener);
    return rc;
}

STATIC RETURN_CODE CheckListenerAcceptParam(UbrListener *listener, UbrListenerData *curlistenerData)
{
    LOCK_GUARD(listener->listenerLock);
    if (UNLIKELY(listener == NULL || listener->listenerShm.addr == NULL)) {
        HLC_LOG_ERROR("The listener is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(curlistenerData == NULL)) {
        HLC_LOG_ERROR("The curlistenerData pointer is null.");
        return HLC_ERR;
    }
    uint32_t readListenCurPos = listener->readListenCurPos;
    for (uint32_t i = 0; i< ALL_NODE_NUM; i++) {
        uint8_t idx = (readListenCurPos + i) % ALL_NODE_NUM;
        UbrListenerData *listenerData = (UbrListenerData *)listener->listenerShm.addr + idx;
        if (listenerData->flag == UBR_MSG_CHUNK_NONE) {
            continue;
        }

        if (UNLIKELY(listenerData->name == NULL)) {
            HLC_LOG_ERROR("The request has no ubr name.");
            return HLC_RETRY;
        }
        if (UNLIKELY(listenerData->len == 0)) {
            HLC_LOG_ERROR("The request trx shared memory length is 0.");
            return HLC_RETRY;
        }
        listenerData->flag = UBR_MSG_CHUNK_NONE;

        int rc = strncpy_s(curlistenerData->name, SHM_MAX_NAME_BUFF_LEN, listenerData->name, SHM_MAX_NAME_BUFF_LEN - 1);
        if (rc != 0) {
            HLC_LOG_ERROR("Copy local shared memory name failed, rc=%d.", rc);
            return HLC_ERR;
        }
        curlistenerData->len = listenerData->len;
        curlistenerData->connectTimeout = listenerData->connectTimeout;
        listener->epListenerBits &= ~(1U << idx);
        listener->readListenCurPos = (readListenCurPos + 1) % ALL_NODE_NUM;
        return HLC_OK;
    }
    listener->readListenCurPos = (readListenCurPos + 1) % ALL_NODE_NUM;
    HLC_LOG_INFO_LIMIT("No requests have arrived in the listener, listener name=%s.", listener->listenerShm.name);
    return HLC_RETRY;
}

static RETURN_CODE UbrServerTrxInit(UbrTrx *trx, SHM *localShm, SHM *remoteShm, const UbrListenerData *listenerData)
{
    RETURN_CODE rc = UbrTrxMapShm(trx, localShm, remoteShm); // ubrtrx映射共享内存
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map shared memory failed.");
        return rc;
    }

    uint32_t localDataMsgCap = (uint32_t)(trx->ubrRx.localDataQ.len / UBR_MULTI_BLOCK_MSG_LEN);
    uint32_t remoteDataMsgCap = (uint32_t)(trx->ubrTx.remoteDataQ.len / UBR_MULTI_BLOCK_MSG_LEN);
    trx->ubrRx.capacity = localDataMsgCap;
    trx->ubrTx.capacity = remoteDataMsgCap;
    rc = GetHlcDealMsgMaxCnt(trx->ubrRx.capacity, &trx->ubrRx.dealMsgMaxCnt);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Get hlc deal msg max cnt.");
        return rc;
    }
    PrewriteUbrRx(&trx->ubrRx); // 预写本端共享内存
    PrewriteUbrTx(&trx->ubrTx); // 预写对端共享内存

    ((UbrDataStatusQMsg *)(trx->ubrTx.localDataStatusQ.addr))->tail = remoteDataMsgCap - 1;
    ((UbrDataStatusQMsg *)(trx->ubrRx.remoteDataStatusQ.addr))->tail = localDataMsgCap - 1;

    if (UNLIKELY(UbrAddTimer(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Ubr add timer failed, localName=%s.", localShm->name);
        return HLC_ERR;
    }

    uint32_t connectTimeout = listenerData->connectTimeout;
    uint32_t acceptTimeout = g_hlcConfig->connectTimeout;
    uint32_t timeout = (acceptTimeout > connectTimeout) ? connectTimeout : acceptTimeout;
    ((UbrDataStatusQMsg *)(trx->ubrTx.localDataStatusQ.addr))->timeout = timeout;
    ((UbrDataStatusQMsg *)(trx->ubrRx.remoteDataStatusQ.addr))->timeout = timeout;

    UbrSetSleepTask(UBR_TASK_ACCEPT_MAP_AFTER);  // 设置ACCEPT流程在map对端后超时
    ((UbrEventQMsg *)(trx->ubrRx.remoteTxEventQ.addr))->flag = UBR_STATE_CONNECTED;
    uint64_t startTime = GetCurNanoSeconds();
    while (((UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr)->flag != UBR_STATE_CONNECTED) {
        if (HasTimedOut(startTime, timeout) != HLC_OK) {
            HLC_LOG_ERROR("%s wait for the peer to connect failed.", localShm->name);
            DeleteTimerSafe((uint32_t)trx->hbTimerFd);
            DeleteTimerSafe((uint32_t)trx->timerFd);
            return HLC_ERR_TIMEOUT;
        }
        usleep(1);
    }
    ((UbrEventQMsg *)trx->ubrTx.remoteRxEventQ.addr)->flag = UBR_STATE_CONNECTED;
    ((UbrEventQMsg *)trx->ubrRx.localRxEventQ.addr)->flag = UBR_STATE_CONNECTED;
    trx->ubrTx.trxState = UBR_STATE_CONNECTED;  //  设置ubrtrx状态为已连接
    trx->ubrRx.trxState = UBR_STATE_CONNECTED;
    return HLC_OK;
}

STATIC RETURN_CODE ApplyAcceptLocalShm(UbrListenerData *listenerData, SHM *localTrxShm)
{
    RETURN_CODE rc;
    char clientName[SHM_MAX_NAME_BUFF_LEN];
    rc = strncpy_s(clientName, SHM_MAX_NAME_BUFF_LEN, listenerData->name, SHM_MAX_NAME_BUFF_LEN - 1);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Copy client name failed, ret=%d.", rc);
        return HLC_ERR;
    }

    char *clientIpPort = strrchr(clientName, '_');
    if (clientIpPort != NULL) {
        *clientIpPort = '\0';
    }
    int result = snprintf_s(localTrxShm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s",
        clientName, SERVER_SHM_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy client shared memory name failed, ret=%d.", result);
        return HLC_ERR;
    }

    if (UNLIKELY((rc = ShmLocalCalloc(localTrxShm)) != HLC_OK)) {  // 本端共享内存
        HLC_LOG_ERROR("Trx apply local shared memory failed.");
        return rc;
    }
    return HLC_OK;
}

static RETURN_CODE ApplyAcceptLocalMetaShm(UbrListenerData *listenerData, SHM *localMetaTrxShm)
{
    RETURN_CODE rc;
    char clientName[SHM_MAX_NAME_BUFF_LEN];
    rc = strncpy_s(clientName, SHM_MAX_NAME_BUFF_LEN, listenerData->name, SHM_MAX_NAME_BUFF_LEN - 1);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Copy client name failed, ret=%d.", rc);
        return HLC_ERR;
    }

    char *clientIpPort = strrchr(clientName, '_');
    if (clientIpPort != NULL) {
        *clientIpPort = '\0';
    }
    int result = snprintf_s(localMetaTrxShm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s_META",
        clientName, SERVER_SHM_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy client shared memory name failed, ret=%d.", result);
        return HLC_ERR;
    }

    if (UNLIKELY((rc = ShmLocalCalloc(localMetaTrxShm)) != HLC_OK)) {  // 本端共享内存
        HLC_LOG_ERROR("Trx apply local meta shared memory failed.");
        return rc;
    }
    return HLC_OK;
}

typedef struct {
    SHM remoteTrxShm;
    SHM remoteMetaShm;
    SHM localTrxShm;
    SHM localMetaShm;
    UbrTrx *trx;
    uint32_t shmMask; /* bit0-3: remoteTrx/remoteMeta/localTrx/localMeta */
    bool trxAcquired;
} UbrAcceptResources;

static void FreeAcceptResources(UbrAcceptResources *res)
{
    if ((res->shmMask & (1U << 0)) != 0) {
        (void)ShmRemoteFree(&res->remoteTrxShm);
    }
    if ((res->shmMask & (1U << 1)) != 0) {
        (void)ShmRemoteFree(&res->remoteMetaShm);
    }
    if ((res->shmMask & (1U << 2)) != 0) {
        (void)ShmLocalFree(&res->localTrxShm);
    }
    if ((res->shmMask & (1U << 3)) != 0) {
        (void)ShmLocalFree(&res->localMetaShm);
    }
    if (res->trxAcquired) {
        UbrTrxFreeShm(res->trx);
        ReleaseUbrTrxFromMgr(res->trx);
    }
}

static RETURN_CODE ApplyAcceptRemoteShms(UbrListenerData *listenerData, uint32_t fd, UbrAcceptResources *res)
{
    res->remoteTrxShm = (SHM){NULL, listenerData->len, 0, {0}, fd}; // 对端共享内存
    int ret = strncpy_s(res->remoteTrxShm.name, SHM_MAX_NAME_BUFF_LEN, listenerData->name,
        SHM_MAX_NAME_BUFF_LEN - 1);
    if (ret != 0) {
        HLC_LOG_ERROR("Copy local shared memory name failed, ret=%d.", ret);
        return HLC_ERR;
    }
    RETURN_CODE rc = ShmRemoteMalloc(&res->remoteTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply remote shared memory failed.");
        return rc;
    }
    res->shmMask |= (1U << 0);

    char remoteMetaName[SHM_MAX_NAME_BUFF_LEN] = {0};
    ret = snprintf_s(remoteMetaName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_META",
        listenerData->name);
    if (UNLIKELY(ret < 0)) {
        HLC_LOG_ERROR("Generate remote meta shm name failed, ret=%d.", ret);
        return HLC_ERR;
    }
    res->remoteMetaShm = (SHM){NULL, listenerData->len, 0, {0}, fd}; // 对端Meta共享内存
    ret = strncpy_s(res->remoteMetaShm.name, SHM_MAX_NAME_BUFF_LEN, remoteMetaName, SHM_MAX_NAME_BUFF_LEN - 1);
    if (ret != 0) {
        HLC_LOG_ERROR("Copy remote meta shared memory name failed, ret=%d.", ret);
        return HLC_ERR;
    }
    UbrSetSleepTask(UBR_TASK_ACCEPT_MAP_FRONT); // 设置ACCEPT流程在map对端前超时
    rc = ShmRemoteMalloc(&res->remoteMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply remote meta shared memory failed.");
        return rc;
    }
    res->shmMask |= (1U << 1);
    return HLC_OK;
}

static RETURN_CODE ApplyAcceptLocalShms(UbrListenerData *listenerData, uint32_t fd, UbrAcceptResources *res)
{
    size_t localServerShmLen = (size_t)(g_hlcConfig->dataQueueSize) * MB_TO_BYTE;
    res->localTrxShm = (SHM){NULL, localServerShmLen, 0, {0}, fd}; // server端共享内存名称
    RETURN_CODE rc = ApplyAcceptLocalShm(listenerData, &res->localTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Apply accept local shm failed, local shm name=%s.", res->localTrxShm.name);
        return rc;
    }
    res->shmMask |= (1U << 2);

    size_t localMetaShmLen = (size_t)(g_hlcConfig->dataQueueSize) * MB_TO_BYTE;
    localMetaShmLen = (localMetaShmLen + SHM_ALLOC_SIZE - 1) / SHM_ALLOC_SIZE * SHM_ALLOC_SIZE;
    res->localMetaShm = (SHM){NULL, localMetaShmLen, 0, {0}, fd};
    rc = ApplyAcceptLocalMetaShm(listenerData, &res->localMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Apply accept local meta shm failed, local meta shm name=%s.", res->localMetaShm.name);
        return rc;
    }
    res->shmMask |= (1U << 3);
    return HLC_OK;
}

RETURN_CODE UbrListenerAccept(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr, const UbrTrxType type)
{
    if (UNLIKELY(listener == NULL || listener->listenerShm.addr == NULL)) {
        HLC_LOG_ERROR("The listener is null, listener fd=%u.", fd);
        return HLC_ERR;
    }
    UbrListenerData listenerData = {{0}, 0, 0, 0};
    RETURN_CODE rc = CheckListenerAcceptParam(listener, &listenerData);
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }
    HLC_LOG_INFO("Server accept: name=%s, len=%zu", listenerData.name, listenerData.len);

    UbrAcceptResources res = {0};
    rc = ApplyAcceptRemoteShms(&listenerData, fd, &res);
    if (UNLIKELY(rc != HLC_OK)) {
        goto cleanup;
    }
    rc = ApplyAcceptLocalShms(&listenerData, fd, &res);
    if (UNLIKELY(rc != HLC_OK)) {
        goto cleanup;
    }

    if (UNLIKELY((rc = AcquireUbrTrxFromMgr(ubrTrxPtr)) != HLC_OK)) {
        HLC_LOG_ERROR("Acquire ubrtrx failed.");
        goto cleanup;
    }
    res.trx = *ubrTrxPtr;
    res.trxAcquired = true;
    res.trx->type = type;

    rc = UbrTrxMapMetaShm(res.trx, &res.localMetaShm, &res.remoteMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Server trx map meta shm failed.");
        goto cleanup;
    }

    rc = UbrServerTrxInit(res.trx, &res.localTrxShm, &res.remoteTrxShm, &listenerData);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Server trx init failed.");
        goto cleanup;
    }
    ((UbrDataStatusQMsg *)(res.trx->ubrTx.localMetaStatusQ.addr))->tail = res.trx->ubrTx.metaCapacity - 1;
    ((UbrDataStatusQMsg *)(res.trx->ubrRx.remoteMetaStatusQ.addr))->tail = res.trx->ubrRx.metaCapacity - 1;

    HLC_LOG_INFO("Server listener accpet a request.");
    AcquireLinkInfoToMgr(listener->listenerShm.name, res.trx);
    return HLC_OK;

cleanup:
    FreeAcceptResources(&res);
    return rc;
}

RETURN_CODE IsUbrListenerNeedProcess(UbrListener *listener, uint32_t epEvent)
{
    if (UNLIKELY(listener == NULL)) {
        HLC_LOG_ERROR("The listen to be checked is NULL.");
        return HLC_ERR;
    }
    LOCK_GUARD(listener->listenerLock);
    if (UNLIKELY(listener->listenerShm.addr == NULL)) {
        HLC_LOG_ERROR("The listener shared memory is NULL.");
        return HLC_ERR;
    }

    UbrListenerData *listenerData = NULL;
    uint32_t readListenCurPos = listener->readListenCurPos;
    for (uint32_t i = 0; i < ALL_NODE_NUM; i++) {
        uint8_t idx = (readListenCurPos + i) % ALL_NODE_NUM;
        listenerData = (UbrListenerData *)listener->listenerShm.addr + idx;
        if (listenerData->flag != UBR_MSG_CHUNK_NONE && !(epEvent & EPOLLET)) {
            return HLC_OK;
        }
        if (listenerData->flag != UBR_MSG_CHUNK_NONE && (epEvent & EPOLLET) &&
            !((listener->epListenerBits >> idx) & 1U)) {
            listener->epListenerBits |= (1U << idx);
            return HLC_OK;
        }
    }
    return MPA_MUXER_NOT_READY;
}

