/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <unistd.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <time.h>
#include <stdbool.h>
#include <string.h>
#include <sys/epoll.h>
#include "securec.h"
#include "sock_unix.h"
#include "shm_mgr.h"
#include "ubr_mgr.h"
#include "timer_mgr.h"
#include "hlc_config.h"
#include "statistics.h"
#include "validation_utils.h"
#include "udp_mgr.h"
#include "ubr_util.h"
#include "ubr_trx.h"

pthread_mutex_t g_listenerMutexListLock = PTHREAD_MUTEX_INITIALIZER;
static ListenerMutexNode *g_listenerMutexList = NULL;
uint32_t g_sleepTime[UBR_TASK_STEP_NUM] = {0};
AtomicInt g_ubrAsyncClearNum = ATOMIC_VAR_INIT(0);
extern RETURN_CODE(*g_beforeSocketClose)(Socket*);
extern RETURN_CODE(*g_afterSocketClose)(Socket*);
extern RETURN_CODE(*g_afterUdpClose)(const char *, Socket*);

pthread_mutex_t *GetListenerMutex(const char *listenerMutexName)
{
    pthread_mutex_t *mutex = NULL;
    LOCK_GUARD(g_listenerMutexListLock);
    ListenerMutexNode *cur = g_listenerMutexList;
    while (cur != NULL) {
        if (strncmp(cur->mutexName, listenerMutexName, SHM_MAX_NAME_BUFF_LEN) == 0) {
            mutex = &cur->mutex;
            return mutex;
        }
        cur = cur->next;
    }
    ListenerMutexNode *newNode = (ListenerMutexNode *)malloc(sizeof(ListenerMutexNode));
    if (newNode == NULL) {
        HLC_LOG_ERROR("Malloc listener mutex node failed, listener mutex name=%s.", listenerMutexName);
        return NULL;
    }
 
    if (memset_s(newNode, sizeof(ListenerMutexNode), 0, sizeof(ListenerMutexNode)) != 0) {
        HLC_LOG_ERROR("Memset listener mutex node failed, listener mutex name=%s.", listenerMutexName);
        FREE_PTR(newNode);
        return NULL;
    }
 
    if (strncpy_s(newNode->mutexName, SHM_MAX_NAME_BUFF_LEN, listenerMutexName, SHM_MAX_NAME_BUFF_LEN - 1) != 0) {
        HLC_LOG_ERROR("Strncpy listener mutex name failed, listener mutex name=%s.", listenerMutexName);
        FREE_PTR(newNode);
        return NULL;
    }
 
    if (pthread_mutex_init(&newNode->mutex, NULL) != 0) {
        HLC_LOG_ERROR("Init listener mutex failed, listener mutex name=%s.", listenerMutexName);
        FREE_PTR(newNode);
        return NULL;
    }
 
    newNode->next = g_listenerMutexList;
    g_listenerMutexList = newNode;
    mutex = &newNode->mutex;
    return mutex;
}
 
void ListenerMutexListFree(void)
{
    LOCK_GUARD(g_listenerMutexListLock);
    ListenerMutexNode *cur = g_listenerMutexList;
    while (cur != NULL) {
        ListenerMutexNode *next = cur->next;
        if (pthread_mutex_destroy(&cur->mutex) != 0) {
            HLC_LOG_ERROR("Destroy listener mutex failed, current mutex name=%s", cur->mutexName);
        }
        free(cur);
        cur = next;
    }
    g_listenerMutexList = NULL;
}

STATIC RETURN_CODE UbrTrxMapLocalShm(UbrTrx *trx, SHM *localShm)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx map Shared memory failed, trx is null.");
        return HLC_ERR;
    }
    // 映射本端
    if (UNLIKELY(localShm == NULL)) {
        HLC_LOG_ERROR("Trx map Shared memory failed, localShm is null.");
        return HLC_ERR;
    }
    trx->localShm = *localShm;
    trx->ubrTx.localTxEventQ.addr = localShm->addr + TX_EVENTQ_ADDR_OFFSET;
    trx->ubrTx.localTxEventQ.len = UBR_EVENTQ_LEN;
    trx->ubrRx.localRxEventQ.addr = localShm->addr + RX_EVENTQ_ADDR_OFFSET;
    trx->ubrRx.localRxEventQ.len = UBR_EVENTQ_LEN;
    trx->ubrTx.localDataStatusQ.addr = localShm->addr + DATASTATUSQ_ADDR_OFFSET;
    trx->ubrTx.localDataStatusQ.len = UBR_DATASTATUSQ_LEN;
    size_t addrAlignedOffset = Aligned64Offset(localShm->addr + DATAQ_ADDR_OFFSET); // assert offset+base < len
    HLC_DEBUG_LOG("UbrRx's localDataQ address will aligned with offset=%zu.", addrAlignedOffset);
    trx->ubrRx.localDataQ.addr = localShm->addr + DATAQ_ADDR_OFFSET + addrAlignedOffset;
    trx->ubrRx.localDataQ.len = localShm->len - DATAQ_ADDR_OFFSET - addrAlignedOffset;
    return HLC_OK;
}

STATIC RETURN_CODE UbrTrxMapRemoteShm(UbrTrx *trx, SHM *remoteShm)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx map Shared memory failed, trx is null.");
        return HLC_ERR;
    }
    // 映射对端
    if (UNLIKELY(remoteShm == NULL)) {
        HLC_LOG_ERROR("Trx map Shared memory failed, remoteShm is null.");
        return HLC_ERR;
    }
    trx->remoteShm = *remoteShm;
    trx->ubrRx.remoteTxEventQ.addr = remoteShm->addr + TX_EVENTQ_ADDR_OFFSET;
    trx->ubrRx.remoteTxEventQ.len = UBR_EVENTQ_LEN;
    trx->ubrTx.remoteRxEventQ.addr = remoteShm->addr + RX_EVENTQ_ADDR_OFFSET;
    trx->ubrTx.remoteRxEventQ.len = UBR_EVENTQ_LEN;
    trx->ubrRx.remoteDataStatusQ.addr = remoteShm->addr + DATASTATUSQ_ADDR_OFFSET;
    trx->ubrRx.remoteDataStatusQ.len = UBR_DATASTATUSQ_LEN;
    size_t addrAlignedOffset = Aligned64Offset(remoteShm->addr + DATAQ_ADDR_OFFSET); // assert offset+base < len
    HLC_DEBUG_LOG("UbrTx's remoteDataQ will aligned with offset=%zu.", addrAlignedOffset);
    trx->ubrTx.remoteDataQ.addr = remoteShm->addr + DATAQ_ADDR_OFFSET + addrAlignedOffset;
    trx->ubrTx.remoteDataQ.len = remoteShm->len - DATAQ_ADDR_OFFSET - addrAlignedOffset;
    return HLC_OK;
}

RETURN_CODE UbrTrxMapShm(UbrTrx *trx, SHM *localShm, SHM *remoteShm)
{
    RETURN_CODE rc = UbrTrxMapLocalShm(trx, localShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map local shared memory failed.");
        return rc;
    }
    rc = UbrTrxMapRemoteShm(trx, remoteShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map remote shared memory failed.");
        return rc;
    }
    return HLC_OK;
}

STATIC RETURN_CODE ApplyAndMapLocalShm(UbrTrx *trx, SHM *localTrxShm, const char *localName)
{
    if (UNLIKELY(trx == NULL || localTrxShm == NULL)) {
        HLC_LOG_ERROR("Trx map Shared memory failed, trx is null, localName=%s.", localName);
        return HLC_ERR;
    }
    int result = snprintf_s(localTrxShm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s_%s",
        SHM_NAME_PREFIX, localName, CLIENT_SHM_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy client localTrx shared memory name failed, localName=%s, ret=%d.", localName, result);
        return HLC_ERR;
    }

    RETURN_CODE rc = ShmLocalCalloc(localTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply local shared memory failed, local shm name=%s.", localTrxShm->name);
        if (rc == SHM_ERR_EXIST || rc == SHM_ERR_NOT_FOUND) {
            rc = UBR_ERR_ADDR_IN_USE;
        }
        ReleaseUbrTrxFromMgr(trx);
        return rc;
    }
    rc = UbrTrxMapLocalShm(trx, localTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map local shared memory failed, local shm name=%s.", localTrxShm->name);
        ShmLocalFree(localTrxShm);
        ReleaseUbrTrxFromMgr(trx);
        return rc;
    }
    ((UbrDataStatusQMsg *)trx->ubrTx.localDataStatusQ.addr)->timeout = g_hlcConfig->connectTimeout;
    trx->ubrRx.capacity = (uint32_t)(trx->ubrRx.localDataQ.len / UBR_MSG_LEN);
    rc = GetHlcDealMsgMaxCnt(trx->ubrRx.capacity, &trx->ubrRx.dealMsgMaxCnt);
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("Get hlc deal msg max cnt, local shm name=%s.", localTrxShm->name);
        ShmLocalFree(localTrxShm);
        ReleaseUbrTrxFromMgr(trx);
        return rc;
    }
    return HLC_OK;
}

STATIC RETURN_CODE ApplyAndMapRemoteShm(UbrTrx *trx, SHM *remoteTrxShm)
{
    RETURN_CODE rc = ShmRemoteMalloc(remoteTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply remote shared memory failed.");
        return rc;
    }
    rc = UbrTrxMapRemoteShm(trx, remoteTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map shared memory failed.");
        ShmRemoteFree(remoteTrxShm);
        return rc;
    }
    trx->ubrTx.capacity = (uint32_t)(trx->ubrTx.remoteDataQ.len / UBR_MSG_LEN);
    return HLC_OK;
}

static RETURN_CODE CheckTrxConnectParam(const char *listenerName, const char *localName)
{
    if (UNLIKELY(listenerName == NULL)) {
        HLC_LOG_ERROR("The request listener name is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(localName == NULL)) {
        HLC_LOG_ERROR("The request trx shared memory name is null.");
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE AcquireFileLock(const char* listenerName, int* lockFd, mode_t mode)
{
    struct stat st;
    if (stat(LOCK_FILE_DIR_PATH, &st) != 0 || !S_ISDIR(st.st_mode)) {
        if (mkdir(LOCK_FILE_DIR_PATH, LOCK_FILE_DIR_MODE) == -1) {
            HLC_LOG_ERROR("Failed to create directory.path=%s, errno= %d", LOCK_FILE_DIR_PATH, errno);
            return HLC_ERR;
        }
    }

    char lockFilePath[LOCK_FILE_PATH_LEN] = {0};
    int result = snprintf_s(lockFilePath, LOCK_FILE_PATH_LEN, LOCK_FILE_PATH_LEN - 1, "%s/%s%s",
        LOCK_FILE_DIR_PATH, listenerName, LOCK_FILE_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Failed to generate lock file path. Path: %s, Ret: %d", lockFilePath, result);
        return HLC_ERR;
    }

    uint64_t startTime = GetCurNanoSeconds();

    *lockFd = open(lockFilePath, O_RDWR | O_CREAT | O_NONBLOCK, mode);
    if (*lockFd == -1) {
        if (errno == EACCES || errno == EPERM) {
            if (unlink(lockFilePath) == 0) {
                HLC_LOG_ERROR("Removed lock file due to permission issues. Path: %s", lockFilePath);
            } else {
                HLC_LOG_ERROR("Failed to remove lock file. Path: %s, Errno: %d", lockFilePath, errno);
            }
        }
        HLC_LOG_ERROR("Failed to open lock file. Path: %s, Errno: %d", lockFilePath, errno);
        return HLC_ERR;
    }

    while (flock(*lockFd, LOCK_EX | LOCK_NB) != 0) {
        if (errno != EWOULDBLOCK) {
            HLC_LOG_ERROR("Failed to acquire lock. Path: %s, Errno: %d", lockFilePath, errno);
            sys_close(*lockFd);
            *lockFd = -1;
            return HLC_ERR;
        }
        HLC_LOG_INFO_LIMIT("Resource locked by another process. Try again later.");
        if (HasTimedOut(startTime, g_hlcConfig->connectTimeout) != HLC_OK) {
            HLC_LOG_ERROR("Aquire Lock failed, task time out.");
            sys_close(*lockFd);
            *lockFd = -1;
            return HLC_ERR_TIMEOUT;
        }
        usleep(1);
    }

    return HLC_OK;
}

void ReleaseFileLock(int lockFd)
{
    if (lockFd == -1) {
        HLC_LOG_WARN("Invalid file descriptor.");
        return;
    }

    if (flock(lockFd, LOCK_UN) == -1) {
        HLC_LOG_ERROR("Failed to release lock. Errno: %d", errno);
    }

    if (sys_close(lockFd) == -1) {
        HLC_LOG_ERROR("Failed to close lock file. Errno: %d", errno);
    }
    return;
}

RETURN_CODE UbrAddTimer(UbrTrx *trx)
{
    if (UNLIKELY(UbrAddCloseTimer(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Ubr %s add closed timer failed.", trx->localShm.name);
        return HLC_ERR;
    }

    if (UNLIKELY(UbrAddHBTimer(trx) != HLC_OK)) {
        DeleteTimerSafe((uint32_t)trx->timerFd);
        HLC_LOG_ERROR("Ubr %s add heartbeat timer failed.", trx->localShm.name);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE UbrMapRemoteShmAddTimer(SHM *localTrxShm, UbrTrx *trx, const char *localName)
{
    uint64_t startTime = GetCurNanoSeconds();

    size_t remoteServerLen = UBR_MSG_LEN * (((UbrDataStatusQMsg *)(trx->ubrTx.localDataStatusQ.addr))->tail + 1) +
        UBR_MSG_LEN * ((DATAQ_ADDR_OFFSET / UBR_MSG_LEN) + 1);
    SHM remoteTrxShm = {NULL, remoteServerLen, 0, {0}, localTrxShm->fd};
    int result = snprintf_s(remoteTrxShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s_%s",
        SHM_NAME_PREFIX, localName, SERVER_SHM_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy server shared memory name failed, localName=%s, ret=%d.", localName, result);
        return HLC_ERR;
    }
    UbrSetSleepTask(UBR_TASK_CONNECT_MAP_FRONT); // 设置connect流程在map对端前超时
    RETURN_CODE rc = ApplyAndMapRemoteShm(trx, &remoteTrxShm);  // 映射对端共享内存
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Connect Trx map shared memory failed, remote shm=%s.", remoteTrxShm.name);
        return rc;
    }

    if (UNLIKELY(UbrAddTimer(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Ubr add timer failed, localName=%s.", localName);
        ShmRemoteFree(&remoteTrxShm);
        return HLC_ERR;
    }

    UbrSetSleepTask(UBR_TASK_CONNECT_MAP_AFTER); // 设置connect流程在map对端后超时

    uint32_t timeout = ((UbrDataStatusQMsg *)(trx->ubrTx.localDataStatusQ.addr))->timeout;
    if (HasTimedOut(startTime, timeout) != HLC_OK) {
        HLC_LOG_ERROR("Local shm %s wait for connect remote map timeout.", localTrxShm->name);
        DeleteTimerSafe((uint32_t)trx->hbTimerFd);
        DeleteTimerSafe((uint32_t)trx->timerFd);
        ShmRemoteFree(&remoteTrxShm);
        return HLC_ERR_TIMEOUT;
    }

    return HLC_OK;
}

STATIC RETURN_CODE UbrTrxWriteListenerQ(UbrTrx *trx, SHM *listenerQShm, SHM *localTrxShm,
    uint32_t connectTimeout, const char *localName)
{
    UbrListenerData *writePosListenQ = (UbrListenerData *)listenerQShm->addr + g_hlcConfig->nodeLocation;
    UbrListenerData writePosMsg = {{0}, localTrxShm->len, UBR_MSG_CHUNK_EXIST, connectTimeout};
    int ret = strncpy_s(writePosMsg.name, SHM_MAX_NAME_BUFF_LEN, localTrxShm->name, SHM_MAX_NAME_BUFF_LEN - 1);
    if (ret != 0) {
        HLC_LOG_ERROR("Copy local shared memory name failed, ret=%d.", ret);
        return HLC_ERR;
    }
    Copy64Byte((int8_t *)writePosListenQ, (int8_t *)&writePosMsg);

    uint64_t startTime = GetCurNanoSeconds();
    while (((UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr)->flag != UBR_STATE_CONNECTED) {
        if (HasTimedOut(startTime, connectTimeout) != HLC_OK) {
            HLC_LOG_ERROR("%s wait for the peer to accept timeout.", localTrxShm->name);
            if (memset_s(writePosListenQ, sizeof(UbrListenerData), 0, sizeof(UbrListenerData)) != EOK) {
                HLC_LOG_ERROR("Connect trx %s memset_s failed.", localName);
            }
            return HLC_ERR_TIMEOUT;
        }
        usleep(1);
    }

    errno_t err = memset_s(writePosListenQ, sizeof(UbrListenerData), 0, sizeof(UbrListenerData));
    if (err != EOK) {
        HLC_LOG_ERROR("Connect trx %s memset_s failed, err = %d.", localName, err);
        return HLC_ERR;
    }
    return HLC_OK;
}

STATIC RETURN_CODE UbrTrxConnectReq(SHM *listenerQShm, SHM *localTrxShm, UbrTrx *trx, const char *localName)
{
    pthread_mutex_t *listenerMutex = GetListenerMutex(listenerQShm->name);
    if (UNLIKELY(listenerMutex == NULL)) {
        HLC_LOG_ERROR("Get listener mutex failed, listenerShmName=%s.", listenerQShm->name);
        return HLC_ERR;
    }
    LOCK_GUARD(*listenerMutex);
    uint32_t connectTimeout = g_hlcConfig->connectTimeout;
    if (trx->type == UDP_QUICK_TRX) {
        connectTimeout = 1;
        trx->type = UDP_TRX; // UDP_QUICK_TRX仅用于修改timeout值
    }

    RETURN_CODE rc = UbrTrxWriteListenerQ(trx, listenerQShm, localTrxShm, connectTimeout, localName);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Ubr trx write listener shm or wait accept fail, local name=%s, rc=%d", localTrxShm->name, rc);
        return rc;
    }

    rc = UbrMapRemoteShmAddTimer(localTrxShm, trx, localName);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Connect Trx failed, local shm name=%s", localTrxShm->name);
        return rc;
    }
    PrewriteUbrRx(&trx->ubrRx); // 预写本端共享内存
    PrewriteUbrTx(&trx->ubrTx); // 预写对端共享内存
    ((UbrEventQMsg *)trx->ubrRx.remoteTxEventQ.addr)->flag = UBR_STATE_CONNECTED; // 通知对端本端已经准备好
    ((UbrEventQMsg *)trx->ubrRx.localRxEventQ.addr)->flag = UBR_STATE_CONNECTED;
    trx->ubrTx.trxState = UBR_STATE_CONNECTED; // 设置ubrtrx状态为已连接
    trx->ubrRx.trxState = UBR_STATE_CONNECTED;

    ShmRemoteFree(listenerQShm); // 解除映射listenerQ
    AcquireLinkInfoToMgr(listenerQShm->name, trx);
    return HLC_OK;
}

RETURN_CODE UbrTrxConnect(const char *listenerName, const char *localName, const uint32_t fd, UbrTrx **ubrTrxPtr,
    const UbrTrxType type)
{
    uint64_t connectStart = LatencyStart();
    RETURN_CODE rc = CheckTrxConnectParam(listenerName, localName);
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }

    SHM listenerQShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, fd};    // 获取listenerQ共享内存name
    int result = snprintf_s(listenerQShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s_%s",
        SHM_NAME_PREFIX, listenerName, SERVER_LISTENER_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy listener shared memory name failed, name=%s, ret=%d.", listenerName, result);
        return HLC_ERR;
    }

    if (UNLIKELY((rc = AcquireUbrTrxFromMgr(ubrTrxPtr)) != HLC_OK)) {   // 申请ubrtrx
        HLC_LOG_ERROR("Acquire ubrtrx failed, localName=%s.", localName);
        return rc;
    }

    UbrTrx *trx = *ubrTrxPtr;
    trx->type = type;
    size_t localClientShmLen = (size_t)(g_hlcConfig->dataQueueSize) * MB_TO_BYTE;
    SHM localTrxShm = {NULL, localClientShmLen, 0, {0}, fd};  // 申请本端共享内存
    if (UNLIKELY((rc = ApplyAndMapLocalShm(trx, &localTrxShm, localName)) != HLC_OK)) {    // 本端共享内存
        HLC_LOG_ERROR("Trx apply or map local shared memory failed, localName=%s.", localName);
        return rc;
    }

    int lockfd = -1;
    if (UNLIKELY((rc = AcquireFileLock(listenerName, &lockfd, LOCK_FILE_MODE)) != HLC_OK)) {
        HLC_LOG_ERROR("Acquire file lock failed, localName=%s, rc=%d.", localName, rc);
        ShmLocalFree(&localTrxShm);
        ReleaseUbrTrxFromMgr(trx);
        return rc;
    }

    if (UNLIKELY((rc = ShmRemoteMalloc(&listenerQShm)) != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply listenerQ shm %s failed, local shm name=%s", listenerQShm.name, localName);
        ShmLocalFree(&localTrxShm);
        ReleaseUbrTrxFromMgr(trx);
        ReleaseFileLock(lockfd);
        return rc;
    }

    if (UNLIKELY((rc = UbrTrxConnectReq(&listenerQShm, &localTrxShm, trx, localName)) != HLC_OK)) {
        ShmRemoteFree(&listenerQShm);
        UbrTrxFreeShm(trx);
        ReleaseUbrTrxFromMgr(trx);
        ReleaseFileLock(lockfd);
        return rc;
    }

    ReleaseFileLock(lockfd);
    LatencyEnd(fd, UBR_CONNECT_LATENCY, connectStart);
    return HLC_OK;
}

static inline RETURN_CODE CheckTrxSendPreCheck(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx send failed, trx is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(trx->ubrTx.trxState != UBR_STATE_CONNECTED)) {
        HLC_LOG_ERROR("Trx send failed, trx is not connected state=%d.", trx->ubrTx.trxState);
        return HLC_ERR;
    }

    return HLC_OK;
}

// 仅用于send/writev等操作时写入packet header, 此时cur字段可以忽略
static inline __attribute__((always_inline)) uint64_t UbrMsgHdrConstor(uint64_t flag, uint64_t len, uint64_t chunkNum)
{
    return ((flag) << (UBR_MSG_FLAG_INDEX * UBR_MSG_HDR_SHIFT_BASE)) |
        ((len) << (UBR_MSG_LEN_INDEX * UBR_MSG_HDR_SHIFT_BASE)) |
        ((chunkNum) << (UBR_MSG_CHUNK_NUM_INDEX * UBR_MSG_HDR_SHIFT_BASE));
}

int UbrTrxSend(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    // 1. 计算并等待空间
    // 1.1 校验状态
    if (UNLIKELY(CheckTrxSendPreCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }
    // 1.2 计算空间
    UbrDataStatusQMsg *dataStatusMsg = (UbrDataStatusQMsg *)trx->ubrTx.localDataStatusQ.addr; // 状态共享内存地址
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrTx.remoteDataQ.addr; // 数据共享内存地址
    uint32_t cap = trx->ubrTx.capacity;
    uint32_t tail = dataStatusMsg->tail;
    uint32_t remainChunkNum = (trx->ubrTx.writePos > tail) ? (tail + cap - trx->ubrTx.writePos) :
        (tail - trx->ubrTx.writePos);
    uint32_t needMsgChunkNum = CalcUbrMsgChunkCnt(bufLen);
    // 1.3 重试
    if (remainChunkNum < needMsgChunkNum) {
        return HLC_RETRY;
    }
    // 2. 数据拷贝：从用户buffer拷贝向共享内存
    UbrMsgFormat *msg = &(trx->ubrTx.localMsgSpace); // 使用堆内存，提前申请并预取
    uint32_t totalSendLen = 0;
    uint32_t remainBufLen = bufLen;
    uint64_t isLastPkt = 0;
    uint64_t curFlag, curPktLen, curChunkNum;
    while (remainBufLen > 0) {
        isLastPkt = (uint8_t)(remainBufLen <= UBR_MSG_PAYLOAD_LEN);
        // 2.1 本地组装64字节数据包
#ifdef UT
        curFlag = UBR_MSG_CHUNK_NONE;
#else
        curFlag = isLastPkt ? UBR_MSG_CHUNK_EOF : UBR_MSG_CHUNK_EXIST;
#endif
        curPktLen = isLastPkt ? (uint64_t)remainBufLen : UBR_MSG_PAYLOAD_LEN;
        curChunkNum = needMsgChunkNum--;
        *((uint64_t*)msg->header) = UbrMsgHdrConstor(curFlag, curPktLen, curChunkNum);
        // 组装payload, 此处不使用安全函数，地址保证合法，提高性能（会被优化为ldp/sdp指令）
        memcpy(msg->payload.inner, (const uint8_t *)buf + totalSendLen, msg->header[UBR_MSG_LEN_INDEX]);
        // 2.2 发送数据包
        Copy64Byte((int8_t *)&dataMsg[trx->ubrTx.writePos], (int8_t *)msg);
#ifdef UT
        DSB();
        curFlag = isLastPkt ? UBR_MSG_CHUNK_EOF : UBR_MSG_CHUNK_EXIST;
        dataMsg[trx->ubrTx.writePos].header[UBR_MSG_FLAG_INDEX] = (uint8_t)curFlag;
#endif
        // 2.3 更新标志位与发送数据量
        trx->ubrTx.writePos = (trx->ubrTx.writePos + 1) % cap;
        totalSendLen += (uint32_t)curPktLen;
        remainBufLen -= (uint32_t)curPktLen;
    }
    return (int)totalSendLen;
}

static RETURN_CODE CheckTrxRecvParam(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx recv failed, trx is null.");
        return HLC_ERR;
    }

    if (UNLIKELY((UbrEventQMsg *)trx->ubrRx.localRxEventQ.addr == NULL)) {
        HLC_LOG_ERROR("Trx recv failed, localRxEventQ addr is NULL.");
        return HLC_ERR;
    }

    if (UNLIKELY(trx->ubrRx.trxState != UBR_STATE_CONNECTED)) {
        HLC_LOG_ERROR("Trx recv failed, trx is not connected state=%d.", trx->ubrRx.trxState);
        return HLC_ERR;
    }
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Trx recv failed, buf is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(bufLen == 0)) {
        HLC_LOG_ERROR("Trx recv failed, bufLen is 0.");
        return HLC_ERR;
    }
    return HLC_OK;
}

static inline RETURN_CODE CheckTrxRecvPreCheck(UbrTrx *trx)
{
    if (UNLIKELY(trx->ubrRx.trxState != UBR_STATE_CONNECTED)) {
        HLC_LOG_ERROR("Trx recv failed, trx is not connected state.");
        return HLC_ERR;
    }
    return HLC_OK;
}

static inline void UpdateDataQTail(UbrTrx *trx)
{
    if (++trx->ubrRx.dealMsgNum >= trx->ubrRx.dealMsgMaxCnt) {
        ((UbrDataStatusQMsg *)trx->ubrRx.remoteDataStatusQ.addr)->tail = trx->ubrRx.readPos;
        trx->ubrRx.dealMsgNum = 0;
    }
}

int UbrTrxRecvBlockMode(UbrTrx *trx, uint8_t *dest, uint32_t bufLen)
{
    // 1. ubr状态判断
    if (UNLIKELY(CheckTrxRecvParam(trx, dest, bufLen) != HLC_OK)) {
        return HLC_ERR;
    }

    int32_t totalCopied = 0;
    int32_t remainingLen = (int32_t)bufLen;
    bool notEofEncountered = true;

    UbrRx* ubrRx = &trx->ubrRx;
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)ubrRx->localDataQ.addr;
    bool needUpdateEpollEofPos = ubrRx->readPos == ubrRx->epEofPos;
    // 2.主循环：持续读取直到缓冲区满或遇到EOF
    while (notEofEncountered && remainingLen > 0) {
        // 2.1 状态判断
        if (UNLIKELY(CheckTrxRecvPreCheck(trx) != HLC_OK)) {
            if (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) {
                HLC_LOG_INFO("Recv empty but peer has shutdown WR");
                return (int)totalCopied;
            }
            return HLC_ERR;
        }
        UbrMsgFormat *currentChunk = &dataMsg[ubrRx->readPos];
        uint8_t flag = currentChunk->header[UBR_MSG_FLAG_INDEX];
        if (flag == UBR_MSG_CHUNK_NONE) {
            continue;
        }
        if (flag == UBR_MSG_CHUNK_EOF) {
            notEofEncountered = false;
        }
        // 2.2 数据拷贝，接收数据包
        uint8_t chunkMsgLen = currentChunk->header[UBR_MSG_LEN_INDEX];
        uint8_t curIndex = currentChunk->header[UBR_MSG_CUR_INDEX];
        uint8_t availableData = chunkMsgLen - curIndex;

        // 计算本次可拷贝的数据量
        int32_t copyLen = (remainingLen < availableData) ? remainingLen : availableData;
        memcpy(dest + totalCopied, dataMsg[ubrRx->readPos].payload.inner + curIndex, (size_t)copyLen);
        // 更新状态
        totalCopied += copyLen;
        remainingLen -= copyLen;
        currentChunk->header[UBR_MSG_CUR_INDEX] += (uint8_t)copyLen;

        // 2.3 非对其接收包判断，检查当前块是否已完全读取
        if (LIKELY(currentChunk->header[UBR_MSG_CUR_INDEX] == chunkMsgLen)) {
            // 标记当前块为空
            currentChunk->header[UBR_MSG_FLAG_INDEX] = UBR_MSG_CHUNK_NONE;
            UpdateDataQTail(trx);
            ubrRx->readPos = (ubrRx->readPos + 1) % ubrRx->capacity;
        }
    }

    if (needUpdateEpollEofPos) {
        ubrRx->epEofPos = ubrRx->readPos;
    }

    return (int)totalCopied;
}

int UbrTrxRecv(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    if (UNLIKELY(CheckTrxRecvParam(trx, buf, bufLen) != HLC_OK)) {
        return HLC_ERR;
    }
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrRx.localDataQ.addr;
    uint32_t readPosEnd = trx->ubrRx.readPos;
    uint8_t flag = dataMsg[readPosEnd].header[UBR_MSG_FLAG_INDEX];
    if (flag == UBR_MSG_CHUNK_NONE) {
        return HLC_RETRY;
    }
    return UbrTrxRecvBlockMode(trx, buf, bufLen);
}

static RETURN_CODE WritevHasEnoughSpace(UbrTrx *trx, size_t bufLen)
{
    UbrDataStatusQMsg *dataStatusMsg = (UbrDataStatusQMsg *)trx->ubrTx.localDataStatusQ.addr;
    uint32_t cap = trx->ubrTx.capacity;
    uint32_t tail = dataStatusMsg->tail;
    uint32_t remainChunkNum = (trx->ubrTx.writePos > tail) ? (tail + cap - trx->ubrTx.writePos) :
        (tail - trx->ubrTx.writePos);
    uint32_t needMsgChunkNum = CalcUbrMsgChunkCnt((uint32_t)bufLen);
    if (remainChunkNum < needMsgChunkNum) {
        return HLC_RETRY;
    }
    return HLC_OK;
}

ssize_t UbrTrxWritev(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    if (UNLIKELY(CheckTrxSendPreCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }

    size_t bufLen = 0;
    for (int i = 0; i < iovcnt; i++) {
        bufLen += iov[i].iov_len;
    }
    RETURN_CODE rc = WritevHasEnoughSpace(trx, bufLen);
    if (rc != HLC_OK) {
        return rc;
    }

    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrTx.remoteDataQ.addr;
    UbrMsgFormat *msg = &(trx->ubrTx.localMsgSpace);
    uint32_t needMsgChunkNum = CalcUbrMsgChunkCnt((uint32_t)bufLen);
    int curIov = 0;
    size_t curIovPos = 0;
    ssize_t totalSendLen = 0;
    size_t pktRemainN = 0;
    size_t iovRemain = 0;
    size_t fulled = 0;
    uint8_t isLastPkt = 0;
    uint64_t curFlag, curPktLen, curChunkNum;
    while (bufLen > 0) {
        isLastPkt = (uint8_t)(bufLen <= UBR_MSG_PAYLOAD_LEN);
        curPktLen = isLastPkt ? (uint8_t)bufLen : UBR_MSG_PAYLOAD_LEN;
        curFlag = isLastPkt ? UBR_MSG_CHUNK_EOF : UBR_MSG_CHUNK_EXIST;
        curChunkNum = needMsgChunkNum--;
        *((uint64_t*)msg->header) = UbrMsgHdrConstor(curFlag, curPktLen, curChunkNum);
        pktRemainN = curPktLen;
        while (curIov < iovcnt && pktRemainN > 0) {
            iovRemain = (iov[curIov].iov_len - curIovPos);
            fulled = iovRemain > pktRemainN ? pktRemainN : iovRemain;
            memcpy((msg->payload.inner + (curPktLen - (uint8_t)pktRemainN)),
                (uint8_t*)(iov[curIov].iov_base) + curIovPos, fulled);
            pktRemainN -= fulled;
            curIovPos += fulled;
            if (curIovPos == iov[curIov].iov_len) {
                curIov++;
                curIovPos = 0;
            }
        }

        Copy64Byte((int8_t *)&dataMsg[trx->ubrTx.writePos], (int8_t *)msg); // copy msg to shm
        trx->ubrTx.writePos = (trx->ubrTx.writePos + 1) % trx->ubrTx.capacity;
        totalSendLen += (ssize_t)curPktLen;
        bufLen -= (size_t)curPktLen;
    }
    return totalSendLen;
}
ssize_t UbrTrxSendmsg(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    return UbrTrxWritev(trx, iov, iovcnt);
}

ssize_t UbrTrxRecvmsg(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    return UbrTrxReadv(trx, iov, iovcnt);
}

ssize_t UbrTrxReadv(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    if (UNLIKELY(CheckTrxRecvParam(trx, iov, (uint32_t)iovcnt) != HLC_OK)) {
        return HLC_ERR;
    }
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrRx.localDataQ.addr;
    uint32_t readPosEnd = trx->ubrRx.readPos;
    uint8_t flag = dataMsg[readPosEnd].header[UBR_MSG_FLAG_INDEX];
    if (flag == UBR_MSG_CHUNK_NONE) {
        return HLC_RETRY;
    }
    return UbrTrxReadvBlockMode(trx, iov, iovcnt);
}

static ssize_t StartReadv(UbrTrx *trx, const struct iovec *iov, int iovcnt, size_t remainBufLen)
{
    ssize_t totalRecvLen = 0;
    int iovIndex = 0;
    size_t iovPos = 0;
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrRx.localDataQ.addr;
    bool notEofEncountered = true;
    size_t localRemainBufLen = remainBufLen;
    while (notEofEncountered && localRemainBufLen > 0) {
        if (UNLIKELY(CheckTrxRecvPreCheck(trx) != HLC_OK)) {
            if (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) {
                HLC_LOG_INFO("Read empty but peer has shutdown WR");
                return totalRecvLen;
            }
            return HLC_ERR;
        }
        UbrMsgFormat *currentChunk = &dataMsg[trx->ubrRx.readPos];
        uint8_t flag = currentChunk->header[UBR_MSG_FLAG_INDEX];
        if (flag == UBR_MSG_CHUNK_NONE) {
            continue;
        }
        if (flag == UBR_MSG_CHUNK_EOF) {
            notEofEncountered = false;
        }
        uint8_t chunkMsgLen = currentChunk->header[UBR_MSG_LEN_INDEX];
        uint8_t curIndex = currentChunk->header[UBR_MSG_CUR_INDEX];
        uint8_t recvLen = localRemainBufLen > (size_t)(chunkMsgLen - curIndex) ?
            (chunkMsgLen - curIndex) : (uint8_t)localRemainBufLen;
        while (iovIndex < iovcnt && recvLen > 0) {
            size_t copyLen = recvLen > (iov[iovIndex].iov_len - iovPos) ?
                iov[iovIndex].iov_len - iovPos : (size_t)recvLen;
            memcpy((uint8_t*)iov[iovIndex].iov_base + iovPos, currentChunk->payload.inner + curIndex, copyLen);
            recvLen -= (uint8_t)copyLen;
            iovPos += copyLen;
            curIndex += (uint8_t)copyLen;
            if (iovPos == iov[iovIndex].iov_len) {
                iovIndex++;
                iovPos = 0;
            }
            localRemainBufLen -= copyLen;
            totalRecvLen += (ssize_t)copyLen;
        }
        currentChunk->header[UBR_MSG_CUR_INDEX] = curIndex;
        if (currentChunk->header[UBR_MSG_CUR_INDEX] == chunkMsgLen) {
            currentChunk->header[UBR_MSG_FLAG_INDEX] = UBR_MSG_CHUNK_NONE;
            UpdateDataQTail(trx);
            trx->ubrRx.readPos = (trx->ubrRx.readPos + 1) % trx->ubrRx.capacity;
        }
    }
    return totalRecvLen;
}

ssize_t UbrTrxReadvBlockMode(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    if (UNLIKELY(CheckTrxRecvParam(trx, iov, (uint32_t)iovcnt) != HLC_OK)) {
        return HLC_ERR;
    }

    size_t remainBufLen = 0;
    for (int i = 0; i< iovcnt; i++) {
        remainBufLen += iov[i].iov_len;
    }

    bool needUpdateEpollEofPos = trx->ubrRx.readPos == trx->ubrRx.epEofPos;
    ssize_t totalRecvLen = StartReadv(trx, iov, iovcnt, remainBufLen);

    // 更新EOF位置
    if (needUpdateEpollEofPos) {
        trx->ubrRx.epEofPos = trx->ubrRx.readPos;
    }
    return totalRecvLen;
}

static RETURN_CODE UbrClearResourceCheck(UbrTrx *trx, uint64_t startTime, UbrCloseType closeType)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx close failed, trx is null.");
        return HLC_ERR;
    }

    UbrEventQMsg* localTxEventQ = (UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr;
    while (ATOMIC_LOAD(trx->closeCnt) == 1 && localTxEventQ->flag == UBR_STATE_CLOSING) {
        if (HasTimedOut(startTime, g_hlcConfig->disconnectTimeout) != HLC_OK) {
            HLC_LOG_ERROR("Trx close failed, wait close time out.");
            break;
        }
        usleep(1);
    }
    int firstClearExpected = UBR_CLOSE_FIRST;
    int secondClearExpected = UBR_CLOSE_SECOND;
    if (localTxEventQ->flag == UBR_STATE_CLOSING) {
        if (ATOMIC_COMPARE_EXCHANGE_STRONG(trx->closeState, firstClearExpected, UBR_CLOSE_SECOND)) {
            // 当两端同时断链的时候，其中一个断链流程先走到清理资源的状态，不清理资源并返回
            HLC_LOG_ERROR("Trx close, exist process is closing, name=%s.", trx->localShm.name);
            return HLC_REENTRY;
        } else if (ATOMIC_COMPARE_EXCHANGE_STRONG(trx->closeState, secondClearExpected, UBR_CLOSE_END)) {
            // 当两端同时断链的时候，断链流程第二次走到清理资源状态才会去清理资源
            localTxEventQ->flag = UBR_STATE_CLOSED;
            trx->ubrTx.trxState = UBR_STATE_CLOSED;
        }
    }

    if (closeType == UBR_SEND_CLOSE) {
        DeleteTimerSafe((uint32_t)trx->timerFd);
    } else {
        DeleteTimer((uint32_t)trx->timerFd);
    }
    DeleteTimerSafe((uint32_t)trx->hbTimerFd);
    return HLC_OK;
}

void *UbrAsynClearCallback(void *args)
{
    UbrTrx *trx = (UbrTrx *)args;
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx close, trx is null.");
        return NULL;
    }

    if (UNLIKELY(ShmRemoteFree(&trx->remoteShm) != HLC_OK)) {
        HLC_LOG_ERROR("Trx close, remote shm %s free failed.", trx->remoteShm.name);
    }

    if (UNLIKELY(UbrTrxFreeShm(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Trx close, wait for local shm %s free fail.", trx->localShm.name);
    }

#ifndef UT
    DeleteTimer((uint32_t)trx->clearTimerFd);
#endif
    PrintfCloseDelay((uint32_t)trx->remoteShm.fd, UBR_CLOSE_LATENCY);

    if (UNLIKELY(ReleaseUbrTrxFromMgr(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Trx close, release shm %s trx failed.", trx->localShm.name);
    }
    ReleaseLinkInfoFromMgr(trx);
#ifndef UT
    ATOMIC_SUB(g_ubrAsyncClearNum, 1);
#endif
    return NULL;
}

RETURN_CODE UbrAddAsynClearTimer(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx add close timer failed, trx is null.");
        return HLC_ERR;
    }

    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Trx add close timer failed, hlc config is null.");
        return HLC_ERR;
    }

#ifdef UT
    usleep(g_hlcConfig->flyingIoTimeOut);
    UbrAsynClearCallback((void*)trx);
#else
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = g_hlcConfig->flyingIoTimeOut, .tv_nsec = 0}
    };

    int timerFd = TimerStart(&timeSpec, UbrAsynClearCallback, (void*)trx, NULL);
    if (UNLIKELY(timerFd == -1)) {
        HLC_LOG_ERROR("Start ubr close timer failed, trx name=%s.", trx->localShm.name);
        return HLC_ERR;
    }
    trx->clearTimerFd = timerFd;
    ATOMIC_ADD(g_ubrAsyncClearNum, 1);
#endif
    return HLC_OK;
}
 
static RETURN_CODE ClearTrxResource(UbrTrx *trx, uint64_t startTime, UbrCloseType closeType)
{
    RETURN_CODE rc = UbrClearResourceCheck(trx, startTime, closeType);
    if (rc != HLC_OK) {
        return rc;
    }

    rc = UbrAddAsynClearTimer(trx);
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("Trx close, add %s close clear timer failed.", trx->localShm.name);
        return HLC_ERR;
    }

    return HLC_OK;
}

static RETURN_CODE UbrTrxCloseCheck(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx close failed, client trx is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Trx close failed, hlc config is null.");
        return HLC_ERR;
    }
    int expected = MAX_CLOSE_COUNT;
    if (!ATOMIC_COMPARE_EXCHANGE_STRONG(trx->closeCnt, expected, MAX_CLOSE_COUNT - 1)) {
        HLC_LOG_ERROR("Trx close failed, exist other close acquire, trx local name=%s.", trx->localShm.name);
        return HLC_ERR;
    }

    if (UNLIKELY(trx->ubrTx.localTxEventQ.addr == NULL)) {
        HLC_LOG_ERROR("Trx close failed, localTxEventQ addr is NULL, trx local name=%s.", trx->localShm.name);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE UbrTrxClose(UbrTrx *trx)
{
    if (UNLIKELY(UbrTrxCloseCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }

    ((UbrEventQMsg *)trx->ubrRx.remoteTxEventQ.addr)->flag = UBR_STATE_CLOSING;

    uint32_t disconnectTimeout = g_hlcConfig->disconnectTimeout;
    uint64_t startTime = GetCurNanoSeconds();

    if (((UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr)->flag == UBR_STATE_CONNECTED) {
        ((UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr)->flag = UBR_STATE_CLOSED;  // 本端要关闭了，停止send
        trx->ubrTx.trxState = UBR_STATE_CLOSED;
    }

    ((UbrEventQMsg *)trx->ubrTx.remoteRxEventQ.addr)->flag = UBR_STATE_CLOSED;  // 告诉对端，本端不发了
    while (((UbrEventQMsg *)trx->ubrRx.localRxEventQ.addr)->flag != UBR_STATE_CLOSED) {  // 对端也不发了
        HLC_LOG_INFO_LIMIT("Local shm %s wait for the peer to be closed.", trx->localShm.name);
        UbrSetSleepTask(UBR_TASK_CLOSE);
        if (HasTimedOut(startTime, disconnectTimeout) != HLC_OK) {
            HLC_LOG_ERROR("Local shm %s wait for the peer to close the connection failed.", trx->localShm.name);
            trx->ubrRx.trxState = UBR_STATE_CLOSED;
            ClearTrxResource(trx, startTime, UBR_SEND_CLOSE);
            return HLC_ERR_TIMEOUT;
        }
        usleep(1);
    }
    trx->ubrRx.trxState = UBR_STATE_CLOSED;
    RETURN_CODE rc;
    if (UNLIKELY((rc = ClearTrxResource(trx, startTime, UBR_SEND_CLOSE)) != HLC_OK)) {
        HLC_LOG_ERROR("Trx close, clear trx resource failed, trx local name=%s", trx->localShm.name);
        return HLC_ERR;
    }
    HLC_LOG_INFO("The peer is closed, local name=%s", trx->localShm.name);
    return HLC_OK;
}

static RETURN_CODE UbrTrxShutdownCheck(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Ubr shutdown check failed, trx is null.");
        return HLC_ERR;
    }

    if (UNLIKELY(trx->ubrTx.remoteRxEventQ.addr == NULL ||
                 trx->ubrRx.localRxEventQ.addr == NULL)) {
        HLC_LOG_ERROR("Ubr shutdown check failed, EventQ address is NULL.");
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE UbrTrxShutdown(UbrTrx *trx, int how)
{
    if (UbrTrxShutdownCheck(trx) != HLC_OK) {
        return HLC_ERR;
    }

    if (how == SHUT_WR || how == SHUT_RDWR) {
        trx->ubrTx.trxState = UBR_STATE_SHUTDOWN;

        UbrEventQMsg *remoteRxMsg = (UbrEventQMsg *)trx->ubrTx.remoteRxEventQ.addr;
        if (remoteRxMsg) {
            remoteRxMsg->flag = UBR_STATE_SHUTDOWN;
        }
    }

    if (how == SHUT_RD || how == SHUT_RDWR) {
        trx->ubrRx.trxState = UBR_STATE_SHUTDOWN;

        UbrEventQMsg *localRxMsg = (UbrEventQMsg *)trx->ubrRx.localRxEventQ.addr;
        if (localRxMsg) {
            localRxMsg->flag = UBR_STATE_SHUTDOWN;
        }
    }
    return HLC_OK;
}

RETURN_CODE UbrAddCloseTimer(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx add close timer failed, trx is null.");
        return HLC_ERR;
    }

    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Trx add close timer failed, hlc config is null.");
        return HLC_ERR;
    }

    uint32_t eventQTimerInterval = g_hlcConfig->eventQTimerInterval * MSEC_TO_NSEC;
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = eventQTimerInterval},
        .it_value = {.tv_sec = 0, .tv_nsec = 1}
    };
    int timerFd = TimerStart(&timeSpec, UbrTrxCloseCallback, (void*)trx, NULL);
    if (UNLIKELY(timerFd == -1)) {
        HLC_LOG_ERROR("Start ubr close timer failed, trx local name=%s", trx->localShm.name);
        return HLC_ERR;
    }
    trx->timerFd = timerFd;
    return HLC_OK;
}

static RETURN_CODE UbrTrxCallbackCheck(UbrTrx *trx)
{
    if (trx == NULL) {
        HLC_LOG_ERROR("Trx close callback failed, trx is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Trx close callback failed, hlc config is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(trx->localShm.addr == NULL)) {
        HLC_LOG_ERROR("Trx close failed, localShm addr is NULL.");
        return HLC_ERR;
    }
    if (UNLIKELY(trx->ubrRx.localRxEventQ.addr == NULL)) {
        HLC_LOG_ERROR("Trx close failed, localRxEventQ addr is NULL.");
        return HLC_ERR;
    }
    if (UNLIKELY(trx->ubrTx.localTxEventQ.addr == NULL)) {
        HLC_LOG_ERROR("Trx close failed, localTxEventQ addr is NULL.");
        return HLC_ERR;
    }
    return HLC_OK;
}

void *UbrTrxCloseCallback(void *args)
{
    UbrTrx *trx = (UbrTrx *)args;
    if (UNLIKELY(UbrTrxCallbackCheck(trx) != HLC_OK)) {
        return NULL;
    }

    UbrEventQMsg* localRxEventQ = (UbrEventQMsg *)trx->ubrRx.localRxEventQ.addr;
    UbrEventQMsg* localTxEventQ = (UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr;
    if (localRxEventQ->flag != UBR_STATE_CLOSED || localTxEventQ->flag == UBR_STATE_CLOSED) {
        return NULL;
    }
    trx->ubrRx.trxState = UBR_STATE_CLOSED;
    if (trx->type == TCP_TRX && g_beforeSocketClose != NULL) {
        g_beforeSocketClose(trx->callbackArgs);
    }
    do {
        if (ATOMIC_LOAD(trx->closeCnt) == 0) {
            HLC_LOG_ERROR_LIMIT("Trx close callback failed, exist other closing call, name=%s", trx->localShm.name);
            break;
        }
        ATOMIC_SUB(trx->closeCnt, 1);

        uint64_t startTime = GetCurNanoSeconds();

        if (localTxEventQ->flag == UBR_STATE_CONNECTED || ATOMIC_LOAD(trx->closeCnt) == 1) {
            localTxEventQ->flag = UBR_STATE_CLOSED;   // 本端要关闭了，停止send，但是可以继续接收
            trx->ubrTx.trxState = UBR_STATE_CLOSED;
        }
        UbrEventQMsg* remoteRxEventQ = (UbrEventQMsg *)trx->ubrTx.remoteRxEventQ.addr;
        if (remoteRxEventQ == NULL) {
            HLC_LOG_ERROR("Trx close callback failed, %s remoteRxEventQ is NULL.", trx->localShm.name);
            break;
        }
        remoteRxEventQ->flag = UBR_STATE_CLOSED;  // 告诉对端，本端不发了
        if (UNLIKELY(ClearTrxResource(trx, startTime, UBR_CALL_BACK_CLOSE) != HLC_OK)) {
            HLC_LOG_ERROR("Trx close callback failed, %s clear trx resource failed.", trx->localShm.name);
            break;
        }
    } while (0);
    if (trx->type == TCP_TRX && g_afterSocketClose != NULL) {
        g_afterSocketClose(trx->callbackArgs);
    }

    if (trx->type == UDP_TRX && g_afterUdpClose != NULL) {
        g_afterUdpClose(trx->remoteShm.name, trx->callbackArgs);
    }

    return NULL;
}

RETURN_CODE UbrAddHBTimer(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx add heartbeat timer failed, trx is null.");
        return HLC_ERR;
    }

    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Trx add heartbeat timer failed, hlc config is null.");
        return HLC_ERR;
    }

    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = g_hlcConfig->hbTimerIntervalSec, .tv_nsec = 0},
        .it_value = {.tv_sec = 0, .tv_nsec = 1}
    };
    int timerFd = TimerStart(&timeSpec, UbrTrxHBCallback, (void*)trx, NULL);
    if (UNLIKELY(timerFd == -1)) {
        HLC_LOG_ERROR("Start ubr heartbeat timer failed.");
        return HLC_ERR;
    }
    trx->hbTimerFd = timerFd;

    pid_t pid = getpid();
    char *hbFilePath = GetTimerFdCtxStatFilePath(timerFd);
    int result = snprintf_s(hbFilePath, MAX_FILE_PATH_SIZE, MAX_FILE_PATH_SIZE - 1, "%s/%s_%d_%d%s",
        HLC_STATISTICS_PATH, HLC_HEARTBEAT_FILE_BASE_NAME, pid, trx->localShm.fd, HLC_STAT_FILE_EXTENSION);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Failed to format file path. Buffer overflow.");
        DeleteTimerSafe((uint32_t)trx->hbTimerFd);
        return HLC_ERR;
    }

    FILE* fp = fopen(hbFilePath, "w");
    if (UNLIKELY(fp == NULL)) {
        HLC_LOG_ERROR("Failed to open file %s.", hbFilePath);
        DeleteTimerSafe((uint32_t)trx->hbTimerFd);
        return HLC_ERR;
    }
    fclose(fp);
    HLC_LOG_INFO("HLC create heartbeat timer, timerFd=%d, shmName=%s", timerFd, trx->localShm.name);
    return HLC_OK;
}

static void UbrCleanupTrxResources(UbrTrx *trx, int fd, PASSIVE_DISC_TYPE type)
{
    DeleteTimerSafe((uint32_t)trx->timerFd);
    const char *typeName = NULL;
    if (type == UBR_HEARTBEAT) {
        DeleteTimer((uint32_t)trx->hbTimerFd);
        typeName = "Trx heartbeat";
    } else if (type == UBR_UB_EVENT) {
        DeleteTimerSafe((uint32_t)trx->hbTimerFd);
        typeName = "Ub event callback";
    }
    sleep(g_hlcConfig->flyingIoTimeOut);  // 等待本端可能正在使用trx的操作结束

    int rc = ShmLocalFree(&trx->remoteShm);
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("%s, delete remote shm failed. ret=%d, fd=%d", typeName, rc, fd);
    }
    rc = ShmLocalFree(&trx->localShm);
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("%s, delete local shm failed. ret=%d, fd=%d", typeName, rc, fd);
    }

    ReleaseLinkInfoFromMgr(trx);
    ReleaseUbrTrxFromMgr(trx);
}

RETURN_CODE UbrPassiveClearTrx(UbrTrx *trx, int fd, PASSIVE_DISC_TYPE type)
{
    if (UNLIKELY(UbrTrxCloseCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }
    UbrTrxType trxType = trx->type;
    Socket *sock = (Socket *)trx->callbackArgs;
    char remoteShmName[SHM_MAX_NAME_BUFF_LEN];
    int ret = strncpy_s(remoteShmName, SHM_MAX_NAME_BUFF_LEN, trx->remoteShm.name, SHM_MAX_NAME_BUFF_LEN - 1);
    if (ret != 0) {
        HLC_LOG_ERROR("Copy remote shared memory name failed, ret=%d.", ret);
        return HLC_ERR;
    }
    if (trxType == TCP_TRX && g_beforeSocketClose != NULL) {
        g_beforeSocketClose(sock);
    }
    trx->ubrTx.trxState = UBR_STATE_CLOSED;  // 本端要关闭了，停止send
    trx->ubrRx.trxState = UBR_STATE_CLOSED;  // 本端要关闭了，停止recv

    UbrCleanupTrxResources(trx, fd, type);

    if (trxType == TCP_TRX && g_afterSocketClose != NULL) {
        g_afterSocketClose(sock);
    }

    if (trxType == UDP_TRX && g_afterUdpClose != NULL) {
        g_afterUdpClose(remoteShmName, sock);
    }
    return HLC_OK;
}

void *UbrTrxHBCallback(void *args)
{
    UbrTrx *trx = (UbrTrx *)args;
    if (UNLIKELY(UbrTrxCallbackCheck(trx) != HLC_OK)) {
        return NULL;
    }

    UbrDataStatusQMsg* localDataStatus = (UbrDataStatusQMsg *)trx->ubrTx.localDataStatusQ.addr;
    UbrDataStatusQMsg* remoteDataStatus = (UbrDataStatusQMsg *)trx->ubrRx.remoteDataStatusQ.addr;
    if (UNLIKELY(localDataStatus == NULL || remoteDataStatus == NULL)) {
        HLC_LOG_ERROR("Heartbeat error, datastatus is NULL.");
        return NULL;
    }

    if (trx->ubrTx.trxState != UBR_STATE_CONNECTED || trx->ubrRx.trxState != UBR_STATE_CONNECTED) {
        HLC_LOG_INFO_LIMIT("Heartbeat cannot be started, wait connected state.");
        return NULL;
    }

    remoteDataStatus->heartBeat = 1;  // 告知对端，本端存活
    int fd = (int)trx->localShm.fd;
    char *hbFilePath = GetTimerFdCtxStatFilePath(trx->hbTimerFd);
    uint8_t localHbFlag = localDataStatus->heartBeat;
    PrintHeartbeatInfo(hbFilePath, "Hlc heartbeat, send heartbeat flag over. "\
        "localHbFlag=%u, fd=%d, hbTimerFd=%d, shmName=%s",
        localHbFlag, fd, trx->hbTimerFd, trx->localShm.name);
    if (localHbFlag == 1) {  // 感知对端存活状态
        localDataStatus->heartBeat = 0;  // 重置本端心跳状态
        trx->ubrTx.hbRetryCnt = 0;  // 重置本端重试次数
        return NULL;
    }

    ++trx->ubrTx.hbRetryCnt;
    if (trx->ubrTx.hbRetryCnt <= g_hlcConfig->hbRetryCnt) {
        return NULL;
    }

    HLC_LOG_INFO("Hlc heartbeat, start to clear trx resource. fd=%d, hbTimerFd=%d, shmName=%s",
        fd, trx->hbTimerFd, trx->localShm.name);
    UbrPassiveClearTrx(trx, fd, UBR_HEARTBEAT);
    HLC_LOG_INFO("Hlc heartbeat clear trx resource finish. fd=%d.", fd);
    return NULL;
}

static inline bool IsUbrMsgExist(UbrMsgFormat *msg)
{
    return msg->header[UBR_MSG_FLAG_INDEX] != UBR_MSG_CHUNK_NONE;
}

RETURN_CODE IsUbrTrxReadable(UbrTrx *trx, uint32_t epEvent)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("The trx to be checked is NULL.");
        return HLC_ERR;
    }
    if (UNLIKELY(trx->localShm.addr == NULL)) {
        HLC_LOG_ERROR("The trx localShm to be checked is NULL.");
        return HLC_ERR;
    }

    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrRx.localDataQ.addr;
    // ET模式
    if (epEvent & EPOLLET) {
        uint32_t epEofPos = trx->ubrRx.epEofPos;
        bool readable = false;
        while (IsUbrMsgExist(&dataMsg[epEofPos])) {
            uint32_t chunkNum = *((uint32_t*)(&dataMsg[epEofPos].header[UBR_MSG_CHUNK_NUM_INDEX]));
            if (chunkNum == 0) {
                break;
            }
            epEofPos = (epEofPos + chunkNum) % trx->ubrRx.capacity;
            /**
             * 由于ringbuffer设计时使用“牺牲单元”方法判断满，即tail指针单独占用一个块，再加上tail指针每1/8长度由recv端更新一次
             * ringbuffer不可能被写满，因此不存在epEofPos指针与readPos指针相撞的回环现象，故此处不考虑“回环”场景。
             */
            readable = true;
        }

        trx->ubrRx.epEofPos = epEofPos;
        return readable ? HLC_OK : MPA_MUXER_NOT_READY;
    }

    // LT模式
    uint32_t readPosEnd = trx->ubrRx.readPos;
    uint8_t flag = dataMsg[readPosEnd].header[UBR_MSG_FLAG_INDEX];
    return flag == UBR_MSG_CHUNK_NONE ? MPA_MUXER_NOT_READY : HLC_OK;
}

RETURN_CODE IsUbrTrxWriteable(UbrTrx *trx, uint32_t epEvent)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("The trx to be checked is NULL.");
        return HLC_ERR;
    }
    if (UNLIKELY(trx->localShm.addr == NULL)) {
        HLC_LOG_ERROR("The trx localShm to be checked is NULL.");
        return HLC_ERR;
    }
    if (UNLIKELY((UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr == NULL)) {
        HLC_LOG_ERROR("The trx localTxEventQ addr is NULL.");
        return HLC_ERR;
    }
    if (UNLIKELY((UbrEventQMsg *)trx->ubrTx.localDataStatusQ.addr == NULL)) {
        HLC_LOG_ERROR("The trx localDataStatusQ addr is NULL.");
        return HLC_ERR;
    }

    if (UNLIKELY(trx->ubrTx.trxState != UBR_STATE_CONNECTED)) {
        HLC_LOG_ERROR("The trx is not connected state.");
        return HLC_ERR;
    }

    UbrDataStatusQMsg *dataStatusMsg = (UbrDataStatusQMsg *)trx->ubrTx.localDataStatusQ.addr;
    uint32_t cap = trx->ubrTx.capacity;
    uint32_t tail = dataStatusMsg->tail;
    uint32_t remainChunkNum = (trx->ubrTx.writePos > tail) ? (tail + cap - trx->ubrTx.writePos) :
        (tail - trx->ubrTx.writePos);
    if (remainChunkNum == 0) {
        trx->ubrTx.epLastCap = remainChunkNum;
        return MPA_MUXER_NOT_READY;
    }

    if ((epEvent & EPOLLET) && (trx->ubrTx.epLastCap >= remainChunkNum)) {
        trx->ubrTx.epLastCap = remainChunkNum;
        return MPA_MUXER_NOT_READY;
    }
    trx->ubrTx.epLastCap = remainChunkNum;
    return HLC_OK;
}

RETURN_CODE UbrSetTimeout(UbrTaskStep taskType, int timeout)
{
    if (taskType >= UBR_TASK_STEP_NUM || timeout < 0) {
        HLC_LOG_ERROR("Set timeout failed, invalid task type.");
        return HLC_ERR;
    }

    g_sleepTime[taskType] = (uint32_t)timeout;
    HLC_LOG_INFO("Set timeout success, taskType=%d, timeout=%d.", taskType, timeout);
    return HLC_OK;
}

RETURN_CODE UbrTrxFreeShm(UbrTrx *trx)
{
    if (trx == NULL) {
        HLC_LOG_ERROR("Trx is NULL.");
        return HLC_ERR;
    }

    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("HLC config is NULL.");
        return HLC_ERR;
    }

    RETURN_CODE rc = HLC_OK;
    rc = ShmMunmap(&trx->localShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx close, local unmap %s shm fail.", trx->localShm.name);
        return HLC_ERR;
    }

    rc = ShmFree(&trx->localShm);
    if (UNLIKELY(rc != HLC_OK)) {
        if (UNLIKELY(rc == SHM_ERR_RESOURCE_ATTACHED || rc == SHM_ERR_NOT_FOUND)) {
            HLC_LOG_INFO("Wait for %s remote free shm.", trx->remoteShm.name);
            return HLC_OK;
        }
        HLC_LOG_ERROR("Wait for %s local shm free fail.", trx->localShm.name);
        return HLC_ERR;
    }

    size_t nameLen = strlen(trx->remoteShm.name);
    if (!(nameLen <= 0 || nameLen > SHM_MAX_NAME_LEN || trx->remoteShm.len <= 0)) {
        rc = ShmFree(&trx->remoteShm);
    }
    if (rc != HLC_OK) {
        if (rc == SHM_ERR_RESOURCE_ATTACHED || rc == SHM_ERR_NOT_FOUND) {
            HLC_LOG_INFO("Wait for %s remote free shm.", trx->remoteShm.name);
            return HLC_OK;
        }
        HLC_LOG_ERROR("Wait for %s remote shm free fail.", trx->remoteShm.name);
        return HLC_ERR;
    }

    return HLC_OK;
}

static void PreWriteAddr(uint8_t *addr, size_t len)
{
    if (addr == NULL) {
        return;
    }

    size_t i = 0;
    while (i < len) {
        if (i + sizeof(uint64_t) <= len) {
            *(uint64_t*)(addr + i) = (uint64_t)0;
            i += sizeof(uint64_t);
        } else if (i + sizeof(uint32_t) < len) {
            *(uint32_t*)(addr + i) = (uint32_t)0;
            i += sizeof(uint32_t);
        } else if (i + sizeof(uint16_t) < len) {
            *(uint16_t*)(addr + i) = (uint16_t)0;
            i += sizeof(uint16_t);
        } else {
            *(addr + i) = (uint8_t)0;
            i += sizeof(uint8_t);
        }
    }
}

void PrewriteUbrTx(UbrTx *tx)
{
    if (tx == NULL) {
        return;
    }

    PreWriteAddr(tx->remoteDataQ.addr, tx->capacity * sizeof(UbrMsgFormat));
}

void PrewriteUbrRx(UbrRx *rx)
{
    if (rx == NULL) {
        return;
    }

    PreWriteAddr(rx->localDataQ.addr, rx->capacity * sizeof(UbrMsgFormat));
}