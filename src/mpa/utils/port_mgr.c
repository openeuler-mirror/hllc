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

static RETURN_CODE PreTcpListen(Socket *sock, struct sockaddr_in *addrIn)
{
    int ret = memcpy_s(&sock->localAddr, sizeof(sock->localAddr), addrIn, sizeof(*addrIn));
    struct sockaddr temp = {0};
    if (ret != 0) {
        HLC_LOG_ERROR("memcpy_s in bind failed, ret=%d", ret);
        return HLC_ERR;
    }
    char ipStr[INET_ADDRSTRLEN] = {0};
    if (inet_ntop(AF_INET, &addrIn->sin_addr, ipStr, sizeof(ipStr)) == NULL) {
        sock->localAddr = temp;
        HLC_LOG_ERROR("Pre Tcp listen, inet_ntop failed, errno=%d.", errno);
        return HLC_ERR;
    }
    char listenerName[SHM_MAX_NAME_BUFF_LEN] = {0};
    if (snprintf_s(listenerName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s:%hu",
        ipStr, ntohs(addrIn->sin_port)) < 0) {
        sock->localAddr = temp;
        HLC_LOG_ERROR("Pre Tcp listen, format listener name failed.");
        return HLC_ERR;
    }
    UbrListener *listener = UbrListenerCreate(listenerName, (uint32_t)sock->fd);
    if (listener == NULL) {
        sock->localAddr = temp;
        HLC_LOG_ERROR("Pre Tcp listen failed, port=%d has been reserved (fd=%d).", ntohs(addrIn->sin_port), sock->fd);
        return HLC_ERR;
    }
    // 探测成功说明该端口在UBS层可用，销毁探路listener避免残留，不影响后续真正的listen/connect
    (void)UbrListenerDestroy(listener);
    return HLC_OK;
}

static RETURN_CODE PreTcpClient(Socket *sock, struct sockaddr_in *addrIn)
{
    // 探测本端ip:port对应的client共享内存(_C)是否已被占用，冲突则本端connect会创建失败报EADDRINUSE
    char ipStr[INET_ADDRSTRLEN] = {0};
    if (inet_ntop(AF_INET, &addrIn->sin_addr, ipStr, sizeof(ipStr)) == NULL) {
        HLC_LOG_ERROR("Pre Tcp client, inet_ntop failed, errno=%d.", errno);
        return HLC_ERR;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    if (snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s:%hu",
        ipStr, ntohs(addrIn->sin_port)) < 0) {
        HLC_LOG_ERROR("Pre Tcp client, format client name failed.");
        return HLC_ERR;
    }
    SHM shm = {0};
    if (snprintf_s(shm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s_%s",
        SHM_NAME_PREFIX, clientName, CLIENT_SHM_NAME_SUFFIX) < 0) {
        HLC_LOG_ERROR("Pre Tcp client, format client shm name failed.");
        return HLC_ERR;
    }
    shm.len = (size_t)(g_hlcConfig->dataQueueSize) * MB_TO_BYTE;
    shm.fd = (uint32_t)sock->fd;
    RETURN_CODE rc = ShmLocalCalloc(&shm);
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("Pre Tcp client failed, port=%d client shm has been reserved, ret=%d (fd=%d).",
            ntohs(addrIn->sin_port), rc, sock->fd);
        return HLC_ERR;
    }
    // 探测成功说明该端口_C在UBS层可用，销毁探测shm避免残留，不影响后续真正的connect
    rc = ShmLocalFree(&shm);
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("Pre Tcp client, free probe shm failed, ret=%d (fd=%d).", rc, sock->fd);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE BindTcpPort(int fd, Socket *sock, struct sockaddr_in *addrIn)
{
    struct sockaddr temp = {0};
    // 指定port
    if (addrIn->sin_port != htons(0)) {
        if (PreTcpListen(sock, addrIn) != HLC_OK) {
            return HLC_ERR;
        }
        int ret = hlc_nic_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            HLC_LOG_ERROR("Port:%d has been taken (fd=%d).", ntohs(addrIn->sin_port), fd);
            sock->localAddr = temp;
            return HLC_ERR;
        }
        return MemcpyForAddr(sock, addrIn);
    }
    // 未指定port，自动分配
    /* 循环变量用 uint32_t：maxPort 允许取 MAX_PORT(65535)，uint16_t 在此处 ++ 会回绕成 0 导致死循环 */
    for (uint32_t port = g_hlcConfig->randomPort.minPort;
        port <= g_hlcConfig->randomPort.maxPort; port++) {
        addrIn->sin_port = htons((uint16_t)port);
        if (PreTcpListen(sock, addrIn) != HLC_OK) {
            continue;
        }
        if (PreTcpClient(sock, addrIn) != HLC_OK) { // 本端_C名已被占用，跳过该端口，避免connect时EADDRINUSE
            continue;
        }
        int ret = hlc_nic_bind(fd, (struct sockaddr *)addrIn, sizeof(*addrIn));
        if (ret < 0) {
            sock->localAddr = temp;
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