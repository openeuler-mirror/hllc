/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include "common.h"
#include "log.h"
#include "ip_utils.h"
#include "hlc_config.h"
#include "socket_mgr.h"
#include "udp_mgr.h"
#include "sock_dispatcher.h"
#include "port_mgr.h"

RETURN_CODE MemcpyForAddr(Socket *sock, struct sockaddr_in *addrIn)
{
    int ret = memcpy_s(&sock->localAddr, sizeof(sock->localAddr), addrIn, sizeof(*addrIn));
    if (ret != 0) {
        HLC_LOG_ERROR("memcpy_s in bind failed, ret=%d.", ret);
        return HLC_ERR;
    }
    HLC_LOG_INFO("Bind port %d success.", ntohs(addrIn->sin_port));
    return HLC_OK;
}

static RETURN_CODE BindTcpPort(int fd, Socket *sock, struct sockaddr_in *addrIn)
{
    // 指定port
    if (addrIn->sin_port != htons(0)) {
        int ret = hlc_nic_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            HLC_LOG_ERROR("Port:%d has been taken (fd=%d).", ntohs(addrIn->sin_port), fd);
            return HLC_ERR;
        }
        return MemcpyForAddr(sock, addrIn);
    }
    // 未指定port，自动分配
    uint32_t minPort = g_hlcConfig->minRandomPort;
    uint32_t maxPort = g_hlcConfig->maxRandomPort;
    for (uint32_t port = minPort; port <= maxPort; port++) {
        addrIn->sin_port = htons((uint16_t)port);
        int ret = hlc_nic_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            continue;
        }
        return MemcpyForAddr(sock, addrIn);
    }
    HLC_LOG_ERROR("No available port for binding (fd=%d).", fd);
    errno = EADDRINUSE;
    return MPA_PORT_FULL;
}

static RETURN_CODE PreUdpListen(Socket *sock, struct sockaddr_in *addrIn)
{
    int ret = memcpy_s(&sock->localAddr, sizeof(sock->localAddr), addrIn, sizeof(*addrIn));
    struct sockaddr temp = {0};
    if (ret != 0) {
        HLC_LOG_ERROR("memcpy_s in bind failed, ret=%d", ret);
        return HLC_ERR;
    }
    ret = HlcUdpListen(GET_UDP_SOCKET(sock));
    if (ret < 0) {
        sock->localAddr = temp;
        return ret;
    }
    return ret;
}

static RETURN_CODE BindUdpPort(int fd, Socket *sock, struct sockaddr_in *addrIn)
{
    int ret = HLC_OK;
    struct sockaddr temp = {0};
    // 指定port
    if (addrIn->sin_port != htons(0)) {
        if (PreUdpListen(sock, addrIn) != HLC_OK) {
            return HLC_ERR;
        }
        ret = hlc_nic_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            HLC_LOG_ERROR("Port:%d has been taken (fd=%d).", ntohs(addrIn->sin_port), fd);
            DeleteTimerSafe((GET_UDP_SOCKET(sock))->listenerTimerFd);
            CloseUdpSocketListener(GET_UDP_SOCKET(sock));
            sock->localAddr = temp;
            return HLC_ERR;
        }
        HLC_LOG_INFO("Bind port %d success.", ntohs(addrIn->sin_port));
        return HLC_OK;
    }
    // 未指定port，自动分配
    uint32_t minPort = g_hlcConfig->minRandomPort;
    uint32_t maxPort = g_hlcConfig->maxRandomPort;
    for (uint32_t port = minPort; port <= maxPort; port++) {
        addrIn->sin_port = htons((uint16_t)port);
        if (PreUdpListen(sock, addrIn) != HLC_OK) {
            continue;
        }
        ret = hlc_nic_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            DeleteTimerSafe((GET_UDP_SOCKET(sock))->listenerTimerFd);
            CloseUdpSocketListener(GET_UDP_SOCKET(sock));
            sock->localAddr = temp;
            continue;
        }
        HLC_LOG_INFO("Bind port %d success.", ntohs(addrIn->sin_port));
        return HLC_OK;
    }
    HLC_LOG_ERROR("No available port for binding (fd=%d).", fd);
    errno = EADDRINUSE;
    return MPA_PORT_FULL;
}

RETURN_CODE BindAddrToSocket(Socket *sock, struct sockaddr addr)
{
    char *configIP = g_hlcConfig->ip;
    struct sockaddr_in *addrIn = (struct sockaddr_in*)(&addr);
    int fd = sock->fd;
    addrIn->sin_family = AF_INET;
    // 默认ip地址
    if (addrIn->sin_addr.s_addr == htonl(INADDR_ANY)) {
        int rc = inet_pton(AF_INET, configIP, &addrIn->sin_addr); // ip从配置文件中获取
        if (UNLIKELY(rc != 1)) {
            HLC_LOG_ERROR("Invalid config ip address. ip=%s, rc=%d.", configIP, rc);
            return HLC_ERR;
        }
    }

    if (sock->type == SOCKET_TYPE_UDP) {
        return BindUdpPort(fd, sock, addrIn);
    }
    return BindTcpPort(fd, sock, addrIn);
}