/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/epoll.h>
#include "common.h"
#include "log.h"
#include "thread_lock.h"
#include "mpa_epoll.h"
#include "tcp_mgr.h"
#include "udp_mgr.h"
#include "ubr_trx.h"
#include "sock_dispatcher.h"
#include "socket_mgr.h"

SocketMgr g_socketMgr = {NULL, 0};
RETURN_CODE(*g_beforeSocketClose)(Socket*) = NULL;
RETURN_CODE(*g_afterSocketClose)(Socket*) = NULL;
RETURN_CODE(*g_afterUdpClose)(const char *, Socket*) = NULL;

RETURN_CODE SocketMgrInit(void)
{
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("SocketMgr: init socketTable failed, config module is not inited.");
        return HLC_ERR;
    }

    uint32_t fdCap = g_hlcConfig->maxSystemFd;
    if (g_socketMgr.table != NULL) {
        HLC_LOG_INFO("SocketMgr: socketTable has been inited, skip.");
        return HLC_OK;
    }

    g_socketMgr.capacity = fdCap;
    g_socketMgr.table = (Socket**)malloc(fdCap * sizeof(Socket*));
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
    Socket *sock = g_socketMgr.table[fd];
    if (sock == NULL) {
        return ret;
    }

    LOCK_GUARD(sock->lock);
    HLC_LOG_INFO("hlc_close, fd=%d, sock_type=%d, sock_refCount=%d", fd, sock->type, sock->refCount);
    sock->refCount--;
    if (sock->refCount > 0) {
        g_socketMgr.table[fd] = NULL;
        DestroyFdStats(fd);
        return ret;
    }

    if (sock->type == SOCKET_TYPE_EPOLL) {
        EpollSocket *epSocket = (EpollSocket*)g_socketMgr.table[fd];
        // 2. 等待所有尝试获取锁的操作退出
        ATOMIC_STORE(epSocket->ep.quit, true);
        while (ATOMIC_LOAD(epSocket->ep.cnt) > 0) {
            usleep(WAIT_UNLOCK_TIME_US);
        }
        g_socketMgr.table[fd] = NULL;
        EpollListDestroy(epSocket->ep.rdllist);
        EpollListDestroy(epSocket->ep.waitList);
        FREE_PTR(epSocket);
        hlc_nic_close(fd);
        return HLC_OK;
    }

    if (sock->type == SOCKET_TYPE_UDP) {
        ret = UdpClose(GET_UDP_SOCKET(sock));
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to close udp socket.");
        }
        hlc_nic_close(fd);
    } else {
        ret = TcpSocketClose(GET_TCP_SOCKET(sock));
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to close tcp socket.");
        }
        hlc_nic_close(fd);
    }
    g_socketMgr.table[fd] = NULL;
    DestroyFdStats(fd);
    return ret;
}