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

#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <time.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>
#include <sys/epoll.h>
#include <stdatomic.h>
#include "securec.h"
#include "sock_unix.h"
#include "shm_mgr.h"
#include "ubr_mgr.h"
#include "timer_mgr.h"
#include "hlc_config.h"
#include "hlc_runtime.h"
#include "hlc.h"
#include "statistics.h"
#include "validation_utils.h"
#include "udp_mgr.h"
#include "ubr_util.h"
#include "ubr_trx.h"

pthread_mutex_t g_listenerMutexListLock = PTHREAD_MUTEX_INITIALIZER;
static ListenerMutexNode *g_listenerMutexList = NULL;
uint32_t g_sleepTime[UBR_TASK_STEP_NUM] = {0};
AtomicInt g_ubrAsyncClearNum = ATOMIC_VAR_INIT(0);

/* RCU-style grace period：数据面只在访问某个 trx 期间持有读计数，teardown 先摘链/推进
 * trxTable.version（不再有新读者能取到该 trx），再等待读计数归零，最后才 munmap/归还
 * 对象池。热路径无锁，仅两次无竞争原子操作；等待成本只在断链线程上。 */
static AtomicInt g_ubrRcuReaders = ATOMIC_VAR_INIT(0);
static __thread int g_ubrRcuReadDepth = 0;

typedef struct UbrRcuFreeNode {
    void *ptr;
    struct UbrRcuFreeNode *next;
} UbrRcuFreeNode;

static pthread_mutex_t g_ubrRcuFreeLock = PTHREAD_MUTEX_INITIALIZER;
static UbrRcuFreeNode *g_ubrRcuFreeList = NULL;

void UbrRcuRetireFree(void *ptr)
{
    if (ptr == NULL) {
        return;
    }
    UbrRcuFreeNode *node = (UbrRcuFreeNode *)malloc(sizeof(UbrRcuFreeNode));
    if (UNLIKELY(node == NULL)) {
        /* 分配失败时不立即 free：调用方可能刚摘链，仍有读者引用；本对象泄漏优于 UAF。 */
        HLC_LOG_ERROR("Retire RCU free node failed, ptr=%p leaked.", ptr);
        return;
    }
    node->ptr = ptr;
    LOCK_GUARD(g_ubrRcuFreeLock);
    node->next = g_ubrRcuFreeList;
    g_ubrRcuFreeList = node;
}

static void UbrRcuDrainRetired(void)
{
    pthread_mutex_lock(&g_ubrRcuFreeLock);
    UbrRcuFreeNode *list = g_ubrRcuFreeList;
    g_ubrRcuFreeList = NULL;
    pthread_mutex_unlock(&g_ubrRcuFreeLock);
    /* 清链在锁外完成，避免 free 期间持锁 */
    while (list != NULL) {
        UbrRcuFreeNode *next = list->next;
        FREE_PTR(list->ptr);
        FREE_PTR(list);
        list = next;
    }
}

void UbrRcuReadLock(void)
{
    ++g_ubrRcuReadDepth;
    ATOMIC_ADD(g_ubrRcuReaders, 1);
}

void UbrRcuReadUnlock(void)
{
    ATOMIC_SUB(g_ubrRcuReaders, 1);
    --g_ubrRcuReadDepth;
}

void UbrRcuResetAfterFork(void)
{
    ATOMIC_STORE(g_ubrRcuReaders, 0);
    g_ubrRcuReadDepth = 0;
    /* 子进程只剩 fork 线程：父进程可能恰好在 RetireFree/Drain 中持有该锁，必须重新初始化。 */
    (void)pthread_mutex_init(&g_ubrRcuFreeLock, NULL);
}

/* 等待 teardown 开始前已进入读临界区的读者全部退出。排除本线程自身计数，避免读路径
 * 内同步触发关闭时自死锁。 */
static void UbrRcuSynchronize(void)
{
    int self = (g_ubrRcuReadDepth > 0) ? 1 : 0;
    int readers = ATOMIC_LOAD(g_ubrRcuReaders);
    if (readers > self) {
        HLC_LOG_INFO("Trx reclaim waits for %d active reader(s) to drain.", readers - self);
        while (ATOMIC_LOAD(g_ubrRcuReaders) > self) {
            usleep(50);
        }
    }
    /* 仅当本线程不在读临界区时才回收延迟容器，避免释放自己仍可能引用的数据。 */
    if (self == 0) {
        UbrRcuDrainRetired();
    }
}

extern RETURN_CODE (*g_beforeSocketClose)(Socket *);
extern RETURN_CODE (*g_afterSocketClose)(Socket *);
extern RETURN_CODE (*g_afterUdpClose)(const char *, Socket *, int, UbrTrx *);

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


/* 共享内存名白名单校验：
 * 合法名形如 HLC_<IP:PORT>[_<IP:PORT>][_NODE][_IDX_IDX]_C/S，仅允许字母数字、':'、'_'、'.'，
 * 且必须以 HLC_ 为前缀。禁止 '/'、'\'、控制字符与 '..' 序列，避免名称被用于路径拼接
 * 或污染共享内存命名空间。 */
#define SHM_NAME_ALLOWED_PREFIX "HLC_"
#define SHM_NAME_MIN_SEPARATOR_CNT 2
#define SHM_NAME_MAX_SEPARATOR_CNT 10

RETURN_CODE CheckShmNameFormat(const char *name)
{
    if (UNLIKELY(name == NULL)) {
        HLC_LOG_ERROR("The shm name is null.");
        return HLC_ERR;
    }
    size_t nameLen = strnlen(name, SHM_MAX_NAME_BUFF_LEN);
    if (UNLIKELY(nameLen == 0 || nameLen >= SHM_MAX_NAME_BUFF_LEN)) {
        HLC_LOG_ERROR("Invalid shm name length=%zu.", nameLen);
        return HLC_ERR;
    }
    if (UNLIKELY(strncmp(name, SHM_NAME_ALLOWED_PREFIX, strlen(SHM_NAME_ALLOWED_PREFIX)) != 0)) {
        HLC_LOG_ERROR("Invalid shm name prefix, name=%s.", name);
        return HLC_ERR;
    }
    if (UNLIKELY(strstr(name, "..") != NULL)) {
        HLC_LOG_ERROR("Invalid '..' sequence in shm name, name=%s.", name);
        return HLC_ERR;
    }
    uint32_t separatorCnt = 0;
    for (const char *p = name; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '_') {
            separatorCnt++;
            continue;
        }
        if (UNLIKELY(!(isalnum(c) || c == ':' || c == '.'))) {
            HLC_LOG_ERROR("Invalid char 0x%02x in shm name, name=%s.", (uint32_t)c, name);
            return HLC_ERR;
        }
    }
    if (UNLIKELY(separatorCnt < SHM_NAME_MIN_SEPARATOR_CNT || separatorCnt > SHM_NAME_MAX_SEPARATOR_CNT)) {
        HLC_LOG_ERROR("Invalid shm name format, separator count=%u, name=%s.", separatorCnt, name);
        return HLC_ERR;
    }
    return HLC_OK;
}

void UbrTrxResetLockAfterFork(void)
{
    (void)pthread_mutex_init(&g_listenerMutexListLock, NULL);
    ListenerMutexNode *cur = g_listenerMutexList;
    while (cur != NULL) {
        (void)pthread_mutex_init(&cur->mutex, NULL);
        cur = cur->next;
    }
    /* fork 后子进程丢失 timer 线程，父进程未完成的异步清理回调不会在子进程执行；
     * 继承的计数必须清零，否则 SocketMgrDeInit 等待 g_ubrAsyncClearNum 归零会永久阻塞。 */
    ATOMIC_STORE(g_ubrAsyncClearNum, 0);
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
    size_t addrAlignedOffset = Aligned64Offset(localShm->addr + DATAQ_ADDR_OFFSET);  // assert offset+base < len
    HLC_DEBUG_LOG("UbrRx's localDataQ address will aligned with offset=%zu.", addrAlignedOffset);
    if (UNLIKELY(localShm->len < (size_t)DATAQ_ADDR_OFFSET + addrAlignedOffset)) {
        HLC_LOG_ERROR("Trx map local shared memory failed, shm len=%zu less than data queue offset=%zu, trx name=%s.",
            localShm->len, (size_t)DATAQ_ADDR_OFFSET + addrAlignedOffset, localShm->name);
        return HLC_ERR;
    }
    trx->ubrRx.localDataQ.addr = localShm->addr + DATAQ_ADDR_OFFSET + addrAlignedOffset;
    trx->ubrRx.localDataQ.len = localShm->len - DATAQ_ADDR_OFFSET - addrAlignedOffset;
    trx->ubrRx.capacity = (uint32_t)(trx->ubrRx.localDataQ.len / UBR_MSG_DATA_CHUNK_SIZE);
    if (UNLIKELY(trx->ubrRx.capacity == 0)) {
        HLC_LOG_ERROR("Trx map local shared memory failed, capacity is 0, shm len=%zu, trx name=%s.",
            localShm->len, localShm->name);
        return HLC_ERR;
    }
    trx->ubrRx.readPos = 0;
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
    size_t addrAlignedOffset = Aligned64Offset(remoteShm->addr + DATAQ_ADDR_OFFSET);  // assert offset+base < len
    HLC_DEBUG_LOG("UbrTx's remoteDataQ will aligned with offset=%zu.", addrAlignedOffset);
    /* 远端 shm 长度来自对端，若小于固定偏移，后续 len - 偏移 会下溢成超大 size_t，
     * 导致 capacity 异常并触发越界写，必须在此拦截。 */
    if (UNLIKELY(remoteShm->len < (size_t)DATAQ_ADDR_OFFSET + addrAlignedOffset)) {
        HLC_LOG_ERROR("Trx map remote shared memory failed, shm len=%zu less than data queue offset=%zu, name=%s.",
            remoteShm->len, (size_t)DATAQ_ADDR_OFFSET + addrAlignedOffset, remoteShm->name);
        return HLC_ERR;
    }
    trx->ubrTx.remoteDataQ.addr = remoteShm->addr + DATAQ_ADDR_OFFSET + addrAlignedOffset;
    trx->ubrTx.remoteDataQ.len = remoteShm->len - DATAQ_ADDR_OFFSET - addrAlignedOffset;
    trx->ubrTx.capacity = (uint32_t)(trx->ubrTx.remoteDataQ.len / UBR_MSG_DATA_CHUNK_SIZE);
    if (UNLIKELY(trx->ubrTx.capacity == 0)) {
        HLC_LOG_ERROR("Trx map remote shared memory failed, capacity is 0, shm len=%zu, trx name=%s.",
            remoteShm->len, remoteShm->name);
        return HLC_ERR;
    }
    trx->ubrTx.writePos = 0;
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
        HLC_LOG_ERROR("Trx apply local shared memory failed, local shm name=%s, rc=%d.",
            localTrxShm->name, rc);
        if (rc == SHM_ERR_EXIST) {
            rc = UBR_ERR_ADDR_IN_USE;
        }
        return rc;
    }
    rc = UbrTrxMapLocalShm(trx, localTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map local shared memory failed, local shm name=%s.", localTrxShm->name);
        ShmLocalFree(localTrxShm);
        return rc;
    }
    ((UbrDataStatusQMsg *)trx->ubrTx.localDataStatusQ.addr)->timeout = g_hlcConfig->connectTimeout;
    rc = GetHlcDealMsgMaxCnt(trx->ubrRx.capacity, &trx->ubrRx.dealMsgMaxCnt);
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("Get hlc deal msg max cnt, local shm name=%s.", localTrxShm->name);
        ShmLocalFree(localTrxShm);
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
    return HLC_OK;
}

STATIC RETURN_CODE UbrTrxMapLocalMetaShm(UbrTrx *trx, SHM *localMetaShm)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx map local meta shared memory failed, trx is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(localMetaShm == NULL)) {
        HLC_LOG_ERROR("Trx map local meta shared memory failed, localMetaShm is null.");
        return HLC_ERR;
    }
    trx->localMetaShm = *localMetaShm;
    trx->ubrTx.localMetaStatusQ.addr = localMetaShm->addr + METASTATUSQ_ADDR_OFFSET;
    trx->ubrTx.localMetaStatusQ.len = UBR_METASTATUSQ_LEN;
    size_t addrAlignedOffset = Aligned64Offset(localMetaShm->addr + METAQ_ADDR_OFFSET);
    if (UNLIKELY(localMetaShm->len < (size_t)METAQ_ADDR_OFFSET + addrAlignedOffset)) {
        HLC_LOG_ERROR("Trx map local meta shared memory failed, shm len=%zu less than meta queue offset=%zu, name=%s.",
            localMetaShm->len, (size_t)METAQ_ADDR_OFFSET + addrAlignedOffset, localMetaShm->name);
        return HLC_ERR;
    }
    trx->ubrRx.localMetaQ.addr = localMetaShm->addr + METAQ_ADDR_OFFSET + addrAlignedOffset;
    trx->ubrRx.localMetaQ.len = localMetaShm->len - METAQ_ADDR_OFFSET - addrAlignedOffset;
    trx->ubrRx.metaCapacity = (uint32_t)(trx->ubrRx.localMetaQ.len / UBR_MSG_DATA_CHUNK_SIZE);
    if (UNLIKELY(trx->ubrRx.metaCapacity == 0)) {
        HLC_LOG_ERROR("Trx map local meta shared memory failed, capacity is 0, shm len=%zu, name=%s.",
            localMetaShm->len, localMetaShm->name);
        return HLC_ERR;
    }
    trx->ubrRx.metaReadPos = 0;
    return HLC_OK;
}
 
STATIC RETURN_CODE UbrTrxMapRemoteMetaShm(UbrTrx *trx, SHM *remoteMetaShm)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx map remote meta shared memory failed, trx is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(remoteMetaShm == NULL)) {
        HLC_LOG_ERROR("Trx map remote meta shared memory failed, remoteMetaShm is null.");
        return HLC_ERR;
    }
    trx->remoteMetaShm = *remoteMetaShm;
    trx->ubrRx.remoteMetaStatusQ.addr = remoteMetaShm->addr + METASTATUSQ_ADDR_OFFSET;
    trx->ubrRx.remoteMetaStatusQ.len = UBR_METASTATUSQ_LEN;
    size_t addrAlignedOffset = Aligned64Offset(remoteMetaShm->addr + METAQ_ADDR_OFFSET);
    if (UNLIKELY(remoteMetaShm->len < (size_t)METAQ_ADDR_OFFSET + addrAlignedOffset)) {
        HLC_LOG_ERROR("Trx map remote meta shared memory failed, shm len=%zu less than meta queue offset=%zu, trx name=%s.",
            remoteMetaShm->len, (size_t)METAQ_ADDR_OFFSET + addrAlignedOffset, remoteMetaShm->name);
        return HLC_ERR;
    }
    trx->ubrTx.remoteMetaQ.addr = remoteMetaShm->addr + METAQ_ADDR_OFFSET + addrAlignedOffset;
    trx->ubrTx.remoteMetaQ.len = remoteMetaShm->len - METAQ_ADDR_OFFSET - addrAlignedOffset;
    trx->ubrTx.metaCapacity = (uint32_t)(trx->ubrTx.remoteMetaQ.len / UBR_MSG_DATA_CHUNK_SIZE);
    if (UNLIKELY(trx->ubrTx.metaCapacity == 0)) {
        HLC_LOG_ERROR("Trx map remote meta shared memory failed, capacity is 0, shm len=%zu, name=%s.",
            remoteMetaShm->len, remoteMetaShm->name);
        return HLC_ERR;
    }
    trx->ubrTx.metaWritePos = 0;
    return HLC_OK;
}
 
RETURN_CODE UbrTrxMapMetaShm(UbrTrx *trx, SHM *localMetaShm, SHM *remoteMetaShm)
{
    RETURN_CODE rc = UbrTrxMapLocalMetaShm(trx, localMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map local meta shared memory failed.");
        return rc;
    }
    rc = UbrTrxMapRemoteMetaShm(trx, remoteMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map remote meta shared memory failed.");
        return rc;
    }
    return HLC_OK;
}
 
STATIC RETURN_CODE ApplyAndMapLocalMetaShm(UbrTrx *trx, SHM *localMetaShm, SHM *localTrxShm)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx map local meta shared memory failed, trx is null.");
        return HLC_ERR;
    }
 
    int result = snprintf_s(localMetaShm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
        "%s_META", localTrxShm->name);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Generate local meta shm name failed, ret=%d.", result);
        return HLC_ERR;
    }
 
    RETURN_CODE rc = ShmLocalCalloc(localMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply local meta shared memory failed, local meta shm name=%s, rc=%d.",
            localMetaShm->name, rc);
        if (rc == SHM_ERR_EXIST) {
            rc = UBR_ERR_ADDR_IN_USE;
        }
        return rc;
    }
    rc = UbrTrxMapLocalMetaShm(trx, localMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map local meta shared memory failed, local meta shm name=%s.", localMetaShm->name);
        ShmLocalFree(localMetaShm);
        return rc;
    }
    return HLC_OK;
}
 
STATIC RETURN_CODE ApplyAndMapRemoteMetaShm(UbrTrx *trx, SHM *remoteMetaShm)
{
    RETURN_CODE rc = ShmRemoteMalloc(remoteMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply remote meta shared memory failed.");
        return rc;
    }
    rc = UbrTrxMapRemoteMetaShm(trx, remoteMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx map remote meta shared memory failed.");
        ShmRemoteFree(remoteMetaShm);
        return rc;
    }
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

static RETURN_CODE EnsureLockDirExists(void)
{
    struct stat st;
    if (stat(LOCK_FILE_DIR_PATH, &st) == 0 && S_ISDIR(st.st_mode)) {
        return HLC_OK;
    }
    if (mkdir(LOCK_FILE_DIR_PATH, LOCK_FILE_DIR_MODE) == -1 && errno != EEXIST) {
        HLC_LOG_ERROR("Failed to create directory.path=%s, errno= %d", LOCK_FILE_DIR_PATH, errno);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE BuildLockFilePath(const char *listenerName, char *lockFilePath, size_t lockFilePathLen)
{
    int result = snprintf_s(lockFilePath, lockFilePathLen, lockFilePathLen - 1, "%s/%s%s",
        LOCK_FILE_DIR_PATH, listenerName, LOCK_FILE_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Failed to generate lock file path. Path: %s, Ret: %d", lockFilePath, result);
        return HLC_ERR;
    }
    return HLC_OK;
}

/* 打开锁文件：权限受限视为被占用并重试，超时兜底返回 HLC_ERR_TIMEOUT */
static RETURN_CODE OpenLockFile(const char *lockFilePath, int *lockFd, mode_t mode, uint64_t startTime)
{
    for (;;) {
        *lockFd = open(lockFilePath, O_RDWR | O_CREAT | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC, mode);
        if (*lockFd != -1) {
            if (fchmod(*lockFd, mode) == -1) {
                HLC_LOG_WARN("fchmod failed. Path: %s, Errno: %d", lockFilePath, errno);
            }
            return HLC_OK;
        }
        if (errno != EACCES && errno != EPERM) {
            HLC_LOG_ERROR("Failed to open lock file. Path: %s, Errno: %d", lockFilePath, errno);
            return HLC_ERR;
        }
        /* 不再 unlink：锁文件可能被其他合法进程以更高权限持有，删除会破坏其互斥语义；
         * 也防止攻击者制造权限错误诱导本端删除有效锁文件。按“占用”等待并重试，超时兜底 */
        HLC_LOG_INFO_LIMIT("Lock file permission restricted, treat as occupied and retry. Path: %s", lockFilePath);
        /* 退出流程中不能再按 connectTimeout（秒级）等待，否则 HlcFini 等不到回调返回就销毁模块。 */
        if (UNLIKELY(HlcIsShuttingDown() != 0)) {
            HLC_LOG_INFO("Hlc is shutting down, skip waiting lock file. Path: %s", lockFilePath);
            *lockFd = -1;
            return HLC_ERR;
        }
        if (HasTimedOut(startTime, g_hlcConfig->connectTimeout) != HLC_OK) {
            HLC_LOG_ERROR("Acquire Lock failed (permission) task time out. Path: %s", lockFilePath);
            *lockFd = -1;
            return HLC_ERR_TIMEOUT;
        }
    }
}

static RETURN_CODE CheckOpenLockFileType(int lockFd, const char *lockFilePath, struct stat *stOpened)
{
    if (fstat(lockFd, stOpened) != 0 || !S_ISREG(stOpened->st_mode)) {
        HLC_LOG_ERROR("Lock file is not a regular file. Path: %s", lockFilePath);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE AcquireFlockWithTimeout(int lockFd, const char *lockFilePath, uint64_t startTime)
{
    while (flock(lockFd, LOCK_EX | LOCK_NB) != 0) {
        if (errno != EWOULDBLOCK) {
            HLC_LOG_ERROR("Failed to acquire lock. Path: %s, Errno: %d", lockFilePath, errno);
            return HLC_ERR;
        }
        HLC_LOG_INFO_LIMIT("Resource locked by another process. Try again later.");
        /* 退出流程中不能再按 connectTimeout（秒级）等待，否则 HlcFini 等不到回调返回就销毁模块。 */
        if (UNLIKELY(HlcIsShuttingDown() != 0)) {
            HLC_LOG_INFO("Hlc is shutting down, skip waiting file lock. Path: %s", lockFilePath);
            return HLC_ERR;
        }
        if (HasTimedOut(startTime, g_hlcConfig->connectTimeout) != HLC_OK) {
            HLC_LOG_ERROR("Aquire Lock failed, task time out.");
            return HLC_ERR_TIMEOUT;
        }
        usleep(1);
    }
    return HLC_OK;
}

static RETURN_CODE VerifyLockNotReplaced(const char *lockFilePath, const struct stat *stOpened, uint64_t startTime)
{
    struct stat stPath;
    if (stat(lockFilePath, &stPath) == 0 &&
        stPath.st_dev == stOpened->st_dev && stPath.st_ino == stOpened->st_ino) {
        return HLC_OK;
    }
    /* open->flock 窗口内文件被替换/删除，锁到旧 inode 会使互斥失效，关闭后重试 */
    HLC_LOG_ERROR("Lock file replaced during acquisition, retry. Path: %s", lockFilePath);
    if (HasTimedOut(startTime, g_hlcConfig->connectTimeout) != HLC_OK) {
        return HLC_ERR_TIMEOUT;
    }
    return HLC_ERR;
}

RETURN_CODE AcquireFileLock(const char *listenerName, int *lockFd, mode_t mode)
{
    RETURN_CODE rc = EnsureLockDirExists();
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }

    char lockFilePath[LOCK_FILE_PATH_LEN] = {0};
    rc = BuildLockFilePath(listenerName, lockFilePath, LOCK_FILE_PATH_LEN);
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }

    uint64_t startTime = GetCurNanoSeconds();
    struct stat stOpened;
    *lockFd = -1;

retry_open:
    rc = OpenLockFile(lockFilePath, lockFd, mode, startTime);
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }
    rc = CheckOpenLockFileType(*lockFd, lockFilePath, &stOpened);
    if (UNLIKELY(rc != HLC_OK)) {
        (void)sys_close(*lockFd);
        *lockFd = -1;
        return rc;
    }
    rc = AcquireFlockWithTimeout(*lockFd, lockFilePath, startTime);
    if (UNLIKELY(rc != HLC_OK)) {
        (void)sys_close(*lockFd);
        *lockFd = -1;
        return rc;
    }
    rc = VerifyLockNotReplaced(lockFilePath, &stOpened, startTime);
    if (UNLIKELY(rc == HLC_ERR)) {
        (void)sys_close(*lockFd);
        *lockFd = -1;
        goto retry_open;
    }
    if (UNLIKELY(rc != HLC_OK)) {
        (void)sys_close(*lockFd);
        *lockFd = -1;
        return rc;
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
        if (trx->timerFd >= 0) {
            DeleteTimerSafe((uint32_t)trx->timerFd);
            trx->timerFd = -1;
        }
        HLC_LOG_ERROR("Ubr %s add heartbeat timer failed.", trx->localShm.name);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE UbrMapRemoteShmAddTimer(SHM *localTrxShm, UbrTrx *trx, const char *localName)
{
    size_t remoteServerLen =
        UBR_MSG_DATA_CHUNK_SIZE * (((UbrDataStatusQMsg *)(trx->ubrTx.localDataStatusQ.addr))->tail + 1) +
        UBR_MSG_DATA_CHUNK_SIZE * ((DATAQ_ADDR_OFFSET / UBR_MSG_DATA_CHUNK_SIZE) + 1);
    SHM remoteTrxShm = {NULL, remoteServerLen, 0, {0}, localTrxShm->fd};
    int result = snprintf_s(remoteTrxShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s_%s",
        SHM_NAME_PREFIX, localName, SERVER_SHM_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy server shared memory name failed, localName=%s, ret=%d.", localName, result);
        return HLC_ERR;
    }
    RETURN_CODE rc = ApplyAndMapRemoteShm(trx, &remoteTrxShm);  // 映射对端共享内存
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Connect Trx map shared memory failed, remote shm=%s.", remoteTrxShm.name);
        return rc;
    }

    size_t remoteServerMetaLen =
        UBR_MSG_DATA_CHUNK_SIZE * (((UbrDataStatusQMsg *)(trx->ubrTx.localMetaStatusQ.addr))->tail + 1) +
        UBR_MSG_DATA_CHUNK_SIZE * ((METAQ_ADDR_OFFSET / UBR_MSG_DATA_CHUNK_SIZE) + 1);
    SHM remoteMetaShm = {NULL, remoteServerMetaLen, 0, {0}, localTrxShm->fd};
    result = snprintf_s(remoteMetaShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
        "%s_%s_" SERVER_SHM_NAME_SUFFIX "_META", SHM_NAME_PREFIX, localName);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy server meta shared memory name failed, localName=%s, ret=%d.", localName, result);
        ShmRemoteFree(&remoteTrxShm);
        return HLC_ERR;
    }
    rc = ApplyAndMapRemoteMetaShm(trx, &remoteMetaShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Connect Trx map meta shared memory failed, remote meta shm=%s.", remoteMetaShm.name);
        ShmRemoteFree(&remoteTrxShm);
        return rc;
    }

    if (UNLIKELY(UbrAddTimer(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Ubr add timer failed, localName=%s.", localName);
        ShmRemoteFree(&remoteTrxShm);
        ShmRemoteFree(&remoteMetaShm);
        return HLC_ERR;
    }
    return HLC_OK;
}

static inline void CopyByte(UbrTrx *trx, int8_t *dst, int8_t *src)
{
    if (UNLIKELY(trx->isLocal == 1)) {
        Copy64ByteLocal3((uint8_t *)dst, (uint8_t *)src);
    } else {
        Copy64Byte(dst, src);
    }
}

STATIC RETURN_CODE UbrTrxWriteListenerQ(UbrTrx *trx, SHM *listenerQShm, SHM *localTrxShm,
    uint32_t connectTimeout, const char *localName)
{
    /* 写入 listenerQ 的名称会被对端直接用作共享内存名，客户端侧先做白名单校验 */
    if (UNLIKELY(CheckShmNameFormat(localTrxShm->name) != HLC_OK)) {
        HLC_LOG_ERROR("Invalid local shm name, name=%s.", localTrxShm->name);
        return HLC_ERR;
    }
    UbrListenerData *writePosListenQ = (UbrListenerData *)listenerQShm->addr + g_hlcConfig->nodeLocation;
    UbrListenerData writePosMsg = {{0}, localTrxShm->len, UBR_MSG_CHUNK_EXIST, connectTimeout};
    int ret = strncpy_s(writePosMsg.name, SHM_MAX_NAME_BUFF_LEN, localTrxShm->name, SHM_MAX_NAME_BUFF_LEN - 1);
    if (ret != 0) {
        HLC_LOG_ERROR("Copy local shared memory name failed, ret=%d.", ret);
        return HLC_ERR;
    }

    CopyByte(trx, (int8_t *)writePosListenQ, (int8_t *)&writePosMsg);
    
    uint64_t startTime = GetCurNanoSeconds();
    for (;;) {
        /* 先判退出：HlcFini 只等有限时间就要销毁 UbrMgr/ShmMgr，不能用 connectTimeout（秒级）
         * 继续等对端 accept。必须在解引用队列之前判断，避免退出期 trx 槽已被回收后先读后判。 */
        if (UNLIKELY(HlcIsShuttingDown() != 0)) {
            HLC_LOG_INFO("Hlc is shutting down, skip waiting peer accept for %s.", localTrxShm->name);
            if (memset_s(writePosListenQ, sizeof(UbrListenerData), 0, sizeof(UbrListenerData)) != EOK) {
                HLC_LOG_ERROR("Connect trx %s memset_s failed.", localName);
            }
            return HLC_ERR;
        }
        /* 每轮重新读取队址：trx 可能被并发清理归还池（Release 会把该地址置 NULL），
         * 缓存旧值会解引用已失效地址。 */
        UbrEventQMsg *localTxEventQ = (UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr;
        if (UNLIKELY(localTxEventQ == NULL)) {
            HLC_LOG_ERROR("Trx %s localTxEventQ addr is NULL, abort waiting peer accept.", localTrxShm->name);
            if (memset_s(writePosListenQ, sizeof(UbrListenerData), 0, sizeof(UbrListenerData)) != EOK) {
                HLC_LOG_ERROR("Connect trx %s memset_s failed.", localName);
            }
            return HLC_ERR;
        }
        if (localTxEventQ->flag == UBR_STATE_CONNECTED) {
            break;
        }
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

static RETURN_CODE UbrTrxInitLocalShm(const char *localName, const uint32_t fd, UbrTrx **ubrTrxPtr,
    const UbrTrxType type, uint32_t isLocal)
{
    RETURN_CODE rc = HLC_OK;
    if (UNLIKELY((rc = AcquireUbrTrxFromMgr(ubrTrxPtr)) != HLC_OK)) {
        HLC_LOG_ERROR("Acquire ubrtrx failed, localName=%s.", localName);
        return rc;
    }

    UbrTrx *trx = *ubrTrxPtr;
    trx->type = type;
    trx->isLocal = isLocal;
    size_t localClientShmLen = (size_t)(g_hlcConfig->dataQueueSize) * MB_TO_BYTE;
    SHM localTrxShm = {NULL, localClientShmLen, 0, {0}, fd};  // 申请本端共享内存
    rc = ApplyAndMapLocalShm(trx, &localTrxShm, localName);
    if (UNLIKELY(rc != HLC_OK)) {    // 本端共享内存
        HLC_LOG_ERROR("Trx apply or map local shared memory failed, localName=%s.", localName);
        (void)ReleaseUbrTrxFromMgr(trx);
        return rc;
    }

    size_t localMetaShmLen = (size_t)(g_hlcConfig->dataQueueSize) * MB_TO_BYTE;
    SHM localMetaTrxShm = {NULL, localMetaShmLen, 0, {0}, fd};
    rc = ApplyAndMapLocalMetaShm(trx, &localMetaTrxShm, &localTrxShm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply or map local meta shared memory failed, localName=%s.", localName);
        ShmLocalFree(&localTrxShm);
        ReleaseUbrTrxFromMgr(trx);
        return rc;
    }
    return HLC_OK;
}

static void CleanupTrxLocalShmOnConnectFail(UbrTrx *trx)
{
    UbrForkBarrierReadLock();
    ShmLocalFree(&trx->localShm);
    ShmLocalFree(&trx->localMetaShm);
    UbrForkBarrierReadUnlock();
    (void)ReleaseUbrTrxFromMgr(trx);
}

static void CleanupTrxOnConnectReqFail(UbrTrx *trx, SHM *listenerQShm, int lockfd)
{
    /* 可能已注册关链/心跳定时器，必须先安全停止，避免定时器回调继续指向即将释放的 trx 槽。 */
    UbrTrxStopTimers(trx);
    ATOMIC_STORE(trx->destroying, 1);
    UbrForkBarrierReadLock();
    ShmRemoteFree(listenerQShm);
    UbrTrxFreeShm(trx);
    UbrForkBarrierReadUnlock();
    ATOMIC_STORE(trx->refCnt, 0);
    (void)ReleaseUbrTrxFromMgr(trx);
    ReleaseFileLock(lockfd);
}

RETURN_CODE UbrTrxConnect(const char *listenerName, const char *localName, const uint32_t fd, UbrTrx **ubrTrxPtr,
    const UbrTrxType type, uint32_t isLocal)
{
    uint64_t connectStart = LatencyStart();
    RETURN_CODE rc = CheckTrxConnectParam(listenerName, localName);
    if (UNLIKELY(rc != HLC_OK)) {
        return rc;
    }
    /* 退出流程中不再新建连接：UbrMgr/ShmMgr 随后就会被销毁，此时申请 trx/shm 会与清理并发，
     * 造成回调持有已归还/已释放的 trx。 */
    if (UNLIKELY(HlcIsShuttingDown() != 0)) {
        HLC_LOG_INFO("Hlc is shutting down, skip connect for %s.", localName);
        return HLC_ERR;
    }

    SHM listenerQShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, fd};    // 获取listenerQ共享内存name
    int result = snprintf_s(listenerQShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s_%s",
        SHM_NAME_PREFIX, listenerName, SERVER_LISTENER_NAME_SUFFIX);
    if (UNLIKELY(result < 0)) {
        HLC_LOG_ERROR("Copy listener shared memory name failed, name=%s, ret=%d.", listenerName, result);
        return HLC_ERR;
    }

    if (UNLIKELY((rc = UbrTrxInitLocalShm(localName, fd, ubrTrxPtr, type, isLocal)) != HLC_OK)) {
        HLC_LOG_ERROR("Ubrtrx init local shm failed, localName=%s.", localName);
        return rc;
    }
    UbrTrx *trx = *ubrTrxPtr;
    int lockfd = -1;
    if (UNLIKELY((rc = AcquireFileLock(listenerName, &lockfd, LOCK_FILE_MODE)) != HLC_OK)) {
        HLC_LOG_ERROR("Acquire file lock failed, localName=%s, rc=%d.", localName, rc);
        CleanupTrxLocalShmOnConnectFail(trx);
        return rc;
    }

    if (UNLIKELY((rc = ShmRemoteMalloc(&listenerQShm)) != HLC_OK)) {
        HLC_LOG_ERROR("Trx apply listenerQ shm %s failed, local shm name=%s", listenerQShm.name, localName);
        CleanupTrxLocalShmOnConnectFail(trx);
        ReleaseFileLock(lockfd);
        return rc;
    }

    if (UNLIKELY((rc = UbrTrxConnectReq(&listenerQShm, &trx->localShm, trx, localName)) != HLC_OK)) {
        CleanupTrxOnConnectReqFail(trx, &listenerQShm, lockfd);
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
    if (UNLIKELY(!UbrTrxTryRefGet(trx))) {
        return HLC_ERR;
    }
    int sendRet;
    if (UNLIKELY(CheckTrxSendPreCheck(trx) != HLC_OK)) {
        sendRet = HLC_ERR;
        goto OUT;
    }
    if (trx->isLocal == 1 || bufLen >= g_hlcConfig->multiBlockModeThreshold) {
        sendRet = UbrTrxSendMultiBlock(trx, buf, bufLen);
        goto OUT;
    }
    sendRet = UbrTrxSendInline(trx, buf, bufLen);
OUT:
    UbrTrxRefPut(trx);
    return sendRet;
}

static RETURN_CODE UbrTrxHasEnoughWriteSpace(UbrTrx *trx, uint32_t needMsgChunkNum)
{
    // 计算Payload空间
    UbrDataStatusQMsg *dataStatusMsg = (UbrDataStatusQMsg *)trx->ubrTx.localDataStatusQ.addr;
    uint32_t cap = trx->ubrTx.capacity;
    uint32_t tail = dataStatusMsg->tail;
    uint32_t remainChunkNum = (trx->ubrTx.writePos > tail) ? (tail + cap - trx->ubrTx.writePos) :
        (tail - trx->ubrTx.writePos);
    // Payload空间不足，重试
    if (remainChunkNum < needMsgChunkNum) {
        return HLC_RETRY;
    }

    // 计算Meta空间
    UbrDataStatusQMsg *metaStatusMsg = (UbrDataStatusQMsg *)trx->ubrTx.localMetaStatusQ.addr;
    uint32_t metaCap = trx->ubrTx.metaCapacity;
    uint32_t metaTail = metaStatusMsg->tail;
    uint32_t metaRemainNum = (trx->ubrTx.metaWritePos > metaTail) ? (metaTail + metaCap - trx->ubrTx.metaWritePos) :
        (metaTail - trx->ubrTx.metaWritePos);
    uint32_t metaBlockCnt = (needMsgChunkNum + UBR_META_UPDATE_INTERVAL - 1) / UBR_META_UPDATE_INTERVAL;
    if (metaRemainNum < metaBlockCnt) {
        return HLC_RETRY;
    }
    return HLC_OK;
}

static void UbrTrxSendMeta(UbrTrx *trx, uint8_t isLast, uint32_t curMetaPos, uint32_t multiBlockCnt, uint32_t msgLen,
    uint32_t metaBlockCnt)
{
    UbrMultiBlockMeta *metaMsg = (UbrMultiBlockMeta *)trx->ubrTx.remoteMetaQ.addr;
    if (trx->isLocal == 1) {
        metaMsg[curMetaPos].totalChunkCnt = multiBlockCnt;
        metaMsg[curMetaPos].msgLen = msgLen;
        metaMsg[curMetaPos].metaBlockCnt = metaBlockCnt;
        __atomic_store_n(&metaMsg[curMetaPos].flag, isLast, __ATOMIC_RELEASE);
    } else {
        UbrMultiBlockMeta meta = {0};
        meta.flag = isLast;
        meta.totalChunkCnt = multiBlockCnt;
        meta.msgLen = msgLen;
        meta.metaBlockCnt = metaBlockCnt;
        Copy32Byte((int8_t *)&metaMsg[curMetaPos], (const int8_t *)&meta);
    }
}

int UbrTrxSendMultiBlock(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    if (UNLIKELY(CheckTrxSendPreCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }
    uint32_t needMsgChunkNum = CalcUbrMultiBlockChunkCnt(bufLen);
    if (UbrTrxHasEnoughWriteSpace(trx, needMsgChunkNum) != HLC_OK) {
        return HLC_RETRY;
    }
    UbrMultiBlockChunk *dataMsg = (UbrMultiBlockChunk *)trx->ubrTx.remoteDataQ.addr;
    uint32_t cap = trx->ubrTx.capacity;
    uint32_t metaCap = trx->ubrTx.metaCapacity;

    uint32_t copyOffset = 0;
    uint32_t curWritePos = trx->ubrTx.writePos;
    uint32_t curMetaPos = trx->ubrTx.metaWritePos;
    uint32_t thisCopyLen = 0;
    uint32_t multiBlockCnt = 0;
    uint32_t msgLen = 0;
    uint64_t unit = (uint64_t)UBR_MSG_DATA_CHUNK_SIZE * UBR_META_UPDATE_INTERVAL;
    uint32_t metaBlockCnt = (uint32_t)(((uint64_t)bufLen + unit - 1) / unit);

    for (uint32_t i = 0; i < needMsgChunkNum; i++) {
        thisCopyLen = (bufLen - copyOffset >= UBR_MSG_DATA_CHUNK_SIZE) ? UBR_MSG_DATA_CHUNK_SIZE : bufLen - copyOffset;
        if (trx->isLocal == 1) {
            (void)memcpy((int8_t *)&dataMsg[curWritePos], (const int8_t *)buf + copyOffset, thisCopyLen);
        } else {
            if (LIKELY(thisCopyLen == UBR_MSG_DATA_CHUNK_SIZE)) {
                Copy64Byte((int8_t *)&dataMsg[curWritePos], (const int8_t *)buf + copyOffset);
            } else {
                memcpy((int8_t *)&dataMsg[curWritePos], (const int8_t *)buf + copyOffset, thisCopyLen);
            }
        }
        copyOffset += thisCopyLen;
        if (++curWritePos == cap) { curWritePos = 0; }
        msgLen += thisCopyLen;
        ++multiBlockCnt;

        // 每 N 个数据块更新一次部分完成Meta
        if ((i + 1) % UBR_META_UPDATE_INTERVAL == 0 || i == needMsgChunkNum - 1) {
            __asm__ volatile("dmb ishst" ::: "memory");
            uint8_t isLast = (i == needMsgChunkNum - 1) ? UBR_MULTI_BLOCK_EOF : UBR_MULTI_BLOCK_EXIST;
            UbrTrxSendMeta(trx, isLast, curMetaPos, multiBlockCnt, msgLen, metaBlockCnt);
            if (++curMetaPos == metaCap) { curMetaPos = 0; }
            multiBlockCnt = 0;
            msgLen = 0;
            metaBlockCnt--;
        }
    }

    trx->ubrTx.writePos = curWritePos;
    trx->ubrTx.metaWritePos = curMetaPos;
    return (int)bufLen;
}

int UbrTrxSendInline(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    // 1. 计算并等待空间
    // 1.1 校验状态
    if (UNLIKELY(CheckTrxSendPreCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }
    // 1.2 计算空间
    UbrDataStatusQMsg *dataStatusMsg = (UbrDataStatusQMsg *)trx->ubrTx.localMetaStatusQ.addr;  // 状态共享内存地址
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrTx.remoteMetaQ.addr;  // 数据共享内存地址
    if (UNLIKELY(dataStatusMsg == NULL || dataMsg == NULL)) {
        HLC_LOG_ERROR("The trx localMetaStatusQ or remoteMetaQ addr is NULL.");
        return HLC_ERR;
    }
    uint32_t cap = trx->ubrTx.metaCapacity;
    uint32_t tail = dataStatusMsg->tail;
    uint32_t remainChunkNum = (trx->ubrTx.metaWritePos > tail) ? (tail + cap - trx->ubrTx.metaWritePos) :
        (tail - trx->ubrTx.metaWritePos);
    uint32_t needMsgChunkNum = CalcUbrMsgChunkCnt(bufLen);
    // 1.3 重试
    if (remainChunkNum < needMsgChunkNum) {
        return HLC_RETRY;
    }
    // 2. 数据拷贝：从用户buffer拷贝向共享内存
    UbrMsgFormat *msg = &(trx->ubrTx.localMsgSpace);  // 使用堆内存，提前申请并预取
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
        *((uint64_t *)msg->header) = UbrMsgHdrConstor(curFlag, curPktLen, curChunkNum);
        // 组装payload, 此处不使用安全函数，地址保证合法，提高性能（会被优化为ldp/sdp指令）
        memcpy(msg->payload.inner, (const uint8_t *)buf + totalSendLen, msg->header[UBR_MSG_LEN_INDEX]);
        // 2.2 发送数据包
        CopyByte(trx, (int8_t *)&dataMsg[trx->ubrTx.metaWritePos], (int8_t *)msg);
#ifdef UT
        DSB();
        curFlag = isLastPkt ? UBR_MSG_CHUNK_EOF : UBR_MSG_CHUNK_EXIST;
        dataMsg[trx->ubrTx.metaWritePos].header[UBR_MSG_FLAG_INDEX] = (uint8_t)curFlag;
#endif
        // 2.3 更新标志位与发送数据量
        trx->ubrTx.metaWritePos = (trx->ubrTx.metaWritePos + 1) % cap;
        totalSendLen += (uint32_t)curPktLen;
        remainBufLen -= (uint32_t)curPktLen;
    }
    return (int)totalSendLen;
}

static RETURN_CODE CheckTrxRecvParam(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx recv failed, trx is null.");
        errno = EINTR;
        return HLC_ERR;
    }

    if (UNLIKELY((UbrEventQMsg *)trx->ubrRx.localRxEventQ.addr == NULL)) {
        HLC_LOG_ERROR("Trx recv failed, localRxEventQ addr is NULL.");
        errno = EINTR;
        return HLC_ERR;
    }

    if (UNLIKELY(trx->ubrRx.trxState != UBR_STATE_CONNECTED)) {
        /* 对端关闭后该 trx 仍暂存于 rdlist 等待版本号重建，UbrTrxRecv 会按 HLC_RETRY 轮询直至被剔除；
         * 此处仅状态不对，属依赖上述正常回收流程的过渡场景，用限频 WARN 避免阻塞 recvfrom/FairRecv 刷屏。 */
        HLC_LOG_WARN_LIMIT("Trx recv failed, trx is not connected state=%d.", trx->ubrRx.trxState);
        errno = EINTR;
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
        ((UbrDataStatusQMsg *)trx->ubrRx.remoteMetaStatusQ.addr)->tail = trx->ubrRx.metaReadPos;
        trx->ubrRx.dealMsgNum = 0;
    }
    if (++trx->ubrRx.metaReadPos == trx->ubrRx.metaCapacity) { trx->ubrRx.metaReadPos = 0; }
}

static inline bool UbrMsgHeaderValid(uint8_t chunkMsgLen, uint8_t curIndex)
{
    return chunkMsgLen > 0 &&
           chunkMsgLen <= UBR_MSG_PAYLOAD_LEN &&
           curIndex <= chunkMsgLen;
}

/* 拷贝一个 inline chunk 的剩余数据到 buf，并推进块内游标；整块读完时置空并更新队列尾 */
static RETURN_CODE UbrTrxRecvInlineChunk(UbrTrx *trx, UbrMsgFormat *currentChunk, uint8_t *buf,
    int32_t *totalCopied, int32_t *remainingLen)
{
    uint8_t chunkMsgLen = currentChunk->header[UBR_MSG_LEN_INDEX];
    uint8_t curIndex = currentChunk->header[UBR_MSG_CUR_INDEX];
    if (!UbrMsgHeaderValid(chunkMsgLen, curIndex)) {
        HLC_LOG_ERROR("Recv inline invalid header, len=%u cur=%u.", chunkMsgLen, curIndex);
        return HLC_ERR;
    }
    uint8_t availableData = chunkMsgLen - curIndex;
    int32_t copyLen = (*remainingLen < availableData) ? *remainingLen : availableData;
    memcpy(buf + *totalCopied, currentChunk->payload.inner + curIndex, (size_t)copyLen);
    *totalCopied += copyLen;
    *remainingLen -= copyLen;
    currentChunk->header[UBR_MSG_CUR_INDEX] += (uint8_t)copyLen;
    if (LIKELY(currentChunk->header[UBR_MSG_CUR_INDEX] == chunkMsgLen)) {
        currentChunk->header[UBR_MSG_FLAG_INDEX] = UBR_MSG_CHUNK_NONE;
        UpdateDataQTail(trx);
    }
    return HLC_OK;
}

int UbrTrxRecvBlockModeInline(UbrTrx *trx, uint8_t *buf, uint32_t bufLen)
{
    if (UNLIKELY(bufLen > (uint32_t)INT32_MAX)) {
        HLC_LOG_ERROR("Invalid bufLen:%u, exceed INT32_MAX.", bufLen);
        return HLC_ERR;
    }
    int32_t totalCopied = 0;
    int32_t remainingLen = (int32_t)bufLen;
    bool notEofEncountered = true;

    UbrRx *ubrRx = &trx->ubrRx;
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)ubrRx->localMetaQ.addr;
    bool needUpdateEpollEofPos = ubrRx->metaReadPos == ubrRx->epEofPos;
    // 超时截止时间循环内不变, 提前读取避免热自旋每轮重复访存(0表示无超时, 后续仅做寄存器比较)
    uint64_t recvEndNs = ubrRx->recvEndNs;

    // 2.主循环：持续读取直到缓冲区满或遇到EOF
    while (notEofEncountered && remainingLen > 0) {
        // 2.1 状态判断
        if (UNLIKELY(CheckTrxRecvPreCheck(trx) != HLC_OK)) {
            if (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) {
                HLC_LOG_INFO("Recv empty but peer has shutdown WR");
                return 0;
            }
            return HLC_ERR;
        }
        UbrMsgFormat *currentChunk = &dataMsg[ubrRx->metaReadPos];
        uint8_t flag = currentChunk->header[UBR_MSG_FLAG_INDEX];
        if (flag == UBR_MSG_CHUNK_NONE) {
            if (UNLIKELY(recvEndNs != 0 && SockIsTimeoutExpired(recvEndNs) && totalCopied == 0)) {
                return HLC_RETRY;
            }
            asm volatile("yield");
            continue;
        }
        if (flag == UBR_MSG_CHUNK_EOF) {
            notEofEncountered = false;
        }
        // 2.2 数据拷贝，接收数据包
        if (UbrTrxRecvInlineChunk(trx, currentChunk, buf, &totalCopied, &remainingLen) != HLC_OK) {
            return HLC_ERR;
        }
    }

    if (needUpdateEpollEofPos) {
        ubrRx->epEofPos = ubrRx->metaReadPos;
    }

    return (int)totalCopied;
}

static inline void UpdateDataQTailMulti(UbrTrx *trx, uint32_t num)
{
    trx->ubrRx.dealMsgNum += num;
    if (trx->ubrRx.dealMsgNum >= trx->ubrRx.dealMsgMaxCnt) {
        ((UbrDataStatusQMsg *)trx->ubrRx.remoteDataStatusQ.addr)->tail = trx->ubrRx.readPos;
        trx->ubrRx.dealMsgNum = 0;
    }
    trx->ubrRx.readPos += num;
    if (trx->ubrRx.readPos >= trx->ubrRx.capacity) {
        trx->ubrRx.readPos -= trx->ubrRx.capacity;
    }
}

static void UpdateMetaTail(UbrTrx *trx, UbrMultiBlockMeta *curMeta)
{
    UbrRx* ubrRx = &trx->ubrRx;
    curMeta->flag = UBR_MSG_CHUNK_NONE;
    if (ubrRx->chunkMsgPos != 0) {
        UpdateDataQTailMulti(trx, 1);
    }
    if (++ubrRx->metaReadPos == ubrRx->metaCapacity) { ubrRx->metaReadPos = 0; }
    ubrRx->chunkMsgPos = 0;
    ubrRx->handledChunkCnt = 0;
}

static uint32_t UbrTrxRecvDataFromMeta(UbrTrx *trx, uint8_t *buf, UbrMultiBlockMeta *curMeta, size_t totalCopied,
    uint32_t remainingLen)
{
    UbrRx* ubrRx = &trx->ubrRx;
    uint32_t cap = ubrRx->capacity;
    UbrMultiBlockChunk *dataMsg = (UbrMultiBlockChunk *)ubrRx->localDataQ.addr;

    uint32_t totalChunkCnt = curMeta->totalChunkCnt;    // 本次meta发送过来的块数量
    uint32_t msgLen = curMeta->msgLen;    // 本次meta发送过来的数据长度
    uint32_t handledChunkCnt = ubrRx->handledChunkCnt;    // 本次meta已读取的块数量
    uint32_t chunkMsgPos = ubrRx->chunkMsgPos;    // 本次meta当前块的偏移量
    uint64_t handledMsgLenU64 = (uint64_t)handledChunkCnt * UBR_MSG_DATA_CHUNK_SIZE + chunkMsgPos; // 已读取的数据长度
    // 对端共享内存 meta 数据不可信，统一校验避免无符号回绕/越界读写
    if (UNLIKELY(totalChunkCnt > cap || msgLen > (uint64_t)totalChunkCnt * UBR_MSG_DATA_CHUNK_SIZE ||
        handledMsgLenU64 > msgLen || handledChunkCnt > totalChunkCnt || chunkMsgPos >= UBR_MSG_DATA_CHUNK_SIZE)) {
        HLC_LOG_ERROR("Trx recv meta invalid, totalChunkCnt=%u, msgLen=%u, handledChunkCnt=%u, chunkMsgPos=%u.",
            totalChunkCnt, msgLen, handledChunkCnt, chunkMsgPos);
        UpdateMetaTail(trx, curMeta);
        return 0;
    }

    uint32_t availableDataLen = msgLen - (uint32_t)handledMsgLenU64;    // 本次meta剩余待接收的数据长度
    uint32_t availableChunkCnt = totalChunkCnt - handledChunkCnt;    // 本次meta剩余待接收的块数量
    uint32_t copyLen = (remainingLen < availableDataLen) ? remainingLen : availableDataLen;   // 可以接收的数据长度
    // 限制单次拷贝不超过 data 区实际剩余数据量，防止越界读
    uint64_t dataQuota = (uint64_t)availableChunkCnt * UBR_MSG_DATA_CHUNK_SIZE - chunkMsgPos;
    if (UNLIKELY((uint64_t)copyLen > dataQuota)) {
        copyLen = (uint32_t)dataQuota;
    }
    if ((uint64_t)ubrRx->readPos + availableChunkCnt <= cap) {
        memcpy(buf + totalCopied, ((UbrMultiBlockChunk *)&dataMsg[ubrRx->readPos])->data + chunkMsgPos, copyLen);
    } else {    // 数据在playload出现环回
        // 使用 uint64_t 中间运算，避免 (cap - readPos) * UBR_MSG_DATA_CHUNK_SIZE 在 uint32 下溢出
        uint32_t lastDataLen = (uint32_t)(((uint64_t)cap - ubrRx->readPos) * UBR_MSG_DATA_CHUNK_SIZE - chunkMsgPos);    // 末尾数据的长度
        uint32_t firstCopyLen = (lastDataLen < copyLen) ?  lastDataLen : copyLen;
        memcpy(buf + totalCopied, ((UbrMultiBlockChunk *)&dataMsg[ubrRx->readPos])->data + chunkMsgPos, firstCopyLen);
        if (copyLen > firstCopyLen) {
            memcpy(buf + totalCopied + firstCopyLen, ((UbrMultiBlockChunk *)&dataMsg[0])->data, copyLen - firstCopyLen);
        }
    }

    uint32_t chunkCnt = (chunkMsgPos + copyLen) / UBR_MSG_DATA_CHUNK_SIZE;
    ubrRx->handledChunkCnt += chunkCnt;
    ubrRx->chunkMsgPos = (chunkMsgPos + copyLen) % UBR_MSG_DATA_CHUNK_SIZE;
    handledMsgLenU64 = (uint64_t)ubrRx->handledChunkCnt * UBR_MSG_DATA_CHUNK_SIZE + ubrRx->chunkMsgPos;
    UpdateDataQTailMulti(trx, chunkCnt);
    if (LIKELY(handledMsgLenU64 == msgLen)) {
        UpdateMetaTail(trx, curMeta);
    }
    return copyLen;
}

int UbrTrxRecvBlockModeMultiBlock(UbrTrx *trx, uint8_t *buf, uint32_t bufLen)
{
    if (UNLIKELY(bufLen > (uint32_t)INT32_MAX)) {
        HLC_LOG_ERROR("Trx recv multi block bufLen=%u exceeds INT32_MAX, may overflow totalCopied.", bufLen);
        return HLC_ERR;
    }
    size_t totalCopied = 0;
    uint32_t remainingLen = bufLen;
    bool notEofEncountered = true;
 
    UbrRx* ubrRx = &trx->ubrRx;
    UbrMultiBlockMeta *metaMsg = (UbrMultiBlockMeta *)ubrRx->localMetaQ.addr;
    bool needUpdateEpollEofPos = ubrRx->metaReadPos == ubrRx->epEofPos;
    // 超时截止时间循环内不变, 提前读取避免热自旋每轮重复访存(0表示无超时, 后续仅做寄存器比较)
    uint64_t recvEndNs = ubrRx->recvEndNs;

    while (notEofEncountered && remainingLen > 0) {
        if (UNLIKELY(CheckTrxRecvPreCheck(trx) != HLC_OK)) {
            if (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) {
                HLC_LOG_INFO("Recv empty but peer has shutdown WR");
                return 0;
            }
            return HLC_ERR;
        }
        UbrMultiBlockMeta *curMeta = &metaMsg[ubrRx->metaReadPos];
        uint8_t flag = __atomic_load_n(&curMeta->flag, __ATOMIC_ACQUIRE);
        if (flag == UBR_MSG_CHUNK_NONE) {
            if (UNLIKELY(recvEndNs != 0 && SockIsTimeoutExpired(recvEndNs) && totalCopied == 0)) {
                return HLC_RETRY;
            }
            asm volatile("yield");
            continue;
        }
        if (flag == UBR_MULTI_BLOCK_EOF) {
            notEofEncountered = false;
        }

        uint32_t copyLen = UbrTrxRecvDataFromMeta(trx, buf, curMeta, totalCopied, remainingLen);
        totalCopied += copyLen;
        remainingLen -= copyLen;
    }
    uint32_t newTail = (ubrRx->metaReadPos == 0) ? (ubrRx->metaCapacity - 1) : ubrRx->metaReadPos - 1;
    ((UbrDataStatusQMsg *)trx->ubrRx.remoteMetaStatusQ.addr)->tail = newTail;
    if (needUpdateEpollEofPos) {
        ubrRx->epEofPos = ubrRx->metaReadPos;
    }
    return (int)totalCopied;
}

int UbrTrxRecvBlockMode(UbrTrx *trx, uint8_t *buf, uint32_t bufLen)
{
    if (UNLIKELY(!UbrTrxTryRefGet(trx))) {
        return HLC_ERR;
    }
    int recvRet;
    uint32_t metaReadPos;
    UbrMultiBlockMeta *metaMsg;
    uint8_t flag = UBR_MSG_CHUNK_NONE;
    uint64_t recvEndNs;
    if (UNLIKELY(CheckTrxRecvParam(trx, buf, bufLen) != HLC_OK)) {
        recvRet = HLC_ERR;
        goto OUT;
    }
    metaReadPos = trx->ubrRx.metaReadPos;
    metaMsg = (UbrMultiBlockMeta *)trx->ubrRx.localMetaQ.addr;
    recvEndNs = trx->ubrRx.recvEndNs;

    while (1) {
        if (UNLIKELY(CheckTrxRecvParam(trx, buf, bufLen) != HLC_OK)) {
            if (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) {
                HLC_LOG_INFO("Recv empty but peer has shutdown WR");
                recvRet = 0;
            } else {
                recvRet = HLC_ERR;
            }
            goto OUT;
        }
        flag = __atomic_load_n(&metaMsg[metaReadPos].flag, __ATOMIC_ACQUIRE);
        if (flag != UBR_MSG_CHUNK_NONE) {
            break;
        }
        if (UNLIKELY(recvEndNs != 0 && SockIsTimeoutExpired(recvEndNs))) {
            recvRet = HLC_RETRY;
            goto OUT;
        }
        asm volatile("yield");
    }

    if (flag & UBR_MSG_TYPE_MULTIBLOCK) {
        recvRet = UbrTrxRecvBlockModeMultiBlock(trx, buf, bufLen);
    } else {
        recvRet = UbrTrxRecvBlockModeInline(trx, buf, bufLen);
    }
OUT:
    UbrTrxRefPut(trx);
    return recvRet;
}

int UbrTrxRecv(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    if (UNLIKELY(!UbrTrxTryRefGet(trx))) {
        return HLC_ERR;
    }
    int recvRet;
    RETURN_CODE checkRc;
    uint32_t readPosEnd;
    UbrMultiBlockMeta *metaMsg;
    uint8_t flag;
    if (UNLIKELY(trx->ubrRx.trxState == UBR_STATE_CLOSED && trx->type == UDP_TRX)) {
        recvRet = HLC_RETRY;
        goto OUT;
    }
    checkRc = CheckTrxRecvParam(trx, buf, bufLen);
    if (UNLIKELY(checkRc != HLC_OK)) {
        recvRet = HLC_ERR;
        goto OUT;
    }
    readPosEnd = trx->ubrRx.metaReadPos;
    metaMsg = (UbrMultiBlockMeta *)trx->ubrRx.localMetaQ.addr;
    flag = __atomic_load_n(&metaMsg[readPosEnd].flag, __ATOMIC_ACQUIRE);
    if (flag == UBR_MSG_CHUNK_NONE) {
        recvRet = HLC_RETRY;
        goto OUT;
    }
    recvRet = UbrTrxRecvBlockMode(trx, buf, bufLen);
OUT:
    UbrTrxRefPut(trx);
    return recvRet;
}

static RETURN_CODE WritevHasEnoughSpace(UbrTrx *trx, size_t bufLen)
{
    UbrDataStatusQMsg *dataStatusMsg = (UbrDataStatusQMsg *)trx->ubrTx.localMetaStatusQ.addr;
    uint32_t cap = trx->ubrTx.metaCapacity;
    uint32_t tail = dataStatusMsg->tail;
    uint32_t remainChunkNum = (trx->ubrTx.metaWritePos > tail) ? (tail + cap - trx->ubrTx.metaWritePos) :
        (tail - trx->ubrTx.metaWritePos);
    uint32_t needMsgChunkNum = CalcUbrMsgChunkCnt(bufLen);
    if (remainChunkNum < needMsgChunkNum) {
        return HLC_RETRY;
    }
    return HLC_OK;
}

ssize_t UbrTrxWritevInline(UbrTrx *trx, const struct iovec *iov, int iovcnt, size_t bufLen)
{
    if (UNLIKELY(CheckTrxSendPreCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }

    RETURN_CODE rc = WritevHasEnoughSpace(trx, bufLen);
    if (rc != HLC_OK) {
        return rc;
    }

    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrTx.remoteMetaQ.addr;
    UbrMsgFormat *msg = &(trx->ubrTx.localMsgSpace);
    uint32_t needMsgChunkNum = CalcUbrMsgChunkCnt(bufLen);
    int curIov = 0;
    size_t curIovPos = 0;
    ssize_t totalSendLen = 0;
    size_t pktRemainN = 0;
    size_t iovRemain = 0;
    size_t fulled = 0;
    uint8_t isLastPkt = 0;
    uint64_t curFlag, curPktLen, curChunkNum;
    size_t remainBufLen = bufLen;
    while (remainBufLen > 0) {
        isLastPkt = (uint8_t)(remainBufLen <= UBR_MSG_PAYLOAD_LEN);
        curPktLen = isLastPkt ? (uint8_t)remainBufLen : UBR_MSG_PAYLOAD_LEN;
        curFlag = isLastPkt ? UBR_MSG_CHUNK_EOF : UBR_MSG_CHUNK_EXIST;
        curChunkNum = needMsgChunkNum--;
        *((uint64_t *)msg->header) = UbrMsgHdrConstor(curFlag, curPktLen, curChunkNum);
        pktRemainN = curPktLen;
        while (curIov < iovcnt && pktRemainN > 0) {
            iovRemain = (iov[curIov].iov_len - curIovPos);
            fulled = iovRemain > pktRemainN ? pktRemainN : iovRemain;
            memcpy((msg->payload.inner + (curPktLen - (uint8_t)pktRemainN)),
                (uint8_t *)(iov[curIov].iov_base) + curIovPos, fulled);
            pktRemainN -= fulled;
            curIovPos += fulled;
            if (curIovPos == iov[curIov].iov_len) {
                curIov++;
                curIovPos = 0;
            }
        }

        CopyByte(trx, (int8_t *)&dataMsg[trx->ubrTx.metaWritePos], (int8_t *)msg);

        trx->ubrTx.metaWritePos = (trx->ubrTx.metaWritePos + 1) % trx->ubrTx.metaCapacity;
        totalSendLen += (ssize_t)curPktLen;
        remainBufLen -= (size_t)curPktLen;
    }
    return totalSendLen;
}

static void UbrTrxWritevMultiBlockCopyData(UbrTrx *trx, const struct iovec *iov, int curIov, size_t curIovPos,
    UbrMultiBlockChunk *curData, size_t curPktPos, size_t thisCopyLen)
{
    if (trx->isLocal == 1) {
        (void)memcpy((int8_t *)curData + curPktPos, (const int8_t *)(iov[curIov].iov_base) + curIovPos, thisCopyLen);
    } else {
        if (curPktPos == 0 && thisCopyLen == UBR_MSG_DATA_CHUNK_SIZE) {
            Copy64Byte((int8_t *)curData, (const int8_t *)(iov[curIov].iov_base) + curIovPos);
        } else {
            memcpy((int8_t *)curData + curPktPos, (const int8_t *)(iov[curIov].iov_base) + curIovPos, thisCopyLen);
        }
    }
}
 
ssize_t UbrTrxWritevMultiBlock(UbrTrx *trx, const struct iovec *iov, int iovcnt, size_t bufLen)
{
    if (UNLIKELY(CheckTrxSendPreCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }

    uint32_t needMsgChunkNum = CalcUbrMultiBlockChunkCnt((uint32_t)bufLen);
    if (UbrTrxHasEnoughWriteSpace(trx, needMsgChunkNum) != HLC_OK) {
        return HLC_RETRY;
    }
    UbrMultiBlockChunk *dataMsg = (UbrMultiBlockChunk *)trx->ubrTx.remoteDataQ.addr;
    uint32_t curWritePos = trx->ubrTx.writePos;
    uint32_t curMetaPos = trx->ubrTx.metaWritePos;
    uint32_t multiBlockCnt = 0;
    uint32_t msgLen = 0;
    int curIov = 0;         // 要读取的iovec
    size_t curIovPos = 0;   // 当前读取到iovec的位置
    size_t thisCopyLen = 0; // 本次能拷贝的长度
    size_t remainBufLen = bufLen;
    uint64_t unit = (uint64_t)UBR_MSG_DATA_CHUNK_SIZE * UBR_META_UPDATE_INTERVAL;
    uint32_t metaBlockCnt = (uint32_t)(((uint64_t)bufLen + unit - 1) / unit);

    for (uint32_t i = 0; i < needMsgChunkNum; i++) {
        size_t pktRemainN = remainBufLen <= UBR_MSG_DATA_CHUNK_SIZE ? remainBufLen : UBR_MSG_DATA_CHUNK_SIZE;
        size_t curPktPos = 0;
        while (curIov < iovcnt && pktRemainN > 0) {
            thisCopyLen = iov[curIov].iov_len - curIovPos > pktRemainN ? pktRemainN : iov[curIov].iov_len - curIovPos;
            UbrMultiBlockChunk *curData = &dataMsg[curWritePos];
            UbrTrxWritevMultiBlockCopyData(trx, iov, curIov, curIovPos, curData, curPktPos, thisCopyLen);
            curIovPos += thisCopyLen;
            curPktPos += thisCopyLen;
            pktRemainN -= thisCopyLen;
            if (curIovPos == iov[curIov].iov_len) {
                curIov++;
                curIovPos = 0;
            }
        }
        remainBufLen -= curPktPos;
        if (++curWritePos == trx->ubrTx.capacity) { curWritePos = 0;}
        msgLen += (uint32_t)curPktPos;
        ++multiBlockCnt;

        // 每 N 个数据块更新一次部分完成Meta
        if ((i + 1) % UBR_META_UPDATE_INTERVAL == 0 || i == needMsgChunkNum - 1) {
            __asm__ volatile("dmb ishst" ::: "memory");
            uint8_t isLast = (i == needMsgChunkNum - 1) ? UBR_MULTI_BLOCK_EOF : UBR_MULTI_BLOCK_EXIST;
            UbrTrxSendMeta(trx, isLast, curMetaPos, multiBlockCnt, msgLen, metaBlockCnt);
            if (++curMetaPos == trx->ubrTx.metaCapacity) { curMetaPos = 0;}
            multiBlockCnt = 0;
            msgLen = 0;
            metaBlockCnt--;
        }
    }

    trx->ubrTx.writePos = curWritePos;
    trx->ubrTx.metaWritePos = curMetaPos;
    return (ssize_t)bufLen;
}

ssize_t UbrTrxWritev(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    if (UNLIKELY(iov == NULL || iovcnt <= 0 || iovcnt > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("Writev invalid iovec, iov=%p, iovcnt=%d.", (const void *)iov, iovcnt);
        errno = (iov == NULL) ? EFAULT : EINVAL;
        return HLC_ERR;
    }
    if (UNLIKELY(CheckTrxSendPreCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }
    size_t bufLen = 0;
    for (int i = 0; i < iovcnt; i++) {
        if (UNLIKELY(iov[i].iov_len > SIZE_MAX - bufLen)) {
            HLC_LOG_ERROR("Writev iov len overflow when accumulating. index=%d, iovLen=%zu.", i, iov[i].iov_len);
            return HLC_ERR;
        }
        bufLen += iov[i].iov_len;
    }
    if (UNLIKELY(bufLen > (size_t)UINT32_MAX)) {
        HLC_LOG_ERROR("Writev total length is too large. bufLen=%zu.", bufLen);
        return HLC_ERR;
    }
    // 根据 bufLen 自动选择发送模式
    if (trx->isLocal == 1 || bufLen >= g_hlcConfig->multiBlockModeThreshold) {
        return UbrTrxWritevMultiBlock(trx, iov, iovcnt, bufLen);
    }
    return UbrTrxWritevInline(trx, iov, iovcnt, bufLen);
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
    if (UNLIKELY(iov == NULL || iovcnt <= 0 || iovcnt > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("Readv invalid iovec, iov=%p, iovcnt=%d.", (const void *)iov, iovcnt);
        errno = (iov == NULL) ? EFAULT : EINVAL;
        return HLC_ERR;
    }
    /* 同 UbrTrxRecv：对端已关闭的 UDP trx 在 rdlist 中暂存时按无数据处理（recvmsg 路径），
     * 该判断在 CheckTrxRecvParam 之前执行，避免良性轮询进入错误日志；仅覆盖 UDP_TRX（与
     * version-bump 作用域一致，避免阻塞 FairRecvmsg 永久自旋）。 */
    if (UNLIKELY(trx != NULL && trx->ubrRx.trxState == UBR_STATE_CLOSED && trx->type == UDP_TRX)) {
        return HLC_RETRY;
    }
    RETURN_CODE checkRc = CheckTrxRecvParam(trx, iov, (uint32_t)iovcnt);
    if (UNLIKELY(checkRc != HLC_OK)) {
        return HLC_ERR;
    }
    uint32_t readPosEnd = trx->ubrRx.metaReadPos;
    UbrMultiBlockMeta *metaMsg = (UbrMultiBlockMeta *)trx->ubrRx.localMetaQ.addr;
    uint8_t flag = __atomic_load_n(&metaMsg[readPosEnd].flag, __ATOMIC_ACQUIRE);
    if (flag == UBR_MSG_CHUNK_NONE) {
        return HLC_RETRY;
    }
    return UbrTrxReadvBlockMode(trx, iov, iovcnt);
}

static inline bool CheckReadvPreCheck(UbrTrx *trx)
{
    if (UNLIKELY(CheckTrxRecvPreCheck(trx) != HLC_OK)) {
        if (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) {
            HLC_LOG_INFO("Read empty but peer has shutdown WR");
        }
        return false;
    }
    return true;
}

static inline bool CheckReadvHeader(uint8_t chunkMsgLen, uint8_t curIndex)
{
    if (!UbrMsgHeaderValid(chunkMsgLen, curIndex)) {
        HLC_LOG_ERROR("Readv invalid header, len=%u cur=%u.", chunkMsgLen, curIndex);
        return false;
    }
    return true;
}

/* 将当前 chunk 剩余数据拷贝到 iov 序列，推进 iov 游标、块内游标与剩余长度 */
static void ReadvCopyChunk(UbrMsgFormat *currentChunk, const struct iovec *iov, int iovcnt,
    int *iovIndex, size_t *iovPos, size_t *localRemainBufLen, ssize_t *totalRecvLen)
{
    uint8_t chunkMsgLen = currentChunk->header[UBR_MSG_LEN_INDEX];
    uint8_t curIndex = currentChunk->header[UBR_MSG_CUR_INDEX];
    uint8_t recvLen = *localRemainBufLen > (size_t)(chunkMsgLen - curIndex) ?
        (chunkMsgLen - curIndex) : (uint8_t)*localRemainBufLen;
    while (*iovIndex < iovcnt && recvLen > 0) {
        size_t copyLen = recvLen > (iov[*iovIndex].iov_len - *iovPos) ?
            iov[*iovIndex].iov_len - *iovPos : (size_t)recvLen;
        memcpy((uint8_t *)iov[*iovIndex].iov_base + *iovPos, currentChunk->payload.inner + curIndex, copyLen);
        recvLen -= (uint8_t)copyLen;
        *iovPos += copyLen;
        curIndex += (uint8_t)copyLen;
        if (*iovPos == iov[*iovIndex].iov_len) {
            (*iovIndex)++;
            *iovPos = 0;
        }
        *localRemainBufLen -= copyLen;
        *totalRecvLen += (ssize_t)copyLen;
    }
    currentChunk->header[UBR_MSG_CUR_INDEX] = curIndex;
}

static ssize_t StartReadv(UbrTrx *trx, const struct iovec *iov, int iovcnt, size_t remainBufLen)
{
    ssize_t totalRecvLen = 0;
    int iovIndex = 0;
    size_t iovPos = 0;
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)trx->ubrRx.localMetaQ.addr;
    bool notEofEncountered = true;
    size_t localRemainBufLen = remainBufLen;
    // 超时截止时间循环内不变, 提前读取避免热自旋每轮重复访存(0表示无超时, 后续仅做寄存器比较)
    uint64_t recvEndNs = trx->ubrRx.recvEndNs;
    while (notEofEncountered && localRemainBufLen > 0) {
        if (!CheckReadvPreCheck(trx)) {
            return (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) ? totalRecvLen : HLC_ERR;
        }
        UbrMsgFormat *currentChunk = &dataMsg[trx->ubrRx.metaReadPos];
        uint8_t flag = currentChunk->header[UBR_MSG_FLAG_INDEX];
        if (flag == UBR_MSG_CHUNK_NONE) {
            if (UNLIKELY(recvEndNs != 0 && SockIsTimeoutExpired(recvEndNs) && totalRecvLen == 0)) {
                return HLC_RETRY;
            }
            asm volatile("yield");
            continue;
        }
        if (flag == UBR_MSG_CHUNK_EOF) {
            notEofEncountered = false;
        }
        uint8_t chunkMsgLen = currentChunk->header[UBR_MSG_LEN_INDEX];
        uint8_t curIndex = currentChunk->header[UBR_MSG_CUR_INDEX];
        if (!CheckReadvHeader(chunkMsgLen, curIndex)) {
            return HLC_ERR;
        }
        ReadvCopyChunk(currentChunk, iov, iovcnt, &iovIndex, &iovPos, &localRemainBufLen, &totalRecvLen);
        if (currentChunk->header[UBR_MSG_CUR_INDEX] == chunkMsgLen) {
            currentChunk->header[UBR_MSG_FLAG_INDEX] = UBR_MSG_CHUNK_NONE;
            UpdateDataQTail(trx);
        }
    }
    return totalRecvLen;
}

ssize_t UbrTrxReadvBlockModeInline(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    if (UNLIKELY(CheckTrxRecvParam(trx, iov, (uint32_t)iovcnt) != HLC_OK)) {
        return HLC_ERR;
    }

    size_t remainBufLen = 0;
    for (int i = 0; i < iovcnt; i++) {
        if (UNLIKELY(remainBufLen > SIZE_MAX - iov[i].iov_len)) {
            HLC_LOG_ERROR("Readv iov total length overflow, iovcnt=%d.", iovcnt);
            return HLC_ERR;
        }
        remainBufLen += iov[i].iov_len;
    }

    bool needUpdateEpollEofPos = trx->ubrRx.metaReadPos == trx->ubrRx.epEofPos;
    ssize_t totalRecvLen = StartReadv(trx, iov, iovcnt, remainBufLen);

    // 更新EOF位置
    if (needUpdateEpollEofPos) {
        trx->ubrRx.epEofPos = trx->ubrRx.metaReadPos;
    }
    return totalRecvLen;
}

static RETURN_CODE UbrClearResourceCheck(UbrTrx *trx, uint64_t startTime, UbrCloseType closeType)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx close failed, trx is null.");
        return HLC_ERR;
    }

    UbrEventQMsg *localTxEventQ = (UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr;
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

    /* 定时器统一由异步销毁流程 UbrAsynClearCallback -> UbrTrxStopTimers 停止。 */
    (void)closeType;
    return HLC_OK;
}

static bool UbrTrxReadvMetaCheck(UbrTrx *trx, UbrMultiBlockMeta *curMeta, uint32_t cap, uint32_t totalChunkCnt,
    uint32_t msgLen, uint32_t handledChunkCnt, uint32_t chunkMsgPos, uint64_t handledMsgLenU64)
{
    if (UNLIKELY(totalChunkCnt > cap || msgLen > (uint64_t)totalChunkCnt * UBR_MSG_DATA_CHUNK_SIZE ||
        handledMsgLenU64 > msgLen || handledChunkCnt > totalChunkCnt || chunkMsgPos >= UBR_MSG_DATA_CHUNK_SIZE)) {
        HLC_LOG_ERROR("Trx readv meta invalid, totalChunkCnt=%u, msgLen=%u, handledChunkCnt=%u, chunkMsgPos=%u.",
            totalChunkCnt, msgLen, handledChunkCnt, chunkMsgPos);
        UpdateMetaTail(trx, curMeta);
        return false;
    }
    return true;
}

static void UbrTrxCopyReadvChunkData(UbrMultiBlockChunk *dataMsg, const struct iovec *iov, int iovIndex,
    size_t iovPos, size_t copyLen, uint32_t readPos, uint32_t availableChunkCnt, uint32_t cap, uint32_t chunkMsgPos)
{
    if ((uint64_t)readPos + availableChunkCnt <= cap) {
        memcpy((uint8_t *)iov[iovIndex].iov_base + iovPos, dataMsg[readPos].data + chunkMsgPos, copyLen);
        return;
    }
    // 数据在data区出现环回，分两段拷贝
    // 使用 uint64_t 中间运算，避免 (cap - readPos) * UBR_MSG_DATA_CHUNK_SIZE 在 uint32 下溢出
    size_t lastDataLen = (size_t)(((uint64_t)cap - readPos) * UBR_MSG_DATA_CHUNK_SIZE - chunkMsgPos);    // 末尾数据的长度
    size_t firstCopyLen = (lastDataLen < copyLen) ? lastDataLen : copyLen;
    memcpy((uint8_t *)iov[iovIndex].iov_base + iovPos, dataMsg[readPos].data + chunkMsgPos, firstCopyLen);
    if (copyLen > firstCopyLen) {
        memcpy((uint8_t *)iov[iovIndex].iov_base + iovPos + firstCopyLen, dataMsg[0].data, copyLen - firstCopyLen);
    }
}

static void UbrTrxUpdateReadvMeta(UbrTrx *trx, UbrRx *ubrRx, UbrMultiBlockMeta *curMeta, uint32_t handledChunkCnt,
    uint32_t chunkMsgPos, uint32_t msgLen)
{
    ubrRx->handledChunkCnt = handledChunkCnt;
    ubrRx->chunkMsgPos = chunkMsgPos;
    uint64_t handledMsgLenU64 = (uint64_t)handledChunkCnt * UBR_MSG_DATA_CHUNK_SIZE + chunkMsgPos;
    if (LIKELY(handledMsgLenU64 == msgLen)) {
        UpdateMetaTail(trx, curMeta);
    }
}

static size_t UbrTrxReadvDataFromMeta(UbrTrx *trx, UbrRx *ubrRx, const struct iovec *iov, int iovcnt,
    UbrMultiBlockMeta *curMeta, size_t remainBufLen, int *iovIndexPtr, size_t *iovPosPtr)
{
    int iovIndex = *iovIndexPtr;
    size_t iovPos = *iovPosPtr;
    uint32_t cap = ubrRx->capacity;
    UbrMultiBlockChunk *dataMsg = (UbrMultiBlockChunk *)trx->ubrRx.localDataQ.addr;
    size_t totalCopyLen = 0;

    uint32_t totalChunkCnt = curMeta->totalChunkCnt;    // 本次meta发送过来的块数量
    uint32_t msgLen = curMeta->msgLen;    // 本次meta发送过来的数据长度
    uint32_t handledChunkCnt = ubrRx->handledChunkCnt;    // 本次meta已读取的块数量
    uint32_t chunkMsgPos = ubrRx->chunkMsgPos;    // 本次meta当前块的偏移量
    uint64_t handledMsgLenU64 = (uint64_t)handledChunkCnt * UBR_MSG_DATA_CHUNK_SIZE + chunkMsgPos; // 已读取的数据长度
    // 对端共享内存 meta 数据不可信，统一校验避免无符号回绕/越界读写
    if (UNLIKELY(!UbrTrxReadvMetaCheck(trx, curMeta, cap, totalChunkCnt, msgLen, handledChunkCnt, chunkMsgPos,
        handledMsgLenU64))) {
        return 0;
    }

    uint32_t availableDataLen = msgLen - (uint32_t)handledMsgLenU64;    // 本次meta剩余待接收的数据长度
    uint32_t availableChunkCnt = totalChunkCnt - handledChunkCnt;    // 本次meta剩余待接收的块数量
    size_t recvLen = (remainBufLen < availableDataLen) ? remainBufLen : availableDataLen;   // 可以接收的数据长度
    // 限制本次接收不超过 data 区实际剩余数据量，防止越界读
    uint64_t dataQuota = (uint64_t)availableChunkCnt * UBR_MSG_DATA_CHUNK_SIZE - chunkMsgPos;
    if (UNLIKELY((uint64_t)recvLen > dataQuota)) {
        recvLen = (size_t)dataQuota;
    }
    while (iovIndex < iovcnt && recvLen > 0) {
        size_t copyLen = recvLen > (iov[iovIndex].iov_len - iovPos) ? iov[iovIndex].iov_len - iovPos : recvLen;
        UbrTrxCopyReadvChunkData(dataMsg, iov, iovIndex, iovPos, copyLen, ubrRx->readPos, availableChunkCnt, cap,
            chunkMsgPos);
        recvLen -= copyLen;
        *iovPosPtr += copyLen;
        if (*iovPosPtr == iov[iovIndex].iov_len) {
            (*iovIndexPtr)++;
            *iovPosPtr = 0;
        }
        totalCopyLen += copyLen;
        uint32_t chunkCnt = (chunkMsgPos + (uint32_t)copyLen) / UBR_MSG_DATA_CHUNK_SIZE;
        handledChunkCnt += chunkCnt;
        chunkMsgPos = (chunkMsgPos + copyLen) % UBR_MSG_DATA_CHUNK_SIZE;
        UpdateDataQTailMulti(trx, chunkCnt);
    }
    UbrTrxUpdateReadvMeta(trx, ubrRx, curMeta, handledChunkCnt, chunkMsgPos, msgLen);
    return totalCopyLen;
}

ssize_t UbrTrxReadvBlockModeMultiBlock(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    if (UNLIKELY(CheckTrxRecvParam(trx, iov, (uint32_t)iovcnt) != HLC_OK)) {
        return HLC_ERR;
    }
 
    size_t remainBufLen = 0;
    for (int i = 0; i < iovcnt; i++) {
        remainBufLen += iov[i].iov_len;
    }
    ssize_t totalRecvLen = 0;
    bool notEofEncountered = true;
 
    UbrRx *ubrRx = &trx->ubrRx;
    UbrMultiBlockMeta *metaMsg = (UbrMultiBlockMeta *)trx->ubrRx.localMetaQ.addr;
    bool needUpdateEpollEofPos = ubrRx->metaReadPos == ubrRx->epEofPos;
    // 超时截止时间循环内不变, 提前读取避免热自旋每轮重复访存(0表示无超时, 后续仅做寄存器比较)
    uint64_t recvEndNs = ubrRx->recvEndNs;
    int iovIndex = 0;
    size_t iovPos = 0;
    while (notEofEncountered && remainBufLen > 0) {
        if (UNLIKELY(CheckTrxRecvPreCheck(trx) != HLC_OK)) {
            if (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) {
                HLC_LOG_INFO("Read empty but peer has shutdown WR");
                return 0;
            }
            return HLC_ERR;
        }
        UbrMultiBlockMeta *curMeta = &metaMsg[ubrRx->metaReadPos];
        uint8_t flag = __atomic_load_n(&curMeta->flag, __ATOMIC_ACQUIRE);
        if (flag == UBR_MSG_CHUNK_NONE) {
            if (UNLIKELY(recvEndNs != 0 && SockIsTimeoutExpired(recvEndNs) && totalRecvLen == 0)) {
                return HLC_RETRY;
            }
            asm volatile("yield");
            continue;
        }
        if (flag == UBR_MULTI_BLOCK_EOF) {
            notEofEncountered = false;
        }

        size_t copyLen = UbrTrxReadvDataFromMeta(trx, ubrRx, iov, iovcnt, curMeta, remainBufLen, &iovIndex, &iovPos);
        remainBufLen -= copyLen;
        totalRecvLen += (ssize_t)copyLen;
    }
    uint32_t newTail = (ubrRx->metaReadPos == 0) ? (ubrRx->metaCapacity - 1) : ubrRx->metaReadPos - 1;
    ((UbrDataStatusQMsg *)trx->ubrRx.remoteMetaStatusQ.addr)->tail = newTail;
    // 更新EOF位置
    if (needUpdateEpollEofPos) {
        ubrRx->epEofPos = ubrRx->metaReadPos;
    }
    return totalRecvLen;
}
 
ssize_t UbrTrxReadvBlockMode(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    // 1. ubr状态判断
    if (UNLIKELY(CheckTrxRecvParam(trx, iov, (uint32_t)iovcnt) != HLC_OK)) {
        return HLC_ERR;
    }
    uint32_t metaReadPos = trx->ubrRx.metaReadPos;
    UbrMultiBlockMeta *metaMsg = (UbrMultiBlockMeta *)trx->ubrRx.localMetaQ.addr;
    uint8_t flag = UBR_MSG_CHUNK_NONE;
    // 超时截止时间循环内不变, 提前读取避免热自旋每轮重复访存(0表示无超时, 后续仅做寄存器比较)
    uint64_t recvEndNs = trx->ubrRx.recvEndNs;

    while (1) {
        if (UNLIKELY(CheckTrxRecvParam(trx, iov, (uint32_t)iovcnt) != HLC_OK)) {
            if (trx->ubrRx.trxState == UBR_STATE_SHUTDOWN) {
                HLC_LOG_INFO("Recv empty but peer has shutdown WR");
                return 0;
            }
            return HLC_ERR;
        }
        flag = __atomic_load_n(&metaMsg[metaReadPos].flag, __ATOMIC_ACQUIRE);
        if (flag != UBR_MSG_CHUNK_NONE) {
            break;
        }
        if (UNLIKELY(recvEndNs != 0 && SockIsTimeoutExpired(recvEndNs))) {
            return HLC_RETRY;
        }
        asm volatile("yield");
    }

    // 如果最高位是 1（MultiBlock 模式），循环读取多个Meta块
    if (flag & UBR_MSG_TYPE_MULTIBLOCK) {
        return UbrTrxReadvBlockModeMultiBlock(trx, iov, iovcnt);
    } else {
        // 最高位是 0（Inline 模式）
        return UbrTrxReadvBlockModeInline(trx, iov, iovcnt);
    }
}

void UbrTrxRefGet(UbrTrx *trx)
{
    if (LIKELY(trx != NULL)) {
        (void)ATOMIC_ADD(trx->refCnt, 1);
    }
}

bool UbrTrxTryRefGet(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL) || ATOMIC_LOAD(trx->destroying) != 0) {
        return false;
    }
    (void)ATOMIC_ADD(trx->refCnt, 1);
    if (UNLIKELY(ATOMIC_LOAD(trx->destroying) != 0)) {
        (void)ATOMIC_SUB(trx->refCnt, 1);
        return false;
    }
    return true;
}

void UbrTrxRefPut(UbrTrx *trx)
{
    if (LIKELY(trx != NULL)) {
        (void)ATOMIC_SUB(trx->refCnt, 1);
    }
}

void UbrTrxStopTimers(UbrTrx *trx)
{
    if (UNLIKELY(trx == NULL)) {
        return;
    }
    if (trx->timerFd >= 0) {
        DeleteTimerSafe((uint32_t)trx->timerFd);
        trx->timerFd = -1;
    }
    if (trx->hbTimerFd >= 0) {
        DeleteTimerSafe((uint32_t)trx->hbTimerFd);
        trx->hbTimerFd = -1;
    }
}

static RETURN_CODE UbrTrxFreeLocalShm(UbrTrx *trx);
static RETURN_CODE UbrTrxFreeRemoteShm(UbrTrx *trx);

/* 释放本端/对端 shm。调用前必须保证 refCnt 已排空到仅剩销毁流程自身，
 * 且全部定时器已停止，此后不会再有回调访问 trx。
 *
 * 关键约束：对端 shm 只能解除本端映射，绝不能 deallocate。
 * 被动断链分支若用 ShmLocalFree 删除 remote/remoteMeta，会把对端仍在使用
 * 的 shm 从 UBS 资源层删除，对端映射随之失效，对端随后 send/recv 命中已失效地址。
 */
static void UbrTrxFreeResources(UbrTrx *trx)
{
    UbrForkBarrierReadLock();
    /* 两端都走 unmap-only 释放对端映射，避免重复 unmap（6020）与误删对端资源。 */
    (void)UbrTrxFreeRemoteShm(trx);
    if (UNLIKELY(UbrTrxFreeLocalShm(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Trx close, wait for local shm %s free fail.", trx->localShm.name);
    }

    /* 映射已解除：立刻标记关闭并清空全部 12 个数据面指针，任何迟到的 send/recv/回调
     * 都会在非空/状态校验处安全返回，而不是解引用已 unmap 的地址。
     * 放在 fork barrier 内，避免 fork 子进程在本槽位尚未 Release 时扫描到半清理状态。
     * 注意：不要在这里清 shm.addr —— 释放失败时该地址仍有效，且 UbsShmFree 依赖
     * addr 非空才能按名字重试 deallocate；addr 的清理由释放函数自身和
     * ReleaseUbrTrxFromMgrLocked 负责。 */
    trx->ubrTx.trxState = UBR_STATE_CLOSED;
    trx->ubrRx.trxState = UBR_STATE_CLOSED;
    trx->ubrTx.localTxEventQ.addr = NULL;
    trx->ubrTx.localDataStatusQ.addr = NULL;
    trx->ubrTx.localMetaStatusQ.addr = NULL;
    trx->ubrTx.remoteMetaQ.addr = NULL;
    trx->ubrTx.remoteDataQ.addr = NULL;
    trx->ubrTx.remoteRxEventQ.addr = NULL;
    trx->ubrRx.localRxEventQ.addr = NULL;
    trx->ubrRx.localMetaQ.addr = NULL;
    trx->ubrRx.localDataQ.addr = NULL;
    trx->ubrRx.remoteMetaStatusQ.addr = NULL;
    trx->ubrRx.remoteDataStatusQ.addr = NULL;
    trx->ubrRx.remoteTxEventQ.addr = NULL;
    UbrForkBarrierReadUnlock();
}

void *UbrAsynClearCallback(void *args)
{
    UbrTrx *trx = (UbrTrx *)args;
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("Trx close, trx is null.");
        ATOMIC_SUB(g_ubrAsyncClearNum, 1);
        return NULL;
    }

    ATOMIC_STORE(trx->destroying, 1);
    UbrTrxStopTimers(trx);
    while (ATOMIC_LOAD(trx->refCnt) > 1) {
        usleep(1);
    }
    UbrRcuSynchronize();

    PrintfCloseDelay((uint32_t)trx->remoteShm.fd, UBR_CLOSE_LATENCY);
    UbrTrxFreeResources(trx);
    ReleaseLinkInfoFromMgr(trx);
    ATOMIC_STORE(trx->refCnt, 0);
    if (UNLIKELY(ReleaseUbrTrxFromMgr(trx) != HLC_OK)) {
        HLC_LOG_ERROR("Trx close, release shm %s trx failed.", trx->localShm.name);
    }
    ATOMIC_SUB(g_ubrAsyncClearNum, 1);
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
    /* UT 下异步清理直接在调用线程同步执行，不存在需要等待的在途 IO，不做延迟。 */
    ATOMIC_ADD(g_ubrAsyncClearNum, 1);
    UbrAsynClearCallback((void *)trx);
#else
    struct itimerspec timeSpec = {.it_interval = {.tv_sec = 0, .tv_nsec = 0},
                                  .it_value = {.tv_sec = g_hlcConfig->flyingIoTimeOut, .tv_nsec = 0}};

    int timerFd = TimerStart(&timeSpec, UbrAsynClearCallback, (void *)trx, NULL);
    if (UNLIKELY(timerFd == -1)) {
        HLC_LOG_ERROR("Start ubr close timer failed, trx name=%s.", trx->localShm.name);
        return HLC_ERR;
    }
    trx->clearTimerFd = timerFd;
    ATOMIC_ADD(g_ubrAsyncClearNum, 1);
#endif
    return HLC_OK;
}

static RETURN_CODE UbrFallbackAsyncDestroy(UbrTrx *trx)
{
    ATOMIC_ADD(g_ubrAsyncClearNum, 1);
    pthread_t th;
    int ret = pthread_create(&th, NULL, UbrAsynClearCallback, (void *)trx);
    if (ret != 0) {
        ATOMIC_SUB(g_ubrAsyncClearNum, 1);
        HLC_LOG_ERROR("Trx close, create async clear thread failed, ret=%d, name=%s.", ret, trx->localShm.name);
        return HLC_ERR;
    }
    (void)pthread_detach(th);
    return HLC_OK;
}

static RETURN_CODE UbrScheduleAsyncDestroy(UbrTrx *trx, int passiveType)
{
    int notScheduled = 0;
    if (!ATOMIC_COMPARE_EXCHANGE_STRONG(trx->clearScheduled, notScheduled, 1)) {
        HLC_LOG_INFO_LIMIT("Trx %s close, clear already scheduled by another flow.", trx->localShm.name);
        return HLC_OK;
    }
    trx->passiveDiscType = passiveType;
#ifdef UT
    /* UT 下也必须在独立线程销毁：关闭回调本身持有 refCnt，若在调用线程同步执行
     * UbrAsynClearCallback 会等待自己的引用而永久死锁，并导致 g_ubrAsyncClearNum 泄漏。 */
    RETURN_CODE rc = UbrFallbackAsyncDestroy(trx);
#else
    RETURN_CODE rc = UbrAddAsynClearTimer(trx);
#endif
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("Trx close, add %s close clear timer failed, fallback to async thread.", trx->localShm.name);
        rc = UbrFallbackAsyncDestroy(trx);
        if (rc != HLC_OK) {
            ATOMIC_STORE(trx->clearScheduled, 0);
        }
    }
    return rc;
}

static RETURN_CODE ClearTrxResource(UbrTrx *trx, uint64_t startTime, UbrCloseType closeType)
{
    RETURN_CODE rc = UbrClearResourceCheck(trx, startTime, closeType);
    if (rc != HLC_OK) {
        return rc;
    }
    (void)closeType;
    return UbrScheduleAsyncDestroy(trx, 0);
}

/* trx 是否已进入关闭流程，或已归还 trx 池。对端先关时被动清理会把 localShm/localTxEventQ 等
 * 地址置 NULL 并归还槽位，本端随后 close(fd) 必须幂等成功，不能按错误处理。 */
static inline bool UbrTrxIsClosedOrClosing(const UbrTrx *trx)
{
    return trx->localShm.addr == NULL ||
           ATOMIC_LOAD(trx->closeCnt) != MAX_CLOSE_COUNT ||
           ATOMIC_LOAD(trx->closeState) != UBR_CLOSE_FIRST;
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

    /* 四个队列 UbrTrxClose 都会解引用，必须都非空 */
    if (UNLIKELY(trx->ubrTx.localTxEventQ.addr == NULL || trx->ubrRx.remoteTxEventQ.addr == NULL ||
                 trx->ubrTx.remoteRxEventQ.addr == NULL || trx->ubrRx.localRxEventQ.addr == NULL)) {
        HLC_LOG_ERROR("Trx close failed, eventQ addr is NULL, trx local name=%s.", trx->localShm.name);
        return HLC_ERR;
    }

    int expected = MAX_CLOSE_COUNT;
    if (!ATOMIC_COMPARE_EXCHANGE_STRONG(trx->closeCnt, expected, MAX_CLOSE_COUNT - 1)) {
        HLC_LOG_ERROR("Trx close failed, exist other close acquire, trx local name=%s.", trx->localShm.name);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE UbrTrxClose(UbrTrx *trx)
{
    if (UNLIKELY(trx != NULL && UbrTrxIsClosedOrClosing(trx))) {
        HLC_LOG_INFO_LIMIT("Trx %s already closed or closing, skip duplicate close.", trx->localShm.name);
        return HLC_OK;
    }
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
        /* HlcFini 已经在退出进程中，不能再用 disconnectTimeout 等对端握手，否则整机退不出去。 */
        if (UNLIKELY(HlcIsShuttingDown() != 0)) {
            HLC_LOG_INFO("Hlc is shutting down, skip waiting peer close for %s.", trx->localShm.name);
            break;
        }
        HLC_LOG_INFO_LIMIT("Local shm %s wait for the peer to be closed.", trx->localShm.name);
        UbrSetSleepTask(UBR_TASK_CLOSE);
        if (HasTimedOut(startTime, disconnectTimeout) != HLC_OK) {
            HLC_LOG_ERROR("Local shm %s wait for the peer to close the connection failed.", trx->localShm.name);
            trx->ubrRx.trxState = UBR_STATE_CLOSED;
            (void)ClearTrxResource(trx, startTime, UBR_SEND_CLOSE);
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

RETURN_CODE UbrTrxCloseLocal(UbrTrx *trx)
{
    if (UNLIKELY(trx != NULL && UbrTrxIsClosedOrClosing(trx))) {
        HLC_LOG_INFO_LIMIT("Trx %s already closed or closing, skip duplicate close.", trx->localShm.name);
        return HLC_OK;
    }
    if (UNLIKELY(UbrTrxCloseCheck(trx) != HLC_OK)) {
        return HLC_ERR;
    }

    // fork 后父进程对“仅本进程持有”的继承连接做本地清理：不写 CLOSING/CLOSED、
    // 不等待对端回收、不触发关闭握手（区别于 UbrTrxClose）。仅把本进程的 SHM 引用
    // 释放推迟到异步清理回调 UbrAsynClearCallback（约 flyingIoTimeOut 后）统一执行——
    // 届时先 unmap/释放本进程 local/localMeta（对端/子进程仍 attach 时走 6024 容忍回收）、
    // 再释放 trx 槽：槽位在回调内部最后释放，保证延迟回调执行前槽位不被复用；父进程
    // unmap 前子进程 keep-mode 重映射（毫秒级）必然已完成，无竞态。
    uint64_t startTime = GetCurNanoSeconds();
    return ClearTrxResource(trx, startTime, UBR_SEND_CLOSE);
}

/* 仅由抢到进程内决策权的调用者执行，保证并发 close 不会对同一 trx 重复递减共享计数。 */
static bool DecideForkCloseIsLast(UbrTrx *trx)
{
    AtomicInt *cnt = (AtomicInt *)(trx->localShm.addr + UBR_TRX_FORK_REF_OFFSET);
    int cur = ATOMIC_LOAD(*cnt);
    for (;;) {
        if (cur <= 0) {
            /* 计数为 0：未 fork（普通单进程连接）或所有持有者均已 close。既然到达本 close，
             * 即视为最后一个持有者做完整断链；不把计数写负。 */
            return true;
        }
        if (ATOMIC_COMPARE_EXCHANGE_STRONG(*cnt, cur, cur - 1)) {
            if (cur - 1 == 0) {
                HLC_LOG_INFO("Fork-shared trx %s: last holder closed, full teardown.", trx->localShm.name);
                return true;
            }
            HLC_LOG_INFO("Fork-shared trx %s: %d holder(s) remain, local-only close.",
                trx->localShm.name, cur - 1);
            return false;
        }
        /* CAS 冲突（并发 close）：重读最新值重试 */
    }
}

static bool UbrTrxForkCloseIsLastInner(UbrTrx *trx);

bool UbrTrxForkCloseIsLast(UbrTrx *trx)
{
    UbrForkBarrierReadLock();
    bool isLast = UbrTrxForkCloseIsLastInner(trx);
    UbrForkBarrierReadUnlock();
    return isLast;
}

static bool UbrTrxForkCloseIsLastInner(UbrTrx *trx)
{
    /* 本端 shm 未映射或非 TCP/UDP 类型的 trx 不参与 fork 共享引用计数，恒按“最后一个持有者”处理走完整
     * 断链，保持改前语义。UDP 与 TCP 对称参与：UdpClose（udp_mgr.c）复用本决策对共享 UDP 连接做
     * 最后持有者判定，避免“先退出的一代”销毁仍被其它代使用的共享 UDP 连接/监听者。
     *
     * 每进程对每条 trx 只允许决策一次：并发 close/callback 通过 forkCloseState 选出一个决策者，
     * 其余调用者等待并复用结果。这样既避免共享计数被重复递减，也保证决策先于异步 unmap 执行。 */
    if (UNLIKELY(trx == NULL || (trx->type != TCP_TRX && trx->type != UDP_TRX))) {
        return true;
    }

    for (;;) {
        int state = ATOMIC_LOAD(trx->forkCloseState);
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
        if (trx->localShm.addr == NULL) {
            return true;
        }
        int expected = UBR_FORK_CLOSE_UNDECIDED;
        if (!ATOMIC_COMPARE_EXCHANGE_STRONG(trx->forkCloseState, expected, UBR_FORK_CLOSE_DECIDING)) {
            continue; // 其它调用者已抢到决策权，重读结果
        }
        /* DECIDING 到终态之间禁止线程取消：该区间只做无阻塞的原子计数决策，禁止取消可
         * 保证赢得决策权的线程不会在发布结果前被 pthread_cancel 打断，避免其它 close
         * 调用者永久自旋在 DECIDING；此处也不得新增任何阻塞/取消点操作。 */
        int oldCancelState = PTHREAD_CANCEL_ENABLE;
        (void)pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &oldCancelState);
        bool isLast = DecideForkCloseIsLast(trx);
        ATOMIC_STORE(trx->forkCloseState, isLast ? UBR_FORK_CLOSE_LAST : UBR_FORK_CLOSE_NOT_LAST);
        (void)pthread_setcancelstate(oldCancelState, NULL);
        return isLast;
    }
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
    struct itimerspec timeSpec = {.it_interval = {.tv_sec = 0, .tv_nsec = eventQTimerInterval},
                                  .it_value = {.tv_sec = 0, .tv_nsec = 1}};
    int timerFd = TimerStart(&timeSpec, UbrTrxCloseCallback, (void *)trx, NULL);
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

static void CopyTrxRemoteShmName(const UbrTrx *trx, char *remoteShmName, size_t remoteShmNameLen)
{
    if (UNLIKELY(remoteShmName == NULL || remoteShmNameLen == 0)) {
        HLC_LOG_ERROR("Trx close callback copy remote shm name failed, invalid buffer.");
        return;
    }
    if (strncpy_s(remoteShmName, remoteShmNameLen,
        trx->remoteShm.name, remoteShmNameLen - 1) != 0) {
        HLC_LOG_ERROR("Trx close callback copy remote shm name failed, name=%s.", trx->localShm.name);
        remoteShmName[0] = '\0';
    }
}

/* 关闭回调的最后持有者清理：抢占关闭计数、置 stop-send 标志、通知对端 CLOSED 并释放 trx 资源。 */
static void HandleCloseCallbackCleanup(UbrTrx *trx, UbrEventQMsg *localTxEventQ)
{
    do {
        int expected = ATOMIC_LOAD(trx->closeCnt);
        while (expected > 0 &&
            !ATOMIC_COMPARE_EXCHANGE_STRONG(trx->closeCnt, expected, expected - 1)) { // 基于最新值重试
        }
        if (expected == 0) {
            HLC_LOG_ERROR_LIMIT("Trx close callback failed, exist other closing call, name=%s", trx->localShm.name);
            break;
        }
        uint64_t startTime = GetCurNanoSeconds();

        if (localTxEventQ->flag == UBR_STATE_CONNECTED || ATOMIC_LOAD(trx->closeCnt) == 1) {
            localTxEventQ->flag = UBR_STATE_CLOSED; // 本端要关闭了，停止send，但是可以继续接收
            trx->ubrTx.trxState = UBR_STATE_CLOSED;
        }
        UbrEventQMsg *remoteRxEventQ = (UbrEventQMsg *)trx->ubrTx.remoteRxEventQ.addr;
        if (remoteRxEventQ == NULL) {
            HLC_LOG_ERROR("Trx close callback failed, %s remoteRxEventQ is NULL.", trx->localShm.name);
            break;
        }
        remoteRxEventQ->flag = UBR_STATE_CLOSED; // 告诉对端，本端不发了
        if (UNLIKELY(ClearTrxResource(trx, startTime, UBR_CALL_BACK_CLOSE) != HLC_OK)) {
            HLC_LOG_ERROR("Trx close callback failed, %s clear trx resource failed.", trx->localShm.name);
            ATOMIC_ADD(trx->closeCnt, 1);   // 恢复，允许下次回调重试
            break;
        }
    } while (0);
}

/* 关闭完成后的 after 钩子：按 trx 类型通知 socket 层做对端回收。 */
static void NotifyAfterClose(UbrTrxType trxType, Socket *callbackArgs, const char *remoteShmName, int sockFd,
    UbrTrx *trx)
{
    if (trxType == TCP_TRX && g_afterSocketClose != NULL) {
        g_afterSocketClose(callbackArgs);
    }
    if (trxType == UDP_TRX && g_afterUdpClose != NULL) {
        g_afterUdpClose(remoteShmName, callbackArgs, sockFd, trx);
    }
}

void *UbrTrxCloseCallback(void *args)
{
    UbrTrx *trx = (UbrTrx *)args;
    if (UNLIKELY(!UbrTrxTryRefGet(trx))) {
        return NULL;
    }
    if (UNLIKELY(UbrTrxCallbackCheck(trx) != HLC_OK)) {
        UbrTrxRefPut(trx);
        return NULL;
    }

    UbrEventQMsg *localRxEventQ = (UbrEventQMsg *)trx->ubrRx.localRxEventQ.addr;
    UbrEventQMsg *localTxEventQ = (UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr;
    /* 半关闭（SHUT_WR）透传：对端经 UbrTrxShutdown 把本端接收事件队列 flag 置为 SHUTDOWN
     * （对端不再发送、但仍接收）。此处把本端接收方向状态置为 SHUTDOWN，recv/TcpRecv 依据
     * ubrRx.trxState==SHUTDOWN 立即以 EOF（返回 0）返回，从而对端能感知半关闭并正常收尾
     * （server 侧 recv 返回 0 → close → 完整 CLOSED 握手），弥补平台半关闭信号不透传的缺口。
     * 注意只改接收方向，不回写 CLOSED、不触发完整断链：对端仅关写、本端仍可继续发送。 */
    if (localRxEventQ->flag == UBR_STATE_SHUTDOWN && trx->ubrRx.trxState != UBR_STATE_SHUTDOWN) {
        trx->ubrRx.trxState = UBR_STATE_SHUTDOWN;
    }

    if (localRxEventQ->flag != UBR_STATE_CLOSED || localTxEventQ->flag == UBR_STATE_CLOSED) {
        UbrTrxRefPut(trx);
        return NULL;
    }
    trx->ubrRx.trxState = UBR_STATE_CLOSED;
    /* 与 UdpAsyncClearCallback 的释放竞态: 断链回调持有 socket 引用, 退出时释放;
     * 若释放方已退出, 由最后一个引用者(本回调)执行 free */
    UdpSocket *udpSocket = NULL;
    if (trx->type == UDP_TRX) {
        udpSocket = GET_UDP_SOCKET((Socket *)trx->callbackArgs);
        ATOMIC_ADD(udpSocket->trxAsyncClearCnt, 1);
    }
    /* fork 共享连接：仅最后持有者做完整断链（写共享 flag、ClearTrxResource 释放 shm、after 钩子）；
     * 其余持有者只做本进程回收（本地状态置 CLOSED + UDP 从本进程 trxTable/rdlist 摘除），防止
     * “先退出的代” teardown 掉其它代仍持有的共享连接（此前表现为 parent 端 recvfrom 硬失败与
     * 6015/6020 竞态清理错误）。计数语义见 UbrTrxForkBumpLiveTcpTrxs：0=非 fork，恒返回 true，
     * 本分支不生效，保持原行为。 */
    if (UNLIKELY(!UbrTrxForkCloseIsLast(trx))) {
        trx->ubrTx.trxState = UBR_STATE_CLOSED;
        if (trx->type == UDP_TRX && g_afterUdpClose != NULL) {
            (void)g_afterUdpClose(trx->remoteShm.name, trx->callbackArgs, (int)trx->localShm.fd, trx);
        }
        HLC_LOG_INFO("Fork-shared trx %s: peer closed, sibling holder(s) remain, local-only notify.",
            trx->localShm.name);
        if (trx->type == UDP_TRX) {
            UdpTryFreeSocket(udpSocket);
        }
        UbrTrxRefPut(trx);
        return NULL;
    }

    if (trx->type == TCP_TRX && g_beforeSocketClose != NULL) {
        g_beforeSocketClose(trx->callbackArgs);
    }
    UbrTrxType trxType = trx->type;
    Socket *callbackArgs = (Socket *)trx->callbackArgs;
    char remoteShmName[SHM_MAX_NAME_BUFF_LEN];
    CopyTrxRemoteShmName(trx, remoteShmName, sizeof(remoteShmName));
    /* ClearTrxResource 会把 trx 归还对象池并可能被其它连接复用，需提前保存所属 socket fd */
    int sockFd = (int)trx->localShm.fd;

    /* UDP 先摘除 socket 的 trxTable/rdlist 并推进版本号，再走释放流程，避免 poll 线程从旧 rdlist
     * 取到该 trx 后在其 local shm 已被 munmap 的情况下访问，触发 IsUbrTrxReadable 的 SIGSEGV。 */
    if (trxType == UDP_TRX && g_afterUdpClose != NULL) {
        (void)g_afterUdpClose(remoteShmName, callbackArgs, sockFd, trx);
    }
    HandleCloseCallbackCleanup(trx, localTxEventQ);
    if (trxType == TCP_TRX) {
        NotifyAfterClose(trxType, callbackArgs, remoteShmName, sockFd, trx);
    }
    if (trxType == UDP_TRX) {
        // 释放本回调持有的引用; 若释放方已退出, 由本回调(最后一个引用者)执行 free
        UdpTryFreeSocket(udpSocket);
    }
    UbrTrxRefPut(trx);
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

    struct itimerspec timeSpec = {.it_interval = {.tv_sec = g_hlcConfig->hbTimerIntervalSec, .tv_nsec = 0},
                                  .it_value = {.tv_sec = 0, .tv_nsec = 1}};
    int timerFd = TimerStart(&timeSpec, UbrTrxHBCallback, (void *)trx, NULL);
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
        trx->hbTimerFd = -1;
        return HLC_ERR;
    }

    int hbFd = open(hbFilePath, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
    if (UNLIKELY(hbFd < 0)) {
        HLC_LOG_ERROR("Failed to open file %s, errno=%d.", hbFilePath, errno);
        DeleteTimerSafe((uint32_t)trx->hbTimerFd);
        trx->hbTimerFd = -1;
        return HLC_ERR;
    }
    (void)close(hbFd);
    HLC_LOG_INFO("HLC create heartbeat timer, timerFd=%d, shmName=%s", timerFd, trx->localShm.name);
    return HLC_OK;
}

static void UbrCleanupTrxResources(UbrTrx *trx, int fd, PASSIVE_DISC_TYPE type)
{
    RETURN_CODE rc = UbrScheduleAsyncDestroy(trx, (type == UBR_HEARTBEAT) ? 1 : 2);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Passive clear trx failed to schedule async destroy, type=%d, fd=%d.", type, fd);
    }
}

RETURN_CODE UbrPassiveClearTrx(UbrTrx *trx, int fd, PASSIVE_DISC_TYPE type)
{
    if (UNLIKELY(trx != NULL && UbrTrxIsClosedOrClosing(trx))) {
        HLC_LOG_INFO_LIMIT("Trx %s already closed or closing, skip duplicate passive clear.", trx->localShm.name);
        return HLC_OK;
    }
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
    /* fork 共享连接：非最后持有者仅置位本进程状态 + UDP 从本进程 trxTable/rdlist 摘除，不释放
     * shm、不触发 after 钩子（与 UbrTrxCloseCallback 同类判定）；最后持有者才做完整清理。 */
    trx->ubrTx.trxState = UBR_STATE_CLOSED;  // 本端要关闭了，停止send
    trx->ubrRx.trxState = UBR_STATE_CLOSED;  // 本端要关闭了，停止recv
    if (UNLIKELY(!UbrTrxForkCloseIsLast(trx))) {
        if (trxType == UDP_TRX && g_afterUdpClose != NULL) {
            (void)g_afterUdpClose(remoteShmName, sock, fd, trx);
        }
        HLC_LOG_INFO("Fork-shared trx %s: passive clear, sibling holder(s) remain, local-only.",
            trx->localShm.name);
        return HLC_OK;
    }

    if (trxType == TCP_TRX && g_beforeSocketClose != NULL) {
        g_beforeSocketClose(sock);
    }
    /* UDP 先摘除 socket 的 trxTable/rdlist 并推进版本号，再释放 trx 资源；否则 poll 线程可能仍从旧
     * rdlist 取到该 trx，在其 local shm 已被 munmap 后访问，触发 IsUbrTrxReadable 的 SIGSEGV。 */
    if (trxType == UDP_TRX && g_afterUdpClose != NULL) {
        g_afterUdpClose(remoteShmName, sock, fd, trx);
    }
    UbrCleanupTrxResources(trx, fd, type);

    if (trxType == TCP_TRX && g_afterSocketClose != NULL) {
        g_afterSocketClose(sock);
    }
    return HLC_OK;
}

void *UbrTrxHBCallback(void *args)
{
    UbrTrx *trx = (UbrTrx *)args;
    if (UNLIKELY(!UbrTrxTryRefGet(trx))) {
        return NULL;
    }
    if (UNLIKELY(UbrTrxCallbackCheck(trx) != HLC_OK)) {
        UbrTrxRefPut(trx);
        return NULL;
    }

    UbrDataStatusQMsg *localDataStatus = (UbrDataStatusQMsg *)trx->ubrTx.localDataStatusQ.addr;
    UbrDataStatusQMsg *remoteDataStatus = (UbrDataStatusQMsg *)trx->ubrRx.remoteDataStatusQ.addr;
    if (UNLIKELY(localDataStatus == NULL || remoteDataStatus == NULL)) {
        HLC_LOG_ERROR("Heartbeat error, datastatus is NULL.");
        UbrTrxRefPut(trx);
        return NULL;
    }

    if (trx->ubrTx.trxState != UBR_STATE_CONNECTED || trx->ubrRx.trxState != UBR_STATE_CONNECTED) {
        HLC_LOG_INFO_LIMIT("Heartbeat cannot be started, wait connected state.");
        UbrTrxRefPut(trx);
        return NULL;
    }

    /* 告知对端本端存活：heartBeat 为递增序号。写端仅维护进程私有的 hbSeq 并盲写对端（只写不读远端），
     * 避免对 OBMM 设备内存做远端读/读-加-写；也避免 __atomic_add_fetch 在 AArch64 上经 ldaxr/stxr 对设备
     * 内存 RMW 无限重试旋转导致心跳线程卡死（实测）。判活只按“值变化”：完整 fork 下父子共享同一连接可并发
     * 写同一字段，各进程的 hbSeq 单调递增、即便相互覆盖也总有变化，对端不会误判失活。对端以各自私有的
     * hbLastSeen 只读比较、不再读-清，避免多进程争抢单一消费标志导致误判失活断链。 */
    trx->ubrTx.hbSeq++;
    remoteDataStatus->heartBeat = trx->ubrTx.hbSeq;
    int fd = (int)trx->localShm.fd;
    char *hbFilePath = GetTimerFdCtxStatFilePath(trx->hbTimerFd);
    uint8_t localHbSeq = localDataStatus->heartBeat;
    PrintHeartbeatInfo(hbFilePath, "Hlc heartbeat, send heartbeat seq over. "
        "localHbSeq=%u, fd=%d, hbTimerFd=%d, shmName=%s", localHbSeq, fd, trx->hbTimerFd, trx->localShm.name);
    if (localHbSeq != trx->ubrTx.hbLastSeen) {  // 感知对端存活：序号变化即活
        trx->ubrTx.hbLastSeen = localHbSeq;     // 记录最新序号
        trx->ubrTx.hbRetryCnt = 0;              // 重置本端重试次数
        UbrTrxRefPut(trx);
        return NULL;
    }

    ++trx->ubrTx.hbRetryCnt;
    if (trx->ubrTx.hbRetryCnt <= g_hlcConfig->hbRetryCnt) {
        UbrTrxRefPut(trx);
        return NULL;
    }

    HLC_LOG_INFO("Hlc heartbeat, start to clear trx resource. fd=%d, hbTimerFd=%d, shmName=%s",
        fd, trx->hbTimerFd, trx->localShm.name);
    (void)UbrPassiveClearTrx(trx, fd, UBR_HEARTBEAT);
    UbrTrxRefPut(trx);
    HLC_LOG_INFO("Hlc heartbeat clear trx resource finish. fd=%d.", fd);
    return NULL;
}

static bool UpdateEpEofPos(UbrTrx *trx, void *metaMsg, uint8_t flag, uint32_t *epEofPos)
{
    if (flag & UBR_MSG_TYPE_MULTIBLOCK) {
        UbrMultiBlockMeta *dataMsg = (UbrMultiBlockMeta *)metaMsg;
        uint32_t metaBlockCnt = *((uint32_t *)(&dataMsg[*epEofPos].metaBlockCnt));
        if (metaBlockCnt == 0) {
            return false;
        }
        *epEofPos += metaBlockCnt;
        if (*epEofPos >= trx->ubrRx.metaCapacity) {
            *epEofPos -= trx->ubrRx.metaCapacity;
        }
    } else {
        UbrMsgFormat *dataMsg = (UbrMsgFormat *)metaMsg;
        uint32_t chunkNum = *((uint32_t *)(&dataMsg[*epEofPos].header[UBR_MSG_CHUNK_NUM_INDEX]));
        if (chunkNum == 0) {
            return false;
        }
        // 对端共享内存数据不可信，chunkNum 过大时单次减法无法保证 epEofPos 落在合法范围内，直接截断本次扫描
        if (UNLIKELY(chunkNum >= trx->ubrRx.metaCapacity)) {
            HLC_LOG_ERROR("Invalid inline chunkNum=%u which exceeds metaCapacity=%u.", chunkNum,
                trx->ubrRx.metaCapacity);
            return false;
        }
        // 使用 uint64_t 中间运算，避免 *epEofPos + chunkNum 在 uint32 下回绕
        uint32_t oldEofPos = *epEofPos;
        *epEofPos = (uint32_t)(((uint64_t)*epEofPos + chunkNum) % trx->ubrRx.metaCapacity);
        // 兜底校验：边界漏判时也保证游标必推进，避免无限循环
        if (UNLIKELY(*epEofPos == oldEofPos)) {
            HLC_LOG_ERROR("UpdateEpEofPos cursor not advancing, chunkNum=%u.", chunkNum);
            return false;
        }
    }
    return true;
}

RETURN_CODE IsUbrTrxReadable(UbrTrx *trx, uint32_t epEvent)
{
    if (UNLIKELY(trx == NULL)) {
        HLC_LOG_ERROR("The trx to be checked is NULL.");
        return HLC_ERR;
    }
    if (UNLIKELY(trx->localMetaShm.addr == NULL || trx->ubrRx.localMetaQ.addr == NULL)) {
        HLC_LOG_ERROR("The trx localMetaShm to be checked is NULL.");
        return HLC_ERR;
    }

    UbrMultiBlockMeta *metaMsg = (UbrMultiBlockMeta *)trx->ubrRx.localMetaQ.addr;
    // ET模式
    if (epEvent & EPOLLET) {
        uint32_t epEofPos = trx->ubrRx.epEofPos;
        bool readable = false;
        uint8_t flag = UBR_MSG_CHUNK_NONE;
        while ((flag = __atomic_load_n(&metaMsg[epEofPos].flag, __ATOMIC_ACQUIRE)) != UBR_MSG_CHUNK_NONE) {
            if (!UpdateEpEofPos(trx, metaMsg, flag, &epEofPos)) {
                break;
            }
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
    uint32_t metaReadPos = trx->ubrRx.metaReadPos;
    uint8_t flag = __atomic_load_n(&metaMsg[metaReadPos].flag, __ATOMIC_ACQUIRE);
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
    if (UNLIKELY((UbrDataStatusQMsg *)trx->ubrTx.localMetaStatusQ.addr == NULL)) {
        HLC_LOG_ERROR("The trx localMetaStatusQ addr is NULL.");
        return HLC_ERR;
    }
    UbrDataStatusQMsg *dataStatusMsg = (UbrDataStatusQMsg *)trx->ubrTx.localMetaStatusQ.addr;
    uint32_t cap = trx->ubrTx.metaCapacity;
    uint32_t tail = dataStatusMsg->tail;
    uint32_t remainChunkNum = (trx->ubrTx.metaWritePos > tail) ? (tail + cap - trx->ubrTx.metaWritePos) :
        (tail - trx->ubrTx.metaWritePos);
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
    if (taskType < 0 || taskType >= UBR_TASK_STEP_NUM || timeout < 0) {
        HLC_LOG_ERROR("Set timeout failed, invalid task type.");
        return HLC_ERR;
    }

    g_sleepTime[taskType] = (uint32_t)timeout;
    HLC_LOG_INFO("Set timeout success, taskType=%d, timeout=%d.", taskType, timeout);
    return HLC_OK;
}

static RETURN_CODE UbrTrxFreeSingleLocalShm(SHM *shm, RETURN_CODE *firstErr)
{
    /* 重试删除时 shm 已解映射，二次 unmap 会失败，属于预期情况：只记录日志，继续用
     * 名字重试 deallocate，避免重试流程被 unmap 错误提前打断。 */
    RETURN_CODE rc = ShmMunmap(shm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_INFO("Trx close, local unmap %s shm fail, rc=%d, retry free by name.", shm->name, rc);
    }

    rc = ShmFree(shm);
    if (UNLIKELY(rc != HLC_OK)) {
        if (UNLIKELY(rc != SHM_ERR_RESOURCE_ATTACHED && rc != SHM_ERR_NOT_FOUND)) {
            HLC_LOG_ERROR("Wait for %s local shm free fail, rc=%d", shm->name, rc);
            if (*firstErr == HLC_OK) {
                *firstErr = rc;
            }
        } else {
            HLC_LOG_INFO("Wait for %s local free shm, rc=%d.", shm->name, rc);
        }
    }
    return rc;
}

static RETURN_CODE UbrTrxFreeLocalShm(UbrTrx *trx)
{
    RETURN_CODE firstErr = HLC_OK;
    bool resourceAttached = false;

    RETURN_CODE     rc = UbrTrxFreeSingleLocalShm(&trx->localShm, &firstErr);
    resourceAttached = resourceAttached || (rc == SHM_ERR_RESOURCE_ATTACHED);

    /* 先摘除缓存的 meta 队列地址再解除映射，避免 poll 路径用悬空地址访问已 munmap 的共享内存 */
    trx->ubrRx.localMetaQ.addr = NULL;
    rc = UbrTrxFreeSingleLocalShm(&trx->localMetaShm, &firstErr);
    resourceAttached = resourceAttached || (rc == SHM_ERR_RESOURCE_ATTACHED);

    if (firstErr != HLC_OK) {
        return firstErr;
    }
    return resourceAttached ? SHM_ERR_RESOURCE_ATTACHED : HLC_OK;
}

static RETURN_CODE UbrTrxFreeSingleRemoteShm(SHM *shm, RETURN_CODE *firstErr)
{
    size_t nameLen = strlen(shm->name);
    if (UNLIKELY(nameLen == 0 || nameLen > SHM_MAX_NAME_LEN || shm->len == 0)) {
        return HLC_OK;
    }

    // remote shm 通常属于对端：生产只需 unmap。但单进程 UT 中客户端与服务端共享同一
    // /dev/shm 命名空间，对端 trx 可能被丢弃，故这里同时 unmap + free（删除名字）：
    // 释放本端映射避免 tmpfs 耗尽（memset_s SIGBUS），并删除残留名字避免后续 "shm exists"。
    RETURN_CODE rc = HLC_OK;

    /* addr 非空才 unmap；失败只记录日志，不提前返回 */
    if (shm->addr != NULL) {
        rc = ShmMunmap(shm);
        if (UNLIKELY(rc != HLC_OK)) {
            HLC_LOG_INFO("Trx close, remote unmap %s shm fail, rc=%d.", shm->name, rc);
        }
    }

    /* 不管 unmap 成功与否都 free 删除残留名字，失败只记录日志 */
    rc = ShmFree(shm);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_INFO("Trx close, remote free %s shm fail, rc=%d.", shm->name, rc);
    }
    shm->addr = NULL;
    (void)firstErr;
    return HLC_OK;
}

static RETURN_CODE UbrTrxFreeRemoteShm(UbrTrx *trx)
{
    RETURN_CODE firstErr = HLC_OK;

    (void)UbrTrxFreeSingleRemoteShm(&trx->remoteShm, &firstErr);
    (void)UbrTrxFreeSingleRemoteShm(&trx->remoteMetaShm, &firstErr);

    return firstErr;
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

    /* 断链时本端 shm 可能仍被对端映射（SHM_ERR_RESOURCE_ATTACHED），
     * 在 disconnectTimeout 内每秒重试删除本端命名 shm；本端删除成功后再释放对端 shm。 */
    RETURN_CODE rc = HLC_OK;
    uint32_t retryCnt = 0;
    /* 退出进程时不再按 disconnectTimeout 长重试，避免 HlcFini 被拖住。 */
    uint32_t maxRetryCnt = (HlcIsShuttingDown() != 0) ? 1 : g_hlcConfig->disconnectTimeout;
    while (retryCnt < maxRetryCnt + 1) {
        rc = UbrTrxFreeLocalShm(trx);
        if (UNLIKELY(rc != HLC_OK)) {
            HLC_LOG_ERROR("Ubr free local shm failed, shmName=%s, fd=%d, ret=%d.",
                trx->localShm.name, trx->localShm.fd, rc);
            if (rc != SHM_ERR_RESOURCE_ATTACHED) {
                return rc;
            }
            sleep(1);
            retryCnt++;
            continue;
        }

        rc = UbrTrxFreeRemoteShm(trx);
        if (UNLIKELY(rc != HLC_OK)) {
            HLC_LOG_ERROR("Ubr free remote shm failed, shmName=%s, fd=%d, ret=%d.",
                trx->remoteShm.name, trx->localShm.fd, rc);
            return rc;
        }
        return HLC_OK;
    }
    return HLC_ERR_TIMEOUT;
}

static void PreWriteAddr(uint8_t *addr, size_t len)
{
    if (addr == NULL) {
        return;
    }

    size_t i = 0;
    while (i < len) {
        if (i + sizeof(uint64_t) <= len) {
            *(uint64_t *)(addr + i) = (uint64_t)0;
            i += sizeof(uint64_t);
        } else if (i + sizeof(uint32_t) < len) {
            *(uint32_t *)(addr + i) = (uint32_t)0;
            i += sizeof(uint32_t);
        } else if (i + sizeof(uint16_t) < len) {
            *(uint16_t *)(addr + i) = (uint16_t)0;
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

