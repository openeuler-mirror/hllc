/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: port map的操作实现文件
* Created: 2025/10/18
*/
#include <pthread.h>
#include "thread_lock.h"
#include "hlc_config.h"
#include "socket_def.h"
#include "port_map_def.h"
#include "port_map_op.h"
PortMap *g_portMap = NULL;
static pthread_mutex_t g_mapLock = PTHREAD_MUTEX_INITIALIZER;
RETURN_CODE PortMapInit(void)
{
    if (g_portMap != NULL) {
        HLC_LOG_WARN("Port Map is already inited");
        return HLC_OK;
    }

    g_portMap = (PortMap *)calloc(1, sizeof(PortMap));
    if (g_portMap == NULL) {
        HLC_LOG_ERROR("Failed to alloc mem for port map. errno=%d", errno);
        return HLC_ERR;
    }

    g_portMap->tcpMap = (uint8_t *)calloc(g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1, sizeof(uint8_t));
    if (g_portMap->tcpMap  == NULL) {
        HLC_LOG_ERROR("Failed to alloc mem for port map inner struct. errno=%d", errno);
        FREE_PTR(g_portMap);
        return HLC_ERR;
    }

    g_portMap->udpMap = (uint8_t *)calloc(g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1, sizeof(uint8_t));
    if (g_portMap->udpMap == NULL) {
        HLC_LOG_ERROR("Failed to alloc mem for port map inner struct. errno=%d", errno);
        FREE_PTR(g_portMap->tcpMap);
        FREE_PTR(g_portMap);
        return HLC_ERR;
    }

    g_portMap->capacity = g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1;

    return HLC_OK;
}

void PortMapDestroy(void)
{
    LOCK_GUARD(g_mapLock);
    if (g_portMap == NULL) {
        HLC_LOG_WARN("PortMap is already destroyed.");
        return;
    }

    FREE_PTR(g_portMap->tcpMap);
    FREE_PTR(g_portMap->udpMap);
    g_portMap->capacity = 0;
    
    FREE_PTR(g_portMap);
}

RETURN_CODE GetAvailablePort(uint16_t *port, SOCKET_TYPE sockType)
{
    uint8_t *realMap = NULL;
    if (sockType == SOCKET_TYPE_UDP) {
        realMap = g_portMap->udpMap;
    } else if (sockType == SOCKET_TYPE_TCP) {
        realMap = g_portMap->tcpMap;
    } else {
        HLC_LOG_ERROR("Unsupported socket type.");
        return HLC_ERR;
    }

    LOCK_GUARD(g_mapLock);
    for (uint16_t i = 0; i < g_portMap->capacity; i++) {
        if (realMap[i] == 0) {
            *port = i + (uint16_t)g_hlcConfig->hlcMinPort;
            realMap[i] = 1;
            return HLC_OK;
        }
    }

    return MPA_PORT_FULL;
}

RETURN_CODE ReleasePort(const uint16_t realPort, SOCKET_TYPE sockType)
{
    if (UNLIKELY(realPort < (uint16_t)g_hlcConfig->hlcMinPort || realPort > (uint16_t)g_hlcConfig->hlcMaxPort)) {
        return MPA_PORT_OUTRANGE;
    }
    uint8_t *realMap = NULL;
    if (sockType == SOCKET_TYPE_UDP) {
        realMap = g_portMap->udpMap;
    } else if (sockType == SOCKET_TYPE_TCP) {
        realMap = g_portMap->tcpMap;
    } else {
        HLC_LOG_ERROR("Unsupported socket type.");
        return HLC_ERR;
    }

    LOCK_GUARD(g_mapLock);
    realMap[realPort - (uint16_t)g_hlcConfig->hlcMinPort] = 0;
    return HLC_OK;
}

RETURN_CODE TakePort(const uint16_t realPort, SOCKET_TYPE sockType)
{
    if (UNLIKELY(realPort < (uint16_t)g_hlcConfig->hlcMinPort || realPort > (uint16_t)g_hlcConfig->hlcMaxPort)) {
        return MPA_PORT_OUTRANGE;
    }
    uint8_t *realMap = NULL;
    if (sockType == SOCKET_TYPE_UDP) {
        realMap = g_portMap->udpMap;
    } else if (sockType == SOCKET_TYPE_TCP) {
        realMap = g_portMap->tcpMap;
    } else {
        HLC_LOG_ERROR("Unsupported socket type.");
        return HLC_ERR;
    }

    LOCK_GUARD(g_mapLock);
    uint16_t index = realPort - (uint16_t)g_hlcConfig->hlcMinPort;

    if (realMap[index] == 1) {
        return MPA_PORT_TAKEN;
    }

    realMap[index] = 1;
    return HLC_OK;
}