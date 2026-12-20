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
#include <pthread.h>
#include <errno.h>
#include "securec.h"
#include "common.h"
#include "log.h"
#include "hlc_config.h"
#include "thread_lock.h"
#include "ubr_trx.h"
#include "ubr_mgr.h"

UbrMgr g_ubrMgr;
UbrLinkInfoMgr g_linkInfoMgr;
uint64_t g_ubrTrxNum = 0;
uint64_t g_ubrListenerNum = 0;

pthread_mutex_t g_ubrTrxMgrMtx = PTHREAD_MUTEX_INITIALIZER;
/* fork 屏障：写锁只在 hlc_fork 的“提升计数-扫描-realFork”窗口持有；读锁覆盖所有会
 * 修改 trx/listener 槽位状态或 map/unmap 其 shm 地址的路径。 */
static pthread_rwlock_t g_ubrForkBarrier = PTHREAD_RWLOCK_INITIALIZER;

void UbrForkBarrierReadLock(void)
{
    (void)pthread_rwlock_rdlock(&g_ubrForkBarrier);
}

void UbrForkBarrierReadUnlock(void)
{
    (void)pthread_rwlock_unlock(&g_ubrForkBarrier);
}

void UbrForkBarrierWriteLock(void)
{
    (void)pthread_rwlock_wrlock(&g_ubrForkBarrier);
}

void UbrForkBarrierWriteUnlock(void)
{
    (void)pthread_rwlock_unlock(&g_ubrForkBarrier);
}
static RETURN_CODE AcquireUbrTrxFromMgrLocked(UbrTrx **trx);
static RETURN_CODE ReleaseUbrTrxFromMgrLocked(UbrTrx *trx);
static RETURN_CODE AcquireUbrListenerFromMgrLocked(UbrListener **listener);
static RETURN_CODE ReleaseUbrListenerFromMgrLocked(UbrListener *listener);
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

/* 子进程继承的写锁无法通过 unlock 可靠释放：fork 后线程 tid 已变化，unlock 可能返回成功
 * 但写锁状态并未真正恢复。这里直接重新初始化 barrier，且必须在任何提前 return 之前执行。 */
static void UbrForkBarrierResetAfterFork(void)
{
    (void)pthread_rwlock_destroy(&g_ubrForkBarrier);
    (void)pthread_rwlock_init(&g_ubrForkBarrier, NULL);
}

void UbrMgrResetLockAfterFork(void)
{
    UbrForkBarrierResetAfterFork();
    /* 子进程只剩 fork 线程；父进程 fork 瞬间可能仍有读者持读计数，必须清零否则回收永久等待。 */
    UbrRcuResetAfterFork();
    (void)pthread_mutex_init(&g_ubrTrxMgrMtx, NULL);
    (void)pthread_mutex_init(&g_ubrListenerMgrMtx, NULL);
    (void)pthread_mutex_init(&g_linkInfoMgrMtx, NULL);
    if (g_ubrMgr.listenerMgr == NULL) {
        return;
    }
    /* 子进程只剩 fork 线程：父进程其它线程若在 fork 瞬间持有某个 listenerLock，
     * 该锁在子进程中将永远无人释放。这里逐个重新初始化，避免后续 accept/destroy
     * 永久阻塞；子进程单线程，不存在并发持有者。 */
    for (uint32_t i = 0; i < g_ubrMgr.listenerCap; i++) {
        UbrListener *listener = &g_ubrMgr.listenerMgr[i];
        if (listener->isListenerLockInited == 1) {
            (void)pthread_mutex_init(&listener->listenerLock, NULL);
        }
    }
}

RETURN_CODE AcquireUbrTrxFromMgr(UbrTrx **trx)
{
    UbrForkBarrierReadLock();
    RETURN_CODE rc = AcquireUbrTrxFromMgrLocked(trx);
    UbrForkBarrierReadUnlock();
    return rc;
}

static RETURN_CODE AcquireUbrTrxFromMgrLocked(UbrTrx **trx)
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
            (*trx)->timerFd = -1;
            (*trx)->hbTimerFd = -1;
            (*trx)->clearTimerFd = -1;
            (*trx)->refCnt = 1;   // 管理器持有的生命周期引用
            (*trx)->destroying = 0;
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
    UbrForkBarrierReadLock();
    RETURN_CODE rc = ReleaseUbrTrxFromMgrLocked(trx);
    UbrForkBarrierReadUnlock();
    return rc;
}

static RETURN_CODE ReleaseUbrTrxFromMgrLocked(UbrTrx *trx)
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

/*
 * 判断单个trx在fork时刻是否为"活动继承连接"：已建链(USED)、本端shm已映射(localShm.addr!=NULL)、
 * 未进入任何关闭流程(closeCnt仍为MAX_CLOSE_COUNT、closeState仍为UBR_CLOSE_FIRST)。
 * 已close等待异步清理的trx在 UbrTrxCloseCheck 中已把 closeCnt CAS 减为 MAX-1，故被排除。
 */
static bool UbrIsLiveInheritedTrx(const UbrTrx *trx)
{
    if (trx == NULL || trx->localShm.addr == NULL) {
        return false;
    }
    if (ATOMIC_LOAD(trx->closeCnt) != MAX_CLOSE_COUNT || ATOMIC_LOAD(trx->closeState) != UBR_CLOSE_FIRST) {
        return false;
    }
    return true;
}

bool UbrHasLiveInheritedConnection(void)
{
    if (g_ubrMgr.trxMgr != NULL && g_ubrMgr.trxMgrUnitStatus != NULL) {
        for (uint32_t i = 0; i < g_ubrMgr.trxCap; i++) {
            if (g_ubrMgr.trxMgrUnitStatus[i] == UBR_MGR_UNIT_USED && UbrIsLiveInheritedTrx(&g_ubrMgr.trxMgr[i])) {
                return true;
            }
        }
    }
    if (g_ubrMgr.listenerMgr != NULL && g_ubrMgr.listenerMgrUnitStatus != NULL) {
        for (uint32_t i = 0; i < g_ubrMgr.listenerCap; i++) {
            if (g_ubrMgr.listenerMgrUnitStatus[i] == UBR_MGR_UNIT_USED &&
                g_ubrMgr.listenerMgr[i].listenerShm.addr != NULL) {
                return true;
            }
        }
    }
    return false;
}

/* 追加一个不重复的SHM到动态数组（按name去重，name/len/addr均非空才加入），已存在则跳过；
 * 数组按需扩容，无数量上限；扩容或拷贝失败仅告警并跳过该shm。 */
static void UbrAppendUniqueInheritedShm(SHM **shms, uint32_t *shmNum, uint32_t *cap, const SHM *shm)
{
    if (shm == NULL || shm->name[0] == '\0' || shm->len == 0 || shm->addr == NULL) {
        return;
    }
    for (uint32_t i = 0; i < *shmNum; i++) {
        if (strncmp((*shms)[i].name, shm->name, SHM_MAX_NAME_LEN) == 0) {
            return;
        }
    }
    if (*shmNum >= *cap) {
        uint32_t newCap = (*cap == 0) ? 8 : (*cap * 2);
        SHM *tmp = (SHM *)calloc(newCap, sizeof(SHM));
        if (tmp == NULL) {
            HLC_LOG_ERROR("Collect inherited shm alloc failed, cap=%u.", *cap);
            return;
        }
        if (*shms != NULL && *shmNum != 0 &&
            memcpy_s(tmp, newCap * sizeof(SHM), *shms, *shmNum * sizeof(SHM)) != EOK) {
            HLC_LOG_ERROR("Collect inherited shm copy failed, num=%u.", *shmNum);
            free(tmp);
            return;
        }
        FREE_PTR(*shms);
        *shms = tmp;
        *cap = newCap;
    }
    (*shms)[*shmNum] = *shm;
    ++(*shmNum);
}

uint32_t UbrCollectLocalInheritedShm(SHM **shms)
{
    if (shms == NULL) {
        return 0;
    }
    *shms = NULL;
    uint32_t shmNum = 0;
    uint32_t cap = 0;
    if (g_ubrMgr.trxMgr != NULL && g_ubrMgr.trxMgrUnitStatus != NULL) {
        for (uint32_t i = 0; i < g_ubrMgr.trxCap; i++) {
            if (g_ubrMgr.trxMgrUnitStatus[i] != UBR_MGR_UNIT_USED) {
                continue;
            }
            UbrTrx *trx = &g_ubrMgr.trxMgr[i];
            if (!UbrIsLiveInheritedTrx(trx)) {
                continue;
            }
            /* 本端创建的 localShm/localMetaShm，以及对端创建但本端借入映射的 remoteShm/remoteMetaShm
             * （server侧为对端_C/_C_META，client侧为对端_S/_S_META）都被 fork_child 卸载，需一并重映射：
             * 子进程 recv/send 的数据面指针（ubrRx.remoteTxEventQ/ubrTx.remoteDataQ 等）以这些地址为基。 */
            UbrAppendUniqueInheritedShm(shms, &shmNum, &cap, &trx->localShm);
            UbrAppendUniqueInheritedShm(shms, &shmNum, &cap, &trx->localMetaShm);
            UbrAppendUniqueInheritedShm(shms, &shmNum, &cap, &trx->remoteShm);
            UbrAppendUniqueInheritedShm(shms, &shmNum, &cap, &trx->remoteMetaShm);
        }
    }
    if (g_ubrMgr.listenerMgr != NULL && g_ubrMgr.listenerMgrUnitStatus != NULL) {
        for (uint32_t i = 0; i < g_ubrMgr.listenerCap; i++) {
            if (g_ubrMgr.listenerMgrUnitStatus[i] == UBR_MGR_UNIT_USED) {
                UbrAppendUniqueInheritedShm(shms, &shmNum, &cap, &g_ubrMgr.listenerMgr[i].listenerShm);
            }
        }
    }
    return shmNum;
}

/* 在重映射结果数组 shms 中按 name 查找槽位；命中则通过 *newAddr 回传实际重映射地址（可能为 NULL，
 * 表示该槽重映射失败已被 UbsRemapInheritedShm 置空）。
 * @return bool true=该 name 在收集数组中找到对应槽位 */
static bool UbrFindInheritedShmAddr(const SHM *shms, uint32_t shmNum, const char *name, uint8_t **newAddr)
{
    if (shms == NULL || name == NULL || name[0] == '\0' || newAddr == NULL) {
        return false;
    }
    for (uint32_t i = 0; i < shmNum; i++) {
        if (strncmp(shms[i].name, name, SHM_MAX_NAME_LEN) == 0) {
            *newAddr = shms[i].addr;
            return true;
        }
    }
    return false;
}

/* 对单个 SHM 槽位执行重映射结果回写：把槽位 base 地址更新为实际重映射地址，并把该 shm 派生的一组数据面
 * 指针（UbrAddrInfo）按 delta=新base-旧base 平移——重映射保留物理内容相对 offset 不变，故派生指针只需
 * 平移，不能重算 Aligned64Offset（其依赖基址低6位，新基址位不同会与物理内容错位），也不能复用
 * UbrTrxMapShm（其会重置 readPos/writePos 等进程私有状态）。重映射失败(新base==NULL)则 base 与派生指针
 * 一并置空，避免子进程数据面解引用 fork_child 卸载后的悬挂地址。
 * @param slot [in/out] trx/listener 中的 SHM 槽位（base 地址将被更新）
 * @param faceAddrs [in/out] 该槽派生的 UbrAddrInfo 指针数组；listener 无派生指针可传 NULL
 * @param faceNum [in] faceAddrs 个数
 * @return bool true=该槽位在收集数组中被找到并完成回写（含失败置空） */
static bool UbrRebindShmSlotAddr(SHM *slot, UbrAddrInfo *const *faceAddrs, uint32_t faceNum,
    const SHM *shms, uint32_t shmNum)
{
    uint8_t *newBase = NULL;
    if (!UbrFindInheritedShmAddr(shms, shmNum, slot->name, &newBase)) {
        return false; // 收集时未收录（本就没映射），无需回写
    }
    uint8_t *oldBase = slot->addr;
    if (oldBase == NULL) {
        return false;
    }
    if (newBase == NULL) {
        slot->addr = NULL;
        for (uint32_t i = 0; i < faceNum; i++) {
            if (faceAddrs[i] != NULL) {
                faceAddrs[i]->addr = NULL;
            }
        }
        return true;
    }
    ptrdiff_t delta = (ptrdiff_t)((uint8_t *)newBase - (uint8_t *)oldBase);
    slot->addr = newBase;
    for (uint32_t i = 0; i < faceNum; i++) {
        /* 仅平移已派生的非空指针；保持 NULL 原样（该队列本就未派生），避免 NULL+delta 得非空错误地址 */
        if (faceAddrs[i] != NULL && faceAddrs[i]->addr != NULL) {
            faceAddrs[i]->addr = (uint8_t *)faceAddrs[i]->addr + delta;
        }
    }
    return true;
}

/* fork keep-mode 子进程重映射继承 shm 后，把实际重映射地址回写进 g_ubrMgr 活动 trx 的 4 个 SHM 槽位
 * （localShm/localMetaShm/remoteShm/remoteMetaShm）及其派生的 12 个 UbrAddrInfo 数据面指针，以及活动
 * listener 的 listenerShm（见 docs/fork-support-design.md §4.6.5）。背景：UbsRemapInheritedShm 不带
 * MAP_FIXED，实际返回地址可能与 fork 前不同；trx 内 base 地址与数据面指针（ubrRx.remoteTxEventQ/
 * ubrTx.remoteDataQ 等）若不回写，仍指向 fork_child 卸载前的旧地址，recv/send 解引用即悬挂（与组播缓存同
 * 理）。因重映射保留物理内容相对偏移不变，派生指针按 delta 平移。best-effort：单个槽位失败仅告警，不阻断。
 * @param shms [in] UbrCollectLocalInheritedShm 收集且经 UbsRemapInheritedShm 更新地址后的数组
 * @param shmNum [in] shms 元素个数
 * @return uint32_t 成功回写（含失败置空）的 SHM 槽位数 */
/* 回写单个继承 trx 的 local/remote/localMeta/remoteMeta SHM 槽位及其派生数据面指针，返回成功回写的槽位数。 */
static uint32_t ReinitTrxShmAddrs(UbrTrx *trx, const SHM *shms, uint32_t shmNum)
{
    uint32_t updated = 0;
    UbrAddrInfo *localFaces[] = {
        &trx->ubrTx.localTxEventQ, &trx->ubrRx.localRxEventQ,
        &trx->ubrTx.localDataStatusQ, &trx->ubrRx.localDataQ
    };
    if (UbrRebindShmSlotAddr(&trx->localShm, localFaces, 4, shms, shmNum)) {
        updated++;
    }
    UbrAddrInfo *remoteFaces[] = {
        &trx->ubrRx.remoteTxEventQ, &trx->ubrTx.remoteRxEventQ,
        &trx->ubrRx.remoteDataStatusQ, &trx->ubrTx.remoteDataQ
    };
    if (UbrRebindShmSlotAddr(&trx->remoteShm, remoteFaces, 4, shms, shmNum)) {
        updated++;
    }
    UbrAddrInfo *localMetaFaces[] = {
        &trx->ubrTx.localMetaStatusQ, &trx->ubrRx.localMetaQ
    };
    if (UbrRebindShmSlotAddr(&trx->localMetaShm, localMetaFaces, 2, shms, shmNum)) {
        updated++;
    }
    UbrAddrInfo *remoteMetaFaces[] = {
        &trx->ubrRx.remoteMetaStatusQ, &trx->ubrTx.remoteMetaQ
    };
    if (UbrRebindShmSlotAddr(&trx->remoteMetaShm, remoteMetaFaces, 2, shms, shmNum)) {
        updated++;
    }
    return updated;
}

uint32_t UbrReinitInheritedShmAddrs(const SHM *shms, uint32_t shmNum)
{
    if (shms == NULL || shmNum == 0) {
        return 0;
    }
    uint32_t updated = 0;
    if (g_ubrMgr.trxMgr != NULL && g_ubrMgr.trxMgrUnitStatus != NULL) {
        for (uint32_t i = 0; i < g_ubrMgr.trxCap; i++) {
            if (g_ubrMgr.trxMgrUnitStatus[i] != UBR_MGR_UNIT_USED) {
                continue;
            }
            UbrTrx *trx = &g_ubrMgr.trxMgr[i];
            if (!UbrIsLiveInheritedTrx(trx)) {
                continue;
            }
            updated += ReinitTrxShmAddrs(trx, shms, shmNum);
        }
    }
    if (g_ubrMgr.listenerMgr != NULL && g_ubrMgr.listenerMgrUnitStatus != NULL) {
        for (uint32_t i = 0; i < g_ubrMgr.listenerCap; i++) {
            if (g_ubrMgr.listenerMgrUnitStatus[i] != UBR_MGR_UNIT_USED ||
                g_ubrMgr.listenerMgr[i].listenerShm.addr == NULL) {
                continue;
            }
            if (UbrRebindShmSlotAddr(&g_ubrMgr.listenerMgr[i].listenerShm, NULL, 0, shms, shmNum)) {
                updated++;
            }
        }
    }
    if (updated > 0) {
        HLC_LOG_INFO("Re-init %u inherited shm slot addr(s) in keep-mode child.", updated);
    }
    return updated;
}

/* fork 前置（realFork 之前）对全部“活动继承 TCP/UDP trx”的共享引用计数做 +1：计数语义 0=单进程普通连接，
 * 每次成功 fork 使该连接多一个持有进程，故 0→2、N→N+1。计数位于本端 Data shm 填充区，fork 后父子
 * 进程经 keep-mode 重映射共享同一物理计数，任一进程 close 时由 UbrTrxForkCloseIsLast 原子递减并收敛：
 * 最后一个持有者做完整断链（UbrTrxClose），其余只做本地清理（UbrTrxCloseLocal），与二者 close 顺序无关。
 * UDP 与 TCP 对称参与：UDP 连接的 create 也走同一 trxMgr 与共享计数，UdpClose 复用本计数做最后持有者决策。 */
uint32_t UbrTrxForkBumpLiveTcpTrxs(void)
{
    uint32_t bumped = 0;
    if (g_ubrMgr.trxMgr == NULL || g_ubrMgr.trxMgrUnitStatus == NULL) {
        return 0;
    }
    for (uint32_t i = 0; i < g_ubrMgr.trxCap; i++) {
        if (g_ubrMgr.trxMgrUnitStatus[i] != UBR_MGR_UNIT_USED) {
            continue;
        }
        UbrTrx *trx = &g_ubrMgr.trxMgr[i];
        if ((trx->type != TCP_TRX && trx->type != UDP_TRX) || !UbrIsLiveInheritedTrx(trx) ||
            trx->localShm.addr == NULL) {
            continue;
        }
        AtomicInt *cnt = (AtomicInt *)(trx->localShm.addr + UBR_TRX_FORK_REF_OFFSET);
        int cur = ATOMIC_LOAD(*cnt);
        for (;;) {
            int desired = (cur == 0) ? 2 : (cur + 1);
            if (ATOMIC_COMPARE_EXCHANGE_STRONG(*cnt, cur, desired)) {
                break;
            }
        }
        bumped++;
    }
    if (bumped > 0) {
        HLC_LOG_INFO("Bumped fork-shared refcount for %u live TCP/UDP trx(s) before fork.", bumped);
    }
    return bumped;
}

/* fork 失败（realFork 返回 -1）时回滚 UbrTrxForkBumpLiveTcpTrxs 的递增（best-effort）：对仍处于
 * 活动态的 TCP trx 进行递减，保底不小于 1（1 与 0 在 UbrTrxForkCloseIsLast 中均判为最后一个持有者，
 * 功能等价，见该函数说明）。期间若被并发的 close 抢先递减，回滚可能把计数多减 1，也只会让后续
 * close 更早被判为最后一个持有者而走完整断链——这是 fork 失败场景，无子进程存在，行为与未 fork 一致。 */
void UbrTrxForkRollbackLiveTcpTrxs(void)
{
    if (g_ubrMgr.trxMgr == NULL || g_ubrMgr.trxMgrUnitStatus == NULL) {
        return;
    }
    for (uint32_t i = 0; i < g_ubrMgr.trxCap; i++) {
        if (g_ubrMgr.trxMgrUnitStatus[i] != UBR_MGR_UNIT_USED) {
            continue;
        }
        UbrTrx *trx = &g_ubrMgr.trxMgr[i];
        if ((trx->type != TCP_TRX && trx->type != UDP_TRX) || !UbrIsLiveInheritedTrx(trx) ||
            trx->localShm.addr == NULL) {
            continue;
        }
        AtomicInt *cnt = (AtomicInt *)(trx->localShm.addr + UBR_TRX_FORK_REF_OFFSET);
        if (ATOMIC_LOAD(*cnt) > 1) {
            ATOMIC_SUB(*cnt, 1);
        }
    }
}

/* fork 前置（realFork 之前）对全部“活动继承 listener”的共享引用计数 +1：与 UbrTrxForkBumpLiveTcpTrxs
 * 同构。计数位于 listenerShm 末尾填充区（UBR_LISTENER_FORK_REF_OFFSET，4MB shm 里仅头部 ring 用 ~1KB），
 * fork 后父子进程经 keep-mode 重映射共享同一物理计数；任一方关闭 listener 时由 UbrListenerForkIsLast 原子
 * 递减并收敛出唯一释放命名对象的方（最后一个持有者），避免“先退出的一代”on 关闭继承 listen_fd 时销毁仍被
 * 其它代使用的 _LISTENER 命名对象（即 keep-mode 重映射 ret=6050 → addr=NULL → accept 判死）。best-effort：
 * 单个 listener 失败仅告警，不阻断。 */
uint32_t UbrListenerForkBumpLive(void)
{
    uint32_t bumped = 0;
    if (g_ubrMgr.listenerMgr == NULL || g_ubrMgr.listenerMgrUnitStatus == NULL) {
        return 0;
    }
    for (uint32_t i = 0; i < g_ubrMgr.listenerCap; i++) {
        if (g_ubrMgr.listenerMgrUnitStatus[i] != UBR_MGR_UNIT_USED ||
            g_ubrMgr.listenerMgr[i].listenerShm.addr == NULL ||
            ATOMIC_LOAD(g_ubrMgr.listenerMgr[i].forkCloseState) != UBR_FORK_CLOSE_UNDECIDED) {
            continue;
        }
        AtomicInt *cnt = (AtomicInt *)(g_ubrMgr.listenerMgr[i].listenerShm.addr + UBR_LISTENER_FORK_REF_OFFSET);
        int cur = ATOMIC_LOAD(*cnt);
        for (;;) {
            int desired = (cur == 0) ? 2 : (cur + 1);
            if (ATOMIC_COMPARE_EXCHANGE_STRONG(*cnt, cur, desired)) {
                break;
            }
        }
        bumped++;
    }
    if (bumped > 0) {
        HLC_LOG_INFO("Bumped fork-shared refcount for %u live listener(s) before fork.", bumped);
    }
    return bumped;
}

/* fork 失败（realFork 返回 -1）时回滚 UbrListenerForkBumpLive 的递增（best-effort），与
 * UbrTrxForkRollbackLiveTcpTrxs 同构：对仍处于活动态的 listener 递减，保底不小于 1（1 与 0 在
 * UbrListenerForkIsLast 中均判为最后一个持有者，功能等价）。 */
void UbrListenerForkRollbackLive(void)
{
    if (g_ubrMgr.listenerMgr == NULL || g_ubrMgr.listenerMgrUnitStatus == NULL) {
        return;
    }
    for (uint32_t i = 0; i < g_ubrMgr.listenerCap; i++) {
        if (g_ubrMgr.listenerMgrUnitStatus[i] != UBR_MGR_UNIT_USED ||
            g_ubrMgr.listenerMgr[i].listenerShm.addr == NULL) {
            continue;
        }
        AtomicInt *cnt = (AtomicInt *)(g_ubrMgr.listenerMgr[i].listenerShm.addr + UBR_LISTENER_FORK_REF_OFFSET);
        if (ATOMIC_LOAD(*cnt) > 1) {
            ATOMIC_SUB(*cnt, 1);
        }
    }
}

/* fork-per-connection keep-mode 子进程在重映射继承 shm 后，为每个“活动继承 TCP/UDP trx”重建心跳定时器。
 * 背景：fork 后子进程的 HLC-TimerEpoll 线程丢失、timer 模块懒重建（TimerReinitAfterFork）会关闭全部
 * 继承的 timer fd（含被继承 trx 的 hbTimerFd）；父进程侧的心跳在本地 close（UbrTrxCloseLocal）后最多持续
 * 到其延迟异步清理（约 flyingIoTimeOut 秒）为止，之后该连接在服务端就再没有任何心跳了。对端心跳超时
 * （连续 hbRetryCnt 次未收到）后即判本端失活并主动断链——fork 场景实测客户端表现为 "server closed
 * connection / trx is not connected state=4"。因此子进程这里按与父进程一致的 g_hlcConfig（hbTimerIntervalSec
 * /hbRetryCnt/flyingIoTimeOut 均经 COW 继承）重新调 UbrAddHBTimer：首个调用经 TimerStart 触发 timer 模块
 * 懒重建（先回收继承 timer fd、再新建 epoll 与 HLC-TimerEpoll 线程），由子进程持续维护该连接心跳。
 * UDP 与 TCP 对称：建链路径 UbrAddTimer 对两类 trx 统一注册 UbrTrxHBCallback，fork 后同样需重建（心跳回调
 * 对 UDP/UBR 类型 trx 同路径生效），保持 fork 后由子进程维持 UDP 连接心跳的能力。best-effort：单个 trx 失败仅
 * 告警，不阻断。
 * @return uint32_t 成功重建心跳的 trx 数 */
uint32_t UbrReArmInheritedHeartbeats(void)
{
    uint32_t armed = 0;
    if (g_ubrMgr.trxMgr == NULL || g_ubrMgr.trxMgrUnitStatus == NULL) {
        return 0;
    }
    for (uint32_t i = 0; i < g_ubrMgr.trxCap; i++) {
        if (g_ubrMgr.trxMgrUnitStatus[i] != UBR_MGR_UNIT_USED) {
            continue;
        }
        UbrTrx *trx = &g_ubrMgr.trxMgr[i];
        if (!UbrIsLiveInheritedTrx(trx) || trx->localShm.addr == NULL) {
            continue;
        }
        if (UbrAddHBTimer(trx) != HLC_OK) {
            HLC_LOG_ERROR("Re-arm heartbeat for inherited trx %s failed.", trx->localShm.name);
            continue;
        }
        armed++;
    }
    if (armed > 0) {
        HLC_LOG_INFO("Re-armed heartbeat for %u inherited trx(s) in keep-mode child.", armed);
    }
    return armed;
}

/* fork-per-connection keep-mode 子进程在重映射继承 shm 后，为每个“活动继承 TCP/UDP trx”重建周期 close 检测
 * 定时器（UbrAddCloseTimer → UbrTrxCloseCallback，eventQTimerInterval 周期轮询 localRxEventQ.flag）。
 * 背景：双向关闭握手的回执（对端主动 close 写 CLOSED 后，本端周期发现并回写 CLOSED）依赖该 close timer；
 * 而 fork 后 timer 模块懒重建（TimerReinitAfterFork）会关闭全部继承的 timer fd（含被继承 trx 的 timerFd），
 * 父进程侧在本地 close（UbrTrxCloseLocal）时又删除自己的 timer，故子进程若不重建，对端（client）主动 close
 * 后本进程永远无人回写 CLOSED，对端只能在 UbrTrxClose 等待到 disconnectTimeout 超时（实测 30s/89s）。
 * 与 UbrReArmInheritedHeartbeats 对称：UbrAddCloseTimer 经 TimerStart（可能触发 timer 模块懒重建）创建周期
 * timer，恢复 UbrTrxCloseCallback 周期回执。UDP 与 TCP 对称：建链路径 UbrAddTimer 对两类 trx 统一注册
 * UbrTrxCloseCallback，fork 后同样需重建，保证 fork 后由子进程持续揭示对端主动 close 并回写 CLOSED。
 * best-effort：单个 trx 失败仅告警，不阻断。
 * @return uint32_t 成功重建 close 检测 timer 的 trx 数 */
uint32_t UbrReArmInheritedCloseTimers(void)
{
    uint32_t armed = 0;
    if (g_ubrMgr.trxMgr == NULL || g_ubrMgr.trxMgrUnitStatus == NULL) {
        return 0;
    }
    for (uint32_t i = 0; i < g_ubrMgr.trxCap; i++) {
        if (g_ubrMgr.trxMgrUnitStatus[i] != UBR_MGR_UNIT_USED) {
            continue;
        }
        UbrTrx *trx = &g_ubrMgr.trxMgr[i];
        if (!UbrIsLiveInheritedTrx(trx) || trx->localShm.addr == NULL) {
            continue;
        }
        if (UbrAddCloseTimer(trx) != HLC_OK) {
            HLC_LOG_ERROR("Re-arm close timer for inherited trx %s failed.", trx->localShm.name);
            continue;
        }
        armed++;
    }
    if (armed > 0) {
        HLC_LOG_INFO("Re-armed close timer for %u inherited trx(s) in keep-mode child.", armed);
    }
    return armed;
}

RETURN_CODE AcquireUbrListenerFromMgr(UbrListener **listener)
{
    UbrForkBarrierReadLock();
    RETURN_CODE rc = AcquireUbrListenerFromMgrLocked(listener);
    UbrForkBarrierReadUnlock();
    return rc;
}

static RETURN_CODE AcquireUbrListenerFromMgrLocked(UbrListener **listener)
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
    UbrForkBarrierReadLock();
    RETURN_CODE rc = ReleaseUbrListenerFromMgrLocked(listener);
    UbrForkBarrierReadUnlock();
    return rc;
}

static RETURN_CODE ReleaseUbrListenerFromMgrLocked(UbrListener *listener)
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