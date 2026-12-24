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
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include "common.h"
#include "log.h"
#include "ip_utils.h"
#include "hlc_config.h"
#include "socket_mgr.h"
#include "udp_mgr.h"
#include "sock_dispatcher.h"
#include "shm_def.h"
#include "shm_mgr.h"
#include "ubr_listener.h"
#include "ubr_trx.h"
#include "port_mgr.h"

/* TCP 自动绑定端口游标：记录上次分配到的端口，下次从其后继续，避免每次从 minPort
 * 重新扫描导致刚释放的 ip_port 立刻被复用（其同名 _C/_S shm 可能仍在异步清理中）。 */
static AtomicInt g_nextTcpAutoBindPort = 0;

RETURN_CODE MemcpyForAddr(Socket *sock, struct sockaddr_in *addrIn)
{
    int ret = memcpy_s(&sock->localAddr, sizeof(sock->localAddr), addrIn, sizeof(*addrIn));
    if (ret != 0) {
        HLC_LOG_ERROR("memcpy_s in bind failed, ret=%d.", ret);
        return HLC_ERR;
    }
    HLC_LOG_INFO("Bind port %d success. fd=%d", ntohs(addrIn->sin_port), sock->fd);
    return HLC_OK;
}

static RETURN_CODE BindTcpPort(int fd, Socket *sock, struct sockaddr_in *addrIn)
{
    struct sockaddr temp = {0};
    // 指定port
    if (addrIn->sin_port != htons(0)) {
        int ret = hlc_nic_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            HLC_LOG_ERROR("Port:%d has been taken (fd=%d).", ntohs(addrIn->sin_port), fd);
            sock->localAddr = temp;
            return HLC_ERR;
        }
        return MemcpyForAddr(sock, addrIn);
    }
    // 未指定port，自动分配
    uint32_t minPort = g_hlcConfig->randomPort.minPort;
    uint32_t maxPort = g_hlcConfig->randomPort.maxPort;
    if (UNLIKELY(minPort > maxPort || maxPort > MAX_PORT)) {
        HLC_LOG_ERROR("Invalid random port range [%u, %u], fd=%d.", minPort, maxPort, fd);
        errno = EADDRINUSE;
        return MPA_PORT_FULL;
    }
    uint32_t portRangeSize = maxPort - minPort + 1;
    /* fetch_add 让并发 auto-bind 线程从不同偏移开始；成功后把游标推进到刚分配的端口。
     * 循环变量用 uint32_t：maxPort 允许取 MAX_PORT(65535)，uint16_t 在此处 ++ 会回绕成 0。 */
    uint32_t startOffset = (uint32_t)ATOMIC_ADD(g_nextTcpAutoBindPort, 1) % portRangeSize;
    for (uint32_t i = 0; i < portRangeSize; i++) {
        uint32_t port = minPort + (startOffset + i) % portRangeSize;
        addrIn->sin_port = htons((uint16_t)port);
        int ret = hlc_nic_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            sock->localAddr = temp;
            continue;
        }
        /* 下次从当前端口的下一个开始，避免同端口在清理窗口内被立即复用。 */
        ATOMIC_STORE(g_nextTcpAutoBindPort, (int)((port == maxPort) ? minPort : port + 1));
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
        HLC_LOG_INFO("Bind port %d success. fd=%d", ntohs(addrIn->sin_port), fd);
        return HLC_OK;
    }
    // 未指定port，自动分配
    /* 循环变量用 uint32_t：maxPort 允许取 MAX_PORT(65535)，uint16_t 在此处 ++ 会回绕成 0 导致死循环 */
    for (uint32_t port = g_hlcConfig->randomPort.minPort;
        port <= g_hlcConfig->randomPort.maxPort; port++) {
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
        HLC_LOG_INFO("Bind port %d success. fd=%d", ntohs(addrIn->sin_port), fd);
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