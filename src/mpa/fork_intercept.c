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
 *
 * Desc: LD_PRELOAD fork() 拦截器。在真正的 fork() 前后驱动 ubs-mem 的 fork 生命周期接口
 *       （ubsmem_fork_prepare / ubsmem_fork_parent / ubsmem_fork_child），
 *       避免子进程继承损坏的 OBMM 资源。自包含实现，不依赖 declare_syscall.h.tmpl。
 */
#include <unistd.h>
#include <errno.h>
#include <dlfcn.h>
#include <stddef.h>
#include "log.h"
#include "common.h"
#include "shm_def.h"
#include "shm_ubs.h"
#include "ubr_mgr.h"
#include "socket_mgr.h"
#include "udp_mcast.h"
#include "hlc_startup.h"
#include "statistics.h"
#include "dump_mgr.h"

#define strong_alias(name, aliasname) \
    extern typeof (name) aliasname __attribute__ ((alias (#name), visibility("default")))

typedef pid_t (*RealForkFunc)(void);

static RealForkFunc g_realFork = NULL;

pid_t hlc_fork(void);

static RealForkFunc ResolveRealFork(void)
{
    if (g_realFork == NULL) {
        g_realFork = dlsym(RTLD_NEXT, "fork");
        if (g_realFork == NULL) {
            HLC_LOG_ERROR("Resolve real fork failed, error=%s.", dlerror());
        }
    }
    return g_realFork;
}

pid_t hlc_fork(void)
{
    RealForkFunc realFork = ResolveRealFork();
    if (realFork == NULL) {
        errno = ENOSYS;
        return (pid_t)-1;
    }

    /* HLC 完全未初始化时不介入 fork 生命周期，直接透传给系统 fork。 */
    if (g_hlcInitLevel <= HLC_INIT_NONE) {
        return realFork();
    }

    if (g_hlcInitLevel < HLC_INIT_ALL && EnsureHlcInit() != HLC_OK) {
        HLC_LOG_ERROR("fork failed, ensure hlc init failed, initLevel=%d.", (int)g_hlcInitLevel);
        return (pid_t)-1;
    }

    if (!UbsShmReadyGuard()) {
        HLC_LOG_ERROR("fork failed, ensure ubs shm ready failed, initLevel=%d.", (int)g_hlcInitLevel);
        return (pid_t)-1;
    }

    (void)UbsMemForkPrepare();
    // 与 trx/listener 的分配/释放、shm map/unmap、最后持有者计数决策互斥：以下扫描会解引用
    // trx->localShm.addr 并对其做原子写，若与并发 close/unmap 交叉会造成 UAF。写锁一直持有到
    // realFork 返回，保证父进程与子进程继承到同一份稳定快照。
    UbrForkBarrierWriteLock();
    // fork 前置：对所有“活动继承 TCP trx”的共享引用计数 +1（0→2、2→3…）。计数位于本端 Data shm
    // 填充区，fork 后父子进程经 keep-mode 重映射共享同一物理计数，任一方 close 时递减并收敛出唯一
    // 完整断链方（最后持有者），避免父子各持独立 COW 计数副本导致双完整断链或漏断链。必须在
    // realFork 之前递增，保证子进程继承到已提升的计数。
    (void)UbrTrxForkBumpLiveTcpTrxs();
    // listener 与 trx 对称：fork 前置对其共享引用计数 +1，使“先退出的一代”关闭继承 listen_fd 时不会
    // 销毁仍被其它代使用的 _LISTENER 命名对象（对应 keep-mode 重映射 ret=6050 竞态，见 ubr_mgr.h）。
    (void)UbrListenerForkBumpLive();

    pid_t pid = realFork();
    if (pid < 0) {
        (void)UbsMemForkParent();
        UbrTrxForkRollbackLiveTcpTrxs();  // fork 失败回滚刚递增的共享计数（best-effort）
        UbrListenerForkRollbackLive();
        UbrForkBarrierWriteUnlock();
        return pid;
    }

    if (pid == 0) {
        // fork-per-connection keep-mode：子进程继承父进程已建立的连接时，先走标准
        // ubsmem_fork_child()（卸载全部继承映射、关闭继承 fd、清空本地元数据、重建本进程
        // ubse-client 通道），再对活动继承连接的本端 shm（含UDP组播状态表）逐个 ubsmem_shmem_map
        // 重映射（不带 MAP_FIXED）；否则保持标准 ubsmem_fork_child 清理路径 。
        if (UbrHasLiveInheritedConnection()) {
            (void)UbsMemForkChildKeep();
            // keep-mode 子进程重建继承连接的心跳：fork 后本进程 timer 线程丢失、父进程心跳仅能维持到其
            // 延迟异步清理（约 flyingIoTimeOut 秒）为止，若不重建，对端在心跳超时后会判本端失活而被动断链
            // （用户实测客户端表现为 "server closed connection / trx is not connected state=4"）。
            (void)UbrReArmInheritedHeartbeats();
            // keep-mode 子进程重建周期 close 检测 timer：fork 后全部继承 timer fd 被回收，父进程本地 close
            // （UbrTrxCloseLocal）又会删除自己的 timer，若不重建，对端（client）主动 close 后本进程无人周期
            // 发现并回写 CLOSED，对端将在 UbrTrxClose 等待到 disconnectTimeout 超时（实测 30s/89s）。
            (void)UbrReArmInheritedCloseTimers();
            // keep-mode 子进程重建组播链路：map 定时器在 fork 后因 timer 懒重建被复位，显式重新创建，
            // 使 MulticastMapProc 恢复（重新广播本节点在位状态、对 remap 失败的远程状态表防御性重建）；
            // 组播缓存地址刷新已在 UbsMemForkChildKeep → UdpReinitMulticastInheritedShm 完成（见
            // docs/fork-support-design.md §4.6.5），避免组播 timer/发送路径解引用 fork 前的悬挂地址。
            (void)ResetMulticastMapTimerState();
            (void)StartMulticastMapTimer();
        } else {
            (void)UbsMemForkChild();
            // non-keep 子进程无活动继承连接：fork_child 已卸载全部继承映射，但 UDP 组播缓存（g_multicastShms[]/
            // g_statusTable）仍持 fork 前悬挂地址。若该子进程随后重新加入组播（新建 notify/map 定时器），
            // MulticastNotifyProc 解引用悬挂的远程状态表会 SIGSEGV（mcast_server 实测）。因此对继承的组播
            // 状态 shm 重新映射并回写缓存（与 keep-mode 同路径 UbsRemapMulticastInheritedShm；失败条目自动置空，
            // 由 MulticastMapProc 防御性重建），使子进程组播链路从有效地址恢复 。
            (void)ResetMulticastMapTimerState();
            (void)UbsRemapMulticastInheritedShm();
        }
        /* 父进程统计 timer 已被子进程 timer 重建过程回收，按需重新挂载统计定时器。 */
        HlcStatReArmAfterFork();
        /* shm 清理定时器线程在 fork 后丢失，重建子进程自己的定时器（继承列表不可用）。 */
        UbsShmReinitAfterFork();
        /* fork 后父进程的 dump 落盘线程已丢失：重建子进程自己的落盘线程，丢弃继承的待落盘
         * 数据与文件 fd（共享文件偏移会与父进程互相覆盖），并使用子进程 PID 命名新文件。 */
        DumpReinitAfterFork();
    } else {
        (void)UbsMemForkParent();
        UbrForkBarrierWriteUnlock();
    }

    // 子进程的 g_ubrForkBarrier 已由 HlcForkChildHandler -> UbrMgrResetLockAfterFork 重新初始化，
    // 不能在这里再调用 UbrForkBarrierWriteUnlock，否则会操作一个未加锁的新 barrier。
    return pid;
}

strong_alias(hlc_fork, fork);
