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

/* 判定本进程是否为 listener 的最后一个持有者，并原子递减 fork 共享引用计数（语义同 trx 侧
 * UbrTrxForkCloseIsLast，见 ubr_mgr.h UbrTrxForkBumpLiveTcpTrxs 说明）。计数位于 listenerShm 末尾
 * (UBR_LISTENER_FORK_REF_OFFSET)，0=单进程普通 listener；fork 后为 >=2，最后一个持有者（归 0）才释放
 * 命名对象，其余仅本地清理，避免先退出的一代销毁仍被其它代使用的 _LISTENER 对象。 */
STATIC bool UbrListenerForkIsLast(UbrListener *listener)
{
    /* 与 trx 同构的一次性决策：只允许一个线程/路径递减共享计数，后续复用终态。
     * listenerLock 已保证本进程内串行，这里沿用 trx 的状态机以保持语义一致。 */
    if (UNLIKELY(listener == NULL || listener->listenerShm.addr == NULL)) {
        return true;
    }
    for (;;) {
        int state = ATOMIC_LOAD(listener->forkCloseState);
        if (state == UBR_FORK_CLOSE_LAST) {
            return true;
        }
        if (state == UBR_FORK_CLOSE_NOT_LAST) {
            return false;
        }
        if (state == UBR_FORK_CLOSE_DECIDING) {
            asm volatile("yield");
            continue;
        }
        /* 与 trx 一致：DECIDING 到终态之间禁止线程取消，避免决策线程在发布结果前
         * 被 pthread_cancel，导致其它 close 线程永久自旋在 DECIDING。此处只做无阻塞
         * 原子操作，不得新增阻塞/取消点。 */
        int oldCancelState = PTHREAD_CANCEL_ENABLE;
        (void)pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &oldCancelState);
        int expected = UBR_FORK_CLOSE_UNDECIDED;
        if (!ATOMIC_COMPARE_EXCHANGE_STRONG(listener->forkCloseState, expected,
            UBR_FORK_CLOSE_DECIDING)) {
            (void)pthread_setcancelstate(oldCancelState, NULL);
            continue;
        }

        AtomicInt *cnt = (AtomicInt *)(listener->listenerShm.addr + UBR_LISTENER_FORK_REF_OFFSET);
        int cur = ATOMIC_LOAD(*cnt);
        bool isLast = false;
        for (;;) {
            if (cur <= 0) {
                isLast = true;
                break;
            }
            if (ATOMIC_COMPARE_EXCHANGE_STRONG(*cnt, cur, cur - 1)) {
                isLast = (cur - 1 == 0);
                break;
            }
            cur = ATOMIC_LOAD(*cnt);
        }
        if (isLast) {
            HLC_LOG_INFO("Fork-shared listener %s: last holder closed, free named shm.",
                listener->listenerShm.name);
        } else {
            HLC_LOG_INFO("Fork-shared listener %s: holder(s) remain, local-only close.",
                listener->listenerShm.name);
        }
        ATOMIC_STORE(listener->forkCloseState, isLast ? UBR_FORK_CLOSE_LAST : UBR_FORK_CLOSE_NOT_LAST);
        (void)pthread_setcancelstate(oldCancelState, NULL);
        return isLast;
    }
}

RETURN_CODE UbrListenerDestroy(UbrListener *listener)
{
    if (UNLIKELY(listener == NULL)) {
        HLC_LOG_ERROR("The listener is null.");
        return HLC_ERR;
    }
    LOCK_GUARD(listener->listenerLock);
    if (UNLIKELY(listener->listenerMgrIndex >= g_ubrMgr.listenerCap ||
        g_ubrMgr.listenerMgrUnitStatus == NULL ||
        g_ubrMgr.listenerMgrUnitStatus[listener->listenerMgrIndex] != UBR_MGR_UNIT_USED)) {
        /* 已释放/已关闭：destroy 幂等，重试路径直接返回成功。 */
        return HLC_OK;
    }
    RETURN_CODE rc = HLC_OK;
    UbrForkBarrierReadLock();
    if (UbrListenerForkIsLast(listener)) {
        rc = ShmLocalFree(&listener->listenerShm);
        if (UNLIKELY(rc == SHM_ERR_RESOURCE_ATTACHED)) {
            /* 已发布 LAST 终态，重试时 UbrListenerForkIsLast 不会再次访问已 unmap 的
             * shm 尾部计数；保留槽位以便调用方继续重试 deallocate。 */
        } else if (UNLIKELY(rc != HLC_OK)) {
            HLC_LOG_ERROR("Free listener shared memory failed, ret=%d.", rc);
        }
    } else {
        HLC_LOG_INFO("Fork-shared listener %s: local-only close, keep named shm for other holder(s).",
            listener->listenerShm.name);
    }
    UbrForkBarrierReadUnlock();
    if (rc != SHM_ERR_RESOURCE_ATTACHED) {
        /* ATTACHED 表示命名对象仍被其它进程 attach，调用方会重试；重试期间必须保留
         * listener 槽位，否则第二次 UbrListenerDestroy 会操作已释放/可能被复用的槽位。 */
        ReleaseUbrListenerFromMgr(listener);
    }
    return rc;
}

/* 丢弃一条非法请求：清除标志位与 epoll 位图，避免后续反复处理同一条脏数据 */
static void RejectListenerData(UbrListener *listener, UbrListenerData *listenerData, uint8_t idx)
{
    listenerData->flag = UBR_MSG_CHUNK_NONE;
    listener->epListenerBits &= ~(1U << idx);
}

/* 校验对端写入的建链请求：长度需在 [最小分配粒度, 最大队列长度] 内，
 * 名称需符合白名单格式。非法请求会被丢弃并返回 HLC_ERR。 */
static RETURN_CODE CheckListenerDataValid(UbrListener *listener, UbrListenerData *listenerData, uint8_t idx)
{
    if (UNLIKELY(listenerData->len < (size_t)SHM_ALLOC_UNIT_SIZE)) {
        HLC_LOG_ERROR("The request trx shared memory length=%zu is less than the minimum %d.",
            listenerData->len, SHM_ALLOC_UNIT_SIZE);
    } else if (UNLIKELY(listenerData->len > (size_t)DATA_QUEUE_MAX_SIZE * MB_TO_BYTE)) {
        HLC_LOG_ERROR("The request trx shared memory length=%zu exceeds the maximum.", listenerData->len);
    } else if (UNLIKELY(CheckShmNameFormat(listenerData->name) != HLC_OK)) {
        HLC_LOG_ERROR("The request trx shared memory name is invalid.");
    } else {
        return HLC_OK;
    }
    RejectListenerData(listener, listenerData, idx);
    return HLC_ERR;
}

/* 将一条合法的建链请求拷贝到出参，并推进读游标 */
static RETURN_CODE CopyListenerData(UbrListener *listener, const UbrListenerData *listenerData,
    UbrListenerData *curlistenerData, uint8_t idx, uint32_t readListenCurPos)
{
    int rc = strncpy_s(curlistenerData->name, SHM_MAX_NAME_BUFF_LEN, listenerData->name, SHM_MAX_NAME_BUFF_LEN - 1);
    if (UNLIKELY(rc != 0)) {
        HLC_LOG_ERROR("Copy local shared memory name failed, rc=%d.", rc);
        return HLC_ERR;
    }
    curlistenerData->len = listenerData->len;
    curlistenerData->connectTimeout = listenerData->connectTimeout;
    listener->epListenerBits &= ~(1U << idx);
    listener->readListenCurPos = (readListenCurPos + 1) % ALL_NODE_NUM;
    return HLC_OK;
}

STATIC RETURN_CODE CheckListenerAcceptParam(UbrListener *listener, UbrListenerData *curlistenerData)
{
    if (UNLIKELY(listener == NULL || listener->listenerShm.addr == NULL || curlistenerData == NULL)) {
        HLC_LOG_ERROR("Invalid listener or curlistenerData.");
        return HLC_ERR;
    }
    LOCK_GUARD(listener->listenerLock);
    if (UNLIKELY(listener->listenerShm.addr == NULL)) {
        HLC_LOG_ERROR("The listener shared memory is null.");
        return HLC_ERR;
    }
    uint32_t readListenCurPos = listener->readListenCurPos;
    for (uint32_t i = 0; i < ALL_NODE_NUM; i++) {
        uint8_t idx = (readListenCurPos + i) % ALL_NODE_NUM;
        UbrListenerData *listenerData = (UbrListenerData *)listener->listenerShm.addr + idx;
        if (listenerData->flag == UBR_MSG_CHUNK_NONE) {
            continue;
        }
        if (UNLIKELY(listenerData->name == NULL)) {
            HLC_LOG_ERROR("The request has no ubr name.");
            RejectListenerData(listener, listenerData, idx);
            continue;
        }
        if (UNLIKELY(CheckListenerDataValid(listener, listenerData, idx) != HLC_OK)) {
            continue;
        }
        listenerData->flag = UBR_MSG_CHUNK_NONE;
        return CopyListenerData(listener, listenerData, curlistenerData, idx, readListenCurPos);
    }
    listener->readListenCurPos = (readListenCurPos + 1) % ALL_NODE_NUM;
    HLC_LOG_INFO_LIMIT("No requests have arrived in the listener, listener name=%s.", listener->listenerShm.name);
    return HLC_RETRY;
}

static RETURN_CODE MapServerTrxShm(UbrTrx *trx, SHM *localShm, SHM *remoteShm, SHM *localMetaShm, SHM *remoteMetaShm)
{
    RETURN_CODE rc = UbrTrxMapShm(trx, localShm, remoteShm); // ubrtrx映射共享内存
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map shared memory failed.");
        return rc;
    }
    rc = UbrTrxMapMetaShm(trx, localMetaShm, remoteMetaShm);    // ubrtrx映射Meta共享内存
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map shared memory failed.");
        return rc;
    }
    ((UbrDataStatusQMsg *)(trx->ubrTx.localMetaStatusQ.addr))->tail = trx->ubrTx.metaCapacity - 1;
    ((UbrDataStatusQMsg *)(trx->ubrRx.remoteMetaStatusQ.addr))->tail = trx->ubrRx.metaCapacity - 1;
    ((UbrDataStatusQMsg *)(trx->ubrTx.localDataStatusQ.addr))->tail = trx->ubrTx.capacity - 1;
    ((UbrDataStatusQMsg *)(trx->ubrRx.remoteDataStatusQ.addr))->tail = trx->ubrRx.capacity - 1;
    return HLC_OK;
}

static RETURN_CODE ConnectServerTrx(UbrTrx *trx, SHM *localShm, const UbrListenerData *listenerData)
{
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

STATIC RETURN_CODE UbrServerTrxInit(UbrTrx *trx, SHM *localShm, SHM *remoteShm, SHM *localMetaShm, SHM *remoteMetaShm,
    const UbrListenerData *listenerData)
{
    RETURN_CODE rc = MapServerTrxShm(trx, localShm, remoteShm, localMetaShm, remoteMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }

    rc = GetHlcDealMsgMaxCnt(trx->ubrRx.capacity, &trx->ubrRx.dealMsgMaxCnt);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Get hlc deal msg max cnt.");
        return rc;
    }
    PrewriteUbrRx(&trx->ubrRx); // 预写本端共享内存
    PrewriteUbrTx(&trx->ubrTx); // 预写对端共享内存

    if (UNLIKELY(UbrAddTimer(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Ubr add timer failed, localName=%s.", localShm->name);
        return HLC_ERR;
    }

    rc = ConnectServerTrx(trx, localShm, listenerData);
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }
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

static RETURN_CODE ApplyAcceptLocalMetaShm(const SHM *localTrxShm, SHM *localMetaShm)
{
    RETURN_CODE rc;
    int ret = snprintf_s(localMetaShm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
        "%s_META", localTrxShm->name);
    if (UNLIKELY(ret < 0)) {
        HLC_LOG_ERROR("Copy local meta shm name failed, ret=%d.", ret);
        return HLC_ERR;
    }
 
    if (UNLIKELY((rc = ShmLocalCalloc(localMetaShm)) != HLC_OK)) {  // 本端共享内存
        HLC_LOG_ERROR("Trx apply local meta shared memory failed.");
        return rc;
    }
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
    HLC_LOG_INFO("Server start to accept, listenerName=%s, connectName=%s",
        listener->listenerShm.name, listenerData.name);

    SHM remoteTrxShm = {NULL, listenerData.len, 0, {0}, fd};
    int ret = strncpy_s(remoteTrxShm.name, SHM_MAX_NAME_BUFF_LEN, listenerData.name, SHM_MAX_NAME_BUFF_LEN - 1);
    if (ret != 0) {
        HLC_LOG_ERROR("Copy local shared memory name failed, ret=%d.", ret);
        return HLC_ERR;
    }
    if (UNLIKELY((rc = ShmRemoteMalloc(&remoteTrxShm)) != HLC_OK)) {  // 对端共享内存
        HLC_LOG_ERROR("Trx apply remote shared memory failed.");
        return rc;
    }

    SHM remoteMetaShm = {NULL, listenerData.len, 0, {0}, fd};
    ret = snprintf_s(remoteMetaShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_META",
        listenerData.name);
    if (UNLIKELY(ret < 0)) {
        HLC_LOG_ERROR("Generate remote meta shm name failed, ret=%d.", ret);
        ShmRemoteFree(&remoteTrxShm);
        return HLC_ERR;
    }
    if (UNLIKELY((rc = ShmRemoteMalloc(&remoteMetaShm)) != HLC_OK)) {  // 对端Meta共享内存
        HLC_LOG_ERROR("Trx apply remote meta shared memory failed.");
        ShmRemoteFree(&remoteTrxShm);
        return rc;
    }

    size_t localServerShmLen = (size_t)(g_hlcConfig->dataQueueSize) * MB_TO_BYTE;
    SHM localTrxShm = {NULL, localServerShmLen, 0, {0}, fd}; // server端共享内存名称
    rc = ApplyAcceptLocalShm(&listenerData, &localTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Apply accept local shm failed, local shm name=%s.", localTrxShm.name);
        ShmRemoteFree(&remoteTrxShm);
        ShmRemoteFree(&remoteMetaShm);
        return rc;
    }

    size_t localMetaShmLen = (size_t)(g_hlcConfig->dataQueueSize) * MB_TO_BYTE;
    localMetaShmLen = (localMetaShmLen + SHM_ALLOC_SIZE - 1) / SHM_ALLOC_SIZE * SHM_ALLOC_SIZE;
    SHM localMetaShm = {NULL, localMetaShmLen, 0, {0}, fd};
    rc = ApplyAcceptLocalMetaShm(&localTrxShm, &localMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Apply accept local meta shm failed, local meta shm name=%s.", localMetaShm.name);
        ShmRemoteFree(&remoteTrxShm);
        ShmRemoteFree(&remoteMetaShm);
        ShmLocalFree(&localTrxShm);
        return rc;
    }

    if (UNLIKELY((rc = AcquireUbrTrxFromMgr(ubrTrxPtr)) != HLC_OK)) {
        HLC_LOG_ERROR("Acquire ubrtrx failed.");
        ShmRemoteFree(&remoteTrxShm);
        ShmRemoteFree(&remoteMetaShm);
        ShmLocalFree(&localTrxShm);
        ShmLocalFree(&localMetaShm);
        return rc;
    }
    UbrTrx *trx = *ubrTrxPtr;
    trx->type = type;
    rc = UbrServerTrxInit(trx, &localTrxShm, &remoteTrxShm, &localMetaShm, &remoteMetaShm, &listenerData);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Server trx init failed.");
        UbrTrxStopTimers(trx);
        ATOMIC_STORE(trx->destroying, 1);
        ShmRemoteFree(&remoteTrxShm);
        ShmRemoteFree(&remoteMetaShm);
        UbrTrxFreeShm(trx);
        ATOMIC_STORE(trx->refCnt, 0);
        (void)ReleaseUbrTrxFromMgr(trx);
        return rc;
    }

    HLC_LOG_INFO("Server listener accept a request, listenerName=%s, fd=%d, connectName=%s",
        listener->listenerShm.name, fd, listenerData.name);
    AcquireLinkInfoToMgr(listener->listenerShm.name, trx);
    return HLC_OK;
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

