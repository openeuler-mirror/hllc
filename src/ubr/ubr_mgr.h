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

#ifndef UBR_MGR_H_
#define UBR_MGR_H_

#include <stdint.h>
#include <stdbool.h>
#include "ubr_trx.h"
#include "ubr_listener.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UBR_MGR_UNIT_FREE = 0,
    UBR_MGR_UNIT_USED = 1
} UbrMgrUnitStatus;

typedef struct TagUbrMgr {
    uint32_t trxNum;
    uint32_t trxCap;
    uint32_t listenerNum;
    uint32_t listenerCap;
    UbrTrx *trxMgr;
    UbrListener *listenerMgr;
    UbrMgrUnitStatus *trxMgrUnitStatus;
    UbrMgrUnitStatus *listenerMgrUnitStatus;
} UbrMgr;

typedef struct TagUbrLinkInfo {
    char connectName[SHM_MAX_NAME_BUFF_LEN];
    char listenerName[SHM_MAX_NAME_BUFF_LEN];
} UbrLinkInfo;

typedef struct TagUbrLinkInfoMgr {
    uint32_t linkNum;
    UbrLinkInfo* allLinkInfo;
    UbrMgrUnitStatus *linkMgrUnitStatus;
} UbrLinkInfoMgr;

extern UbrMgr g_ubrMgr;

/* fork 与 trx/listener 生命周期之间的屏障：
 * fork 线程持写锁完成共享计数提升 + 扫描 + realFork；
 * 槽位分配/释放、本端/对端 shm 的 map/unmap、最后持有者计数决策持读锁。
 * 用于消除 fork 快照与并发 close/unmap 之间的 TOCTOU/UAF。 */
void UbrForkBarrierReadLock(void);
void UbrForkBarrierReadUnlock(void);
void UbrForkBarrierWriteLock(void);
void UbrForkBarrierWriteUnlock(void);
extern UbrLinkInfoMgr g_linkInfoMgr;

/**
 * @description: 检测当前进程在fork时刻是否存在"活动继承连接"（已建链、未进入任何关闭流程、本端shm已映射）。
 *               用于 fork 拦截器子进程分支选择 keep-mode（复用继承连接）还是标准 fork_child 清理路径。
 * @return bool true=存在活动继承连接
 */
bool UbrHasLiveInheritedConnection(void);

/**
 * @description: 收集fork时刻所有"活动继承连接"的本端shm（每个活动trx的 localShm/localMetaShm，
 *               每个活动listener的 listenerShm，含 name/len/addr），按name去重后动态写入 *shms，
 *               供子进程在 keep-mode 下逐个 ubsmem_shmem_map 原位重映射。
 *               仅遍历读取fork时的内存快照，不加锁（子进程为单线程副本）。
 * @param shms [out] 内部动态分配、无数量上限的 SHM 数组；返回后调用方必须 free() 释放。
 * @return uint32_t 实际写入的元素个数（*shms 为 NULL 表示无合法输入或个数为0）
 */
uint32_t UbrCollectLocalInheritedShm(SHM **shms);

/**
 * @description: fork keep-mode 子进程重映射继承 shm 后，把实际重映射地址回写进 g_ubrMgr 活动 trx 的 4 个
 *               SHM 槽位（localShm/localMetaShm/remoteShm/remoteMetaShm）及其派生的 UbrAddrInfo 数据面指针
 *               （按 delta=新base-旧base 平移），以及活动 listener 的 listenerShm；重映射失败(addr==NULL)的
 *               槽位把 base 与派生指针一并置空，避免子进程数据面解引用 fork_child 卸载后的悬挂地址。
 * @param shms [in] UbrCollectLocalInheritedShm 收集且经 UbsRemapInheritedShm 更新地址后的数组
 * @param shmNum [in] shms 元素个数
 * @return uint32_t 成功回写（含失败置空）的 SHM 槽位数
 */
uint32_t UbrReinitInheritedShmAddrs(const SHM *shms, uint32_t shmNum);

/**
 * @description: fork 前置（realFork 之前）对全部“活动继承 TCP/UDP trx”的共享引用计数 +1（0→2、N→N+1），
 *               使 fork 后父子进程共享同一物理计数，任一方 close 时（TCP/UBR 完整断链或仅本地清理，
 *               UDP 完整 teardown 或仅本地清理）递减并收敛出唯一持有者。
 * @return uint32_t 成功递增的 trx 数
 */
uint32_t UbrTrxForkBumpLiveTcpTrxs(void);

/**
 * @description: fork 失败（realFork 返回 -1）时回滚 UbrTrxForkBumpLiveTcpTrxs 的递增（best-effort）。
 */
void UbrTrxForkRollbackLiveTcpTrxs(void);

/**
 * @description: fork 前置（realFork 之前）对全部“活动继承 listener”的共享引用计数 +1（0→2、N→N+1），
 *               计数位于 listenerShm 末尾填充区（UBR_LISTENER_FORK_REF_OFFSET），fork 后父子进程经
 *               keep-mode 重映射共享同一物理计数，任一方关闭 listener 时由 UbrListenerForkIsLast 原子递减：
 *               最后一个持有者才释放命名对象（ShmLocalFree），其余仅做本地清理，避免“先退出的一代”销毁
 *               仍被其它代使用的 _LISTENER 命名共享对象（对应实测 keep-mode 重映射 ret=6050 竞态）。
 * @return uint32_t 成功递增的 listener 数
 */
uint32_t UbrListenerForkBumpLive(void);

/**
 * @description: fork 失败（realFork 返回 -1）时回滚 UbrListenerForkBumpLive 的递增（best-effort）。
 */
void UbrListenerForkRollbackLive(void);

/**
 * @description: fork-per-connection keep-mode 子进程在重映射继承 shm 后，为每个“活动继承 TCP trx”重建心跳
 *               定时器（UbrAddHBTimer，配置经 COW 与父进程一致），使子进程持续维护连接心跳，避免对端心跳
 *               超时被动断链。首个 UbrAddHBTimer 调用会触发 timer 模块懒重建（TimerReinitAfterFork）。
 * @return uint32_t 成功重建心跳的 trx 数（best-effort，单个失败仅告警）
 */
uint32_t UbrReArmInheritedHeartbeats(void);

/**
 * @description: fork-per-connection keep-mode 子进程在重映射继承 shm 后，为每个“活动继承 TCP trx”重建周期
 *               close 检测定时器（UbrAddCloseTimer → UbrTrxCloseCallback，eventQTimerInterval 周期轮询
 *               localRxEventQ.flag）。fork 后 timer 懒重建会关闭全部继承的 timer fd，父进程本地 close 又删除了
 *               自己的 timer，若不重建，对端主动 close 后本进程无人周期发现并回写 CLOSED，对端将等到
 *               disconnectTimeout 超时。与 UbrReArmInheritedHeartbeats 对称。
 * @return uint32_t 成功重建 close 检测 timer 的 trx 数（best-effort，单个失败仅告警）
 */
uint32_t UbrReArmInheritedCloseTimers(void);
 /**
  * @description: 获取recv最大处理的数据块后，更新tail
  * @param capacity [in] trx的dataQ总容量
  * @param *dealMsgMaxCnt [out] 最大处理的数据块
  * @return RETURN_CODE 成功返回0，失败返回对应错误码
  */
RETURN_CODE GetHlcDealMsgMaxCnt(const uint32_t capacity, uint32_t *dealMsgMaxCnt);

/**
 * @description: 对ubrMgr进行初始化
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrMgrInit(void);

/**
 * @description: 释放ubrMgr的资源
 * @return
 */
void UbrMgrFini(void);
void UbrMgrResetLockAfterFork(void);

/**
 * @description: 尝试从trxMgr中获取一个可用的trx
 * @param **trx [out] 仅初始化，可使用的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE AcquireUbrTrxFromMgr(UbrTrx **trx);

/**
 * @description: 释放当前trx在ubrMgr中所占用的资源
 * @param *trx [in] 待释放的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ReleaseUbrTrxFromMgr(UbrTrx *trx);

/**
 * @description: 尝试从listenerMgr中获取一个可用的listener
 * @param **listener [out] 仅初始化，可使用的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE AcquireUbrListenerFromMgr(UbrListener **listener);

/**
 * @description: 释放当前listener在listenerMgr中所占用的资源
 * @param *listener [in] 待释放的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ReleaseUbrListenerFromMgr(UbrListener *listener);

void LinkInfoInit(void);
void LinkInfoFini(void);
void AcquireLinkInfoToMgr(const char* listenerName, UbrTrx *trx);
void ReleaseLinkInfoFromMgr(UbrTrx* trx);
#ifdef __cplusplus
}
#endif

#endif // UBR_MGR_H_