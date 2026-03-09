/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/epoll.h>
#include "common.h"
#include "hlc_config.h"
#include "log.h"
#include "mpa_epoll.h"
#include "tcp_mgr.h"
#include "udp_mgr.h"
#include "ubr_trx.h"
#include "socket_mgr.h"

SocketMgr g_socketMgr = {NULL, 0};
RETURN_CODE(*g_beforeSocketClose)(int) = NULL;
RETURN_CODE(*g_afterSocketClose)(int) = NULL;
RETURN_CODE(*g_afterUdpClose)(const char *, int) = NULL;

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
        if (g_socketMgr.table[i]->type == SOCKET_TYPE_EPOLL) {
            close((int)i);
        } else {
            free(g_socketMgr.table[i]);
            g_socketMgr.table[i] = NULL;
        }
    }

    free(g_socketMgr.table);
    g_socketMgr.capacity = 0;
    g_socketMgr.table = NULL;
}