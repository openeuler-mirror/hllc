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
#include "ubr_trx.h"
#include "socket_mgr.h"

SocketMgr g_socketMgr = {NULL, 0};
PortMap g_portMap = {NULL, 0};
RETURN_CODE(*g_BeforeTcpClose)(int) = NULL;
RETURN_CODE(*g_AfterTcpClose)(int) = NULL;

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

    uint32_t portCap = g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1;
    if (g_portMap.map != NULL) {
        HLC_LOG_INFO("PortMap: portMap has been inited, skip.");
        return HLC_OK;
    }

    g_portMap.capacity = portCap;
    // 全部初始化为0，可以用calloc
    g_portMap.map = (uint8_t*)calloc(portCap, sizeof(uint8_t));
    if (g_portMap.map == NULL) {
        HLC_LOG_ERROR("PortMap: init portMap failed, malloc map memory failed.");
        free(g_socketMgr.table);
        g_socketMgr.table = NULL;
        return HLC_ERR;
    }

    g_BeforeTcpClose = BeforeTcpSocketClose;
    g_AfterTcpClose = AfterTcpSocketClose;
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

    g_portMap.capacity = 0;
    if (g_portMap.map == NULL) {
        HLC_LOG_INFO("PortMap: portMap had been destroyed.");
        return;
    }

    free(g_portMap.map);
    g_portMap.map = NULL;
}