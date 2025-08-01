/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <string.h>
#include <unistd.h>
#include <sys/timerfd.h>
#include "securec.h"
#include "ubr_mgr.h"
#include "shm_mgr.h"
#include "timer_mgr.h"
#include "ubr_trx.h"
#include "log.h"
#include "thread_lock.h"
#include "ubr_listener.h"

UbrListener *UbrListenerCreate(const char *listenerName)
{
    UbrListener *listener = NULL;
    RETURN_CODE rc = AcquireUbrListenerFromMgr(&listener);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Acquire listener failed.");
        return NULL;
    }
    errno_t ret = strcpy_s(listener->listenerShm.name, SHM_MAX_NAME_BUFF_LEN, listenerName);
    if (UNLIKELY(ret != EOK)) {
        HLC_LOG_ERROR("Copy listener shared memory name failed, ret=%d.", ret);
        ReleaseUbrListenerFromMgr(listener);
        return NULL;
    }
    listener->listenerShm.len = SHM_ALLOC_SIZE;
    listener->listenerShm.fd = 0;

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
    ShmLocalFree(&listener->listenerShm);
    ReleaseUbrListenerFromMgr(listener);
    return HLC_OK;
}

static RETURN_CODE CheckListenerAcceptParam(UbrListener *listener)
{
    if (UNLIKELY(listener == NULL)) {
        HLC_LOG_ERROR("The listener is null.");
        return HLC_ERR;
    }
    UbrListenerData *listenerData = (UbrListenerData *)listener->listenerShm.addr;
    if (listenerData->flag == UBR_MSG_CHUNK_NONE) {
        HLC_LOG_INFO("No requests have arrived in the listener.");
        return HLC_RETRY;
    }
    if (UNLIKELY(listenerData->clientData.name == NULL)) {
        HLC_LOG_ERROR("The request has no ubr name.");
        return HLC_ERR;
    }
    if (UNLIKELY(listenerData->clientData.len == 0)) {
        HLC_LOG_ERROR("The request trx shared memory length is 0.");
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE UbrServerTrxInit(UbrTrx *trx, SHM *localShm, SHM *remoteShm)
{
    RETURN_CODE rc = UbrTrxMapShm(trx, localShm, remoteShm); // ubrtrx映射共享内存
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map shared memory failed.");
        return rc;
    }
    trx->ubrTx.capacity = (uint32_t)((localShm->len - DATAQ_ADDR_OFFSET) / UBR_MSG_LEN - 1);
    trx->ubrRx.capacity = (uint32_t)((remoteShm->len - DATAQ_ADDR_OFFSET) / UBR_MSG_LEN - 1);
    // [tmp]当前对端与本端dataQ长度相等，后续修改
    rc = GetHlcDealMsgMaxCnt(trx->ubrRx.capacity, &trx->ubrRx.dealMsgMaxCnt);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Get hlc deal msg max cnt.");
        return rc;
    }
    ((UbrDataStatusQMsg *)(trx->ubrTx.localDataStatusQ.addr))->tail = 0;
    ((UbrEventQMsg *)(trx->ubrRx.remoteTxEventQ.addr))->flag = UBR_STATE_CONNECTED;
    // [tmp]后续改为超时等待
    while (((UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr)->flag != UBR_STATE_CONNECTED) {
        HLC_LOG_INFO_LIMIT("Wait for the peer to be ready.");
        usleep(10000);  // 10000us => 10ms
    }
    rc = UbrAddCloseTimer(trx);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Ubr add close timer failed.");
        return rc;
    }
    return HLC_OK;
}

RETURN_CODE UbrListenerAccept(UbrListener *listener, UbrTrx **ubrTrxPtr)
{
    RETURN_CODE rc = CheckListenerAcceptParam(listener);
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }
    UbrListenerData *listenerData = (UbrListenerData *)listener->listenerShm.addr;
    SHM remoteTrxShm = listenerData->clientData;
    remoteTrxShm.fd = 0;
    listenerData->flag = UBR_MSG_CHUNK_NONE;
    rc = ShmRemoteMalloc(&remoteTrxShm);    // 对端共享内存
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply remote shared memory failed.");
        return rc;
    }
    SHM localTrxShm = {NULL, listenerData->clientData.len, 0, SERVER_SHM_NAME, 0}; // [tmp]server端共享内存名称
    rc = ShmLocalCalloc(&localTrxShm);  // 本端共享内存
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply local shared memory failed.");
        ShmRemoteFree(&remoteTrxShm);
        return rc;
    }
    rc = AcquireUbrTrxFromMgr(ubrTrxPtr);   // 申请ubrtrx
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Acquire ubrtrx failed.");
        ShmLocalFree(&localTrxShm);
        ShmRemoteFree(&remoteTrxShm);
        return rc;
    }
    UbrTrx *trx = *ubrTrxPtr;
    rc = UbrServerTrxInit(trx, &localTrxShm, &remoteTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Server trx init failed.");
        ShmLocalFree(&localTrxShm);
        ShmRemoteFree(&remoteTrxShm);
        ReleaseUbrTrxFromMgr(trx);
        return rc;
    }
    HLC_LOG_INFO("Server listener accpet a request.");
    return HLC_OK;
}

