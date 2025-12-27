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
#include "port_mgr.h"

RETURN_CODE MemcpyForAddr(int fd, Socket *sock, struct sockaddr_in *addrIn)
{
    int ret = memcpy_s(&sock->localAddr, sizeof(sock->localAddr), addrIn, sizeof(*addrIn));
    if (ret != 0) {
        HLC_LOG_ERROR("memcpy_s in auto-bind failed, ret=%d", ret);
        sys_close(fd);
        return HLC_ERR;
    }
    HLC_LOG_INFO("Auto bind port %d success\n", ntohs(addrIn->sin_port));
    return HLC_OK;
}

RETURN_CODE BindAddrToSocket(Socket *sock, struct sockaddr addr)
{
    char *configIP = g_hlcConfig->ip;
    struct sockaddr_in *addrIn = (struct sockaddr_in*)(&addr);
    int fd = sock->fd;
    addrIn->sin_family = AF_INET;
    // 默认ip地址
    if (addrIn->sin_addr.s_addr == htonl(INADDR_ANY)) {
        inet_pton(AF_INET, configIP, &addrIn->sin_addr); // ip从配置文件中获取
    }
    // 指定port
    if (addrIn->sin_port != htons(0)) {
        int ret = sys_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            HLC_LOG_ERROR("Port:%d has been taken (fd=%d).", ntohs(addrIn->sin_port), fd);
            return HLC_ERR;
        }
        return MemcpyForAddr(fd, sock, addrIn);
    }
    // 未指定port，自动分配
    for (uint16_t port = (uint16_t)g_hlcConfig->hlcMinPort; port <= (uint16_t)g_hlcConfig->hlcMaxPort; port++) {
        addrIn->sin_port = htons(port);
        int ret = sys_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            continue;
        }
        return MemcpyForAddr(fd, sock, addrIn);
    }
    HLC_LOG_ERROR("No available port for binding (fd=%d).", fd);
    errno = EADDRINUSE;
    return MPA_PORT_FULL;
}