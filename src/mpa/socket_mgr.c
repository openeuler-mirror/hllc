/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <errno.h>
#include <sys/epoll.h>
#include <sys/resource.h>
#include "common.h"
#include "log.h"
#include "thread_lock.h"
#include "mpa_epoll.h"
#include "tcp_mgr.h"
#include "udp_mgr.h"
#include "ubr_trx.h"
#include "sock_dispatcher.h"
#include "socket_mgr.h"

SocketMgr g_socketMgr = {NULL, 0, PTHREAD_MUTEX_INITIALIZER};
RETURN_CODE(*g_beforeSocketClose)(Socket*) = NULL;
RETURN_CODE(*g_afterSocketClose)(Socket*) = NULL;
RETURN_CODE(*g_afterUdpClose)(const char *, Socket*) = NULL;

void SocketMgrResetLockAfterFork(void)
{
    (void)pthread_mutex_init(&g_socketMgr.lock, NULL);
    if (g_socketMgr.table == NULL) {
        return;
    }
    /* 子进程只剩 fork 线程：父进程其它线程在 fork 瞬间可能持有全局表锁或某个
     * Socket::lock，也可能留下 quit/cnt/epInUse 中间态。这里统一重置，避免子进程
     * 后续 close/dup/epoll 永久阻塞或误判仍在途。refCount 是 fd 引用语义，保持继承。 */
    for (uint32_t i = 0; i < g_socketMgr.capacity; i++) {
        Socket *sock = g_socketMgr.table[i];
        if (sock == NULL) {
            continue;
        }
        (void)pthread_mutex_init(&sock->lock, NULL);
        ATOMIC_STORE(sock->quit, false);
        ATOMIC_STORE(sock->cnt, 0);
        ATOMIC_STORE(sock->epInUse, 0);
    }
}

RETURN_CODE SocketMgrInit(void)
{
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("SocketMgr: init socketTable failed, config module is not inited.");
        return HLC_ERR;
    }

    if (g_socketMgr.table != NULL) {
        HLC_LOG_INFO("SocketMgr: socketTable has been inited, skip.");
        return HLC_OK;
    }

    uint32_t fdCap = g_hlcConfig->maxSystemFd;
    if (fdCap == 0) {
        HLC_LOG_ERROR("SocketMgr: init socketTable failed, maxSystemFd=%u is invalid(zero).", fdCap);
        return HLC_ERR;
    }

    // 与 sizeof(Socket*) 相乘前的溢出防御，避免 malloc 小分配成功后循环越界写。
    // 采用"乘积/单位 反推回绕"判断乘法溢出: 基于运行时值求值, 非编译期常量判定,
    // 不会触发 -Werror=type-limits, 对 32/64 位 size_t 均正确
    size_t sockPtrTableLen = (size_t)fdCap * sizeof(Socket*);
    if (sockPtrTableLen / sizeof(Socket*) != (size_t)fdCap) {
        HLC_LOG_ERROR("SocketMgr: init socketTable failed, maxSystemFd=%u exceeds SIZE_MAX/sizeof(Socket*).", fdCap);
        return HLC_ERR;
    }

    struct rlimit rlim;
    if (getrlimit(RLIMIT_NOFILE, &rlim) != 0) {
        HLC_LOG_ERROR("SocketMgr: init socketTable failed, getrlimit(RLIMIT_NOFILE) failed, errno=%d.", errno);
        return HLC_ERR;
    }
    if ((uint64_t)fdCap > (uint64_t)rlim.rlim_max) {
        HLC_LOG_ERROR("SocketMgr: init socketTable failed, maxSystemFd=%u exceeds RLIMIT_NOFILE rlim_max=%lu.", fdCap,
            (unsigned long)rlim.rlim_max);
        return HLC_ERR;
    }

    g_socketMgr.capacity = fdCap;
    g_socketMgr.table = (Socket**)malloc(sockPtrTableLen);
    if (g_socketMgr.table == NULL) {
        HLC_LOG_ERROR("SocketMgr: init socketTable failed, malloc table memory failed.");
        return HLC_ERR;
    }

    for (uint32_t i = 0; i < fdCap; i++) {
        g_socketMgr.table[i] = NULL;
    }

    HLC_LOG_INFO("SocketMgr: init socketTable success.");

    g_beforeSocketClose = BeforeSocketClose;
    g_afterSocketClose = AfterSocketClose;
    g_afterUdpClose = AfterUdpSocketClose;
    HLC_LOG_INFO("SocketMgr: init portMap success.");

    return HLC_OK;
}

void SocketMgrDeInit(void)
{
    if (g_socketMgr.table == NULL) {
        HLC_LOG_INFO("SocketMgr: socketTable had been destroyed.");
        return;
    }

    // 循环遍历释放fd
    for (uint32_t i = 0; i < g_socketMgr.capacity; i++) {
        if (g_socketMgr.table[i] == NULL) {
            continue;
        }

        // 调用断链方法如：close(i)，最好使用内部的断链方法
        (void)MpaCloseFd((int)i);
    }

    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {    // 等待所有异步断链任务退出
        usleep(WAIT_UNLOCK_TIME_US);
    }

    // 尝试销毁组播表
    DestroyMulticastStatusTable();
    free(g_socketMgr.table);
    g_socketMgr.capacity = 0;
    g_socketMgr.table = NULL;
}

int MpaCloseFd(int fd)
{
    RETURN_CODE ret = HLC_OK;
    // 并发close(epfd)修复: per-socket的sock->lock随socket一起释放, 在释放后仍可能被
    // LOCK_GUARD的cleanup去解锁/被另一close线程阻塞后唤醒使用, 造成已释放锁上的操作(UAF)。
    // 此处统一改用全局表锁g_socketMgr.lock(生命周期覆盖所有socket)串行化close/dup对
    // refCount与table的读写: 先取表锁再读table[fd], 保证后到线程读到table[fd]==NULL直接返回,
    // 不再触碰可能已被首个close释放的socket。
    pthread_mutex_lock(&g_socketMgr.lock);
    Socket *sock = g_socketMgr.table[fd];
    if (sock == NULL) {
        pthread_mutex_unlock(&g_socketMgr.lock);
        return ret;
    }

    HLC_LOG_INFO("hlc_close, fd=%d, sock_type=%d, sock_refCount=%d", fd, sock->type, sock->refCount);
    sock->refCount--;
    if (sock->refCount > 0) {
        // 仍有引用(dup等), 仅置空表项不释放; 表锁已持有
        g_socketMgr.table[fd] = NULL;
        pthread_mutex_unlock(&g_socketMgr.lock);
        DestroyFdStats(fd);
        return ret;
    }

    if (sock->type == SOCKET_TYPE_EPOLL) {
        // 防死锁: 必须先在表锁内置quit并置空table[fd], 释放表锁后再等待在途引用归零。
        // 若持表锁等待cnt归零, 在途的epoll_pwait(PrepareEpollPwait已递增cnt)会在
        // HlcEpollProcess 中申请同一把表锁而阻塞, 形成 "close持表锁等cnt / pwait持cnt等表锁"
        // 的ABBA死锁。置空table[fd]后新读者只会拿到NULL并回退系统调用, 不会新增引用。
        EpollSocket *epSocket = (EpollSocket*)sock;
        ATOMIC_STORE(epSocket->ep.quit, true);
        g_socketMgr.table[fd] = NULL;
        pthread_mutex_unlock(&g_socketMgr.lock);
        while (ATOMIC_LOAD(epSocket->ep.cnt) > 0 || ATOMIC_LOAD(epSocket->sock.epInUse) > 0) {
            usleep(WAIT_UNLOCK_TIME_US);
        }
        EpollListDestroy(epSocket->ep.rdllist);
        EpollListDestroy(epSocket->ep.waitList);
        FREE_PTR(epSocket);
        hlc_nic_close(fd);
        return HLC_OK;
    }

    // TCP/UDP: 表锁内置quit并置空table[fd]后立即释放锁, 再等待在途引用
    // (poll读者的cnt + epoll target读者的epInUse)归零后释放资源。
    // 若持表锁等待, 已持有epInUse的读者(HlcEpollProcess处理下一个节点时需再取表锁)会被阻塞,
    // 形成 "close持表锁等引用 / 读者持引用等表锁" 的ABBA死锁。置空table[fd]后新读者
    // 只会拿到NULL, 不会新增引用, 故等待一定能收敛。
    ATOMIC_STORE(sock->quit, true);
    g_socketMgr.table[fd] = NULL;
    pthread_mutex_unlock(&g_socketMgr.lock);
    while (ATOMIC_LOAD(sock->cnt) > 0 || ATOMIC_LOAD(sock->epInUse) > 0) {
        usleep(WAIT_UNLOCK_TIME_US);
    }

    if (sock->type == SOCKET_TYPE_UDP) {
        ret = UdpClose(GET_UDP_SOCKET(sock));
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to close udp socket, fd=%d, ret=%d.", fd, ret);
        }
        hlc_nic_close(fd);
    } else {
        ret = TcpSocketClose(GET_TCP_SOCKET(sock));
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to close tcp socket, fd=%d, ret=%d.", fd, ret);
        }
        hlc_nic_close(fd);
    }
    DestroyFdStats(fd);
    return ret;
}