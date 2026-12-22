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
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "securec.h"
#include "hlc_config.h"
#include "common.h"
#include "ubr_trx.h"
#include "ip_utils.h"
#include "ubr_listener.h"
#include "timer_mgr.h"
#include "validation_utils.h"
#include "ubr_listener.h"
#include "udp_utils.h"
#include "udp_ucast.h"

STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr);
STATIC RETURN_CODE FindTrxWait(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr);
STATIC uint32_t UnicastConstructShmName(const struct sockaddr_in *localAddr, const struct sockaddr_in *remoteAddr,
    const char *remoteIpHex, const char *localIp, char *memName);
STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx);

STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr)
{
    if (UNLIKELY(udpSock == NULL || udpSock->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_WARN("Find trx fail, the Socket is already closing or closed. fd=%d, errno=%d",
            udpSock == NULL ? -1 : udpSock->sock.fd, errno);
        return HLC_ERR;
    }
    UdpTrxComponent *component = GetTrxComponent(udpSock, addr);
    if (UNLIKELY(component == NULL)) {
        HLC_LOG_ERROR("Failed to get component. fd=%d.", udpSock->sock.fd);
        return HLC_ERR;
    }
    if (component->trxlist == NULL) {
        return MPA_UDP_NO_TRX;
    }
    if (IsMulticastAddr(addr)) {
        for (uint32_t i = 0; i < MAX_NODE_NUM; i++) {
            UbrTrx *trx = __atomic_load_n(&component->trxlist[i], __ATOMIC_ACQUIRE);
            if (trx != NULL) {
                *trxPtr = trx;
                return HLC_OK;
            }
        }
        return MPA_UDP_NO_TRX;
    }
    if (component->trxlist[0] == NULL) {
        return MPA_UDP_NO_TRX;
    }
    *trxPtr = component->trxlist[0];
    return HLC_OK;
}

STATIC RETURN_CODE FindTrxWait(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr)
{
    RETURN_CODE ret = FindTrx(udpSock, addr, trxPtr);
    if (!IsMulticastAddr(addr)) {
        return ret;
    }

    uint32_t timeout = (g_hlcConfig == NULL) ? 0U : g_hlcConfig->connectTimeout;
    uint64_t startTime = GetCurNanoSeconds();
    while (ret == MPA_UDP_NO_TRX) {
        if (timeout == 0 || HasTimedOut(startTime, timeout) != HLC_OK) {
            break;
        }
        ret = FindTrx(udpSock, addr, trxPtr);
    }
    return ret;
}

RETURN_CODE AddTrxNormal(UdpTrxComponent *component, UbrTrx *trx, const struct sockaddr *addr)
{
    if (component->trxlist != NULL) {
        HLC_LOG_WARN("Ip conflict. Cannot accept a trx with same ip addr.");
        return HLC_OK;
    }
    component->trxlist = (UbrTrx **)calloc(1, sizeof(UbrTrx *));
    if (component->trxlist == NULL) {
        HLC_LOG_ERROR("Failed to allocate space for normal trx list. errno=%d.", errno);
        return HLC_ERR;
    }
    component->type = UDP_TRX_TYPE_NORMAL;
    component->isMulticastJoined = 0;
    component->trxlist[0] = trx;
    if (memcmp(&((const struct sockaddr_in *)addr)->sin_addr,
        &((const struct sockaddr_in *)&((Socket *)trx->callbackArgs)->localAddr)->sin_addr,
        sizeof(((const struct sockaddr_in *)addr)->sin_addr)) == 0) {
        trx->isLocal = 1;
    }
    return HLC_OK;
}

STATIC uint32_t UnicastConstructShmName(const struct sockaddr_in *localAddr, const struct sockaddr_in *remoteAddr,
    const char *remoteIpHex, const char *localIp, char *memName)
{
    /* 需要约定把内存名由小ip_大ip的形式构造，以防trx重复创建 */
    int err = -1;
    uint32_t shmNameFlag = 0;
    int64_t offset = IPV4Offset(localAddr->sin_addr.s_addr, remoteAddr->sin_addr.s_addr);
    uint16_t localPort = ntohs(localAddr->sin_port);
    uint16_t remotePort = ntohs(remoteAddr->sin_port);
    if (offset == 0) {
        shmNameFlag |= UDP_SHM_LOCAL_CONNECT;
        shmNameFlag |= (localPort < remotePort) ? UDP_SHM_LOCAL_REMOTE : UDP_SHM_REMOTE_LOCAL;
        err = ((shmNameFlag & UDP_SHM_REMOTE_LOCAL) == 0) ?
            sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%s", localIp, remoteIpHex) :
            sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%s", remoteIpHex, localIp);
    } else if (offset > 0) {
        err = sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%s", localIp, remoteIpHex);
    } else {
        shmNameFlag |= UDP_SHM_REMOTE_LOCAL;
        err = sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%s", remoteIpHex, localIp);
    }
    if (err <= 0) {
        HLC_LOG_ERROR("Failed concate localname. remoteIp = %s.", remoteIpHex);
        return UINT32_MAX;
    }
    return shmNameFlag;
}

STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx)
{
    if (UNLIKELY(udpSock == NULL || udpSock->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_ERROR("Request new connect fail, the Socket is already closing or closed. fd=%d, errno=%d",
            udpSock == NULL ? -1 : udpSock->sock.fd, errno);
        return HLC_ERR;
    }
    char remoteIpHex[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr(addr, remoteIpHex, MAX_IP_PORT_STR_LEN);

    /* 用于构造_c _s内存的共享内存名 */
    char memName[SHM_MAX_NAME_LEN] = {0};
    char localIp[MAX_IP_PORT_STR_LEN] = {0};
    SockAddr2IpHexStr(&udpSock->sock.localAddr, localIp, MAX_IP_PORT_STR_LEN);
    const struct sockaddr_in *localAddr = (const struct sockaddr_in *)&udpSock->sock.localAddr;
    const struct sockaddr_in *remoteAddr = (const struct sockaddr_in *)addr;
    uint32_t shmNameFlag = UnicastConstructShmName(localAddr, remoteAddr, remoteIpHex, localIp, memName);
    if (shmNameFlag == UINT32_MAX) {
        return HLC_ERR;
    }

    shmNameFlag |= IsPortReuse(udpSock, localAddr, 1) ? UDP_SHM_LOCAL_REUSE : 0;
    shmNameFlag |= IsPortReuse(udpSock, remoteAddr, 0) ? UDP_SHM_REMOTE_REUSE : 0;

    /* 当尝试connect 不存在的listener时，预期会返错而不是coredump */
    RETURN_CODE ret = UdpTrxConnect(udpSock, remoteIpHex, memName, sockTrx, shmNameFlag);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_WARN("Failed to connect server. ret=%d.", ret);
        return MPA_UDP_UBR_CONNECT_FAIL;
    }

    ret = AddTrx(udpSock, addr, *sockTrx, MP_IS_NOT_MULTICAST_TRX);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Failed to add the connection. fd=%d, ip=%s.", udpSock->sock.fd, remoteIpHex);
        UbrTrxClose(*sockTrx);
        return HLC_ERR;
    }

    return HLC_OK;
}

RETURN_CODE CreateListener(UdpSocket * const sock)
{
    char ipStr[SHM_MAX_NAME_BUFF_LEN];
    char listenerName[SHM_MAX_NAME_BUFF_LEN];
    /* 将bind的地址转换为ip:port的字符串 */
    SockAddr2IpHexStr(&sock->sock.localAddr, ipStr, SHM_MAX_NAME_BUFF_LEN);
    UbrListener *listener = NULL;
    if (IsPortReuse(sock, ((const struct sockaddr_in*)&sock->sock.localAddr), 1)) {
        for (uint32_t i = 1; i <= g_hlcConfig->reuseTimes; i++) {
            int result = snprintf_s(listenerName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%u", ipStr, i);
            if (UNLIKELY(result < 0)) {
                HLC_LOG_ERROR("Copy listener shared memory name failed, ret=%d.", result);
                continue;
            }
            listener = UbrListenerCreate(listenerName, (const uint32_t)sock->sock.fd);
            if (listener == NULL) {
                continue;
            }
            sock->reuseIndex = i;
            break;
        }
    } else {
        listener = UbrListenerCreate(ipStr, (const uint32_t)sock->sock.fd);
    }

    if (listener == NULL) {
        HLC_LOG_ERROR("Failed to create listener for socket fd=%d.", sock->sock.fd);
        return HLC_ERR;
    }
    sock->listener = listener;

    return HLC_OK;
}

RETURN_CODE StartAcceptTimer(UdpSocket *sock)
{
    struct itimerspec time = {
        .it_interval = {.tv_sec = 0, .tv_nsec = ACCEPT_INTERVAL_NS},
        .it_value = {.tv_sec = 0, .tv_nsec = ACCEPT_INTERVAL_NS}
    };

    int32_t timerFd = TimerStart(&time, AcceptNewConnection, (void *)sock, NULL);
    if (timerFd < 0) {
        HLC_LOG_ERROR("Failed to start accept timer. errno=%d, fd=%d.", errno, sock->sock.fd);
        return HLC_ERR;
    }
    sock->listenerTimerFd = (uint32_t)timerFd;
    return HLC_OK;
}

void *AcceptNewConnection(void *args)
{
    UdpSocket *udpSock = (UdpSocket *)args;
    RETURN_CODE ret = TryAccept(udpSock->listener, udpSock, ACCEPT_RETRY, MP_IS_NOT_MULTICAST_TRX);
    if (ret == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to accept a connection after %d tries.", ACCEPT_RETRY);
    } else if (ret == HLC_ERR) {
        HLC_LOG_ERROR("Internal error when accept a new connection, fd=%d.", udpSock->sock.fd);
        return NULL;
    }
    return NULL;
}

RETURN_CODE FillRemoteIpToRdlist(UdpSocket *sock, UdpTrxRdlist *rdlist)
{   
    // 校验port以及ip均在配置范围内，避免下溢/上溢成越界索引
    uint16_t realPort = ntohs(((const struct sockaddr_in *)&sock->sock.remoteAddr)->sin_port);
    if (UNLIKELY(g_hlcConfig == NULL || g_hlcConfig->udpPortMapping == NULL ||
        g_hlcConfig->udpPortMapping[realPort] >= sock->trxTable.portRangeSize)) {
        HLC_LOG_ERROR("Remote port %u is out of range.", (uint32_t)realPort);
        return HLC_ERR;
    }
    int64_t ipOffset = IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr,
        ((const struct sockaddr_in *)&sock->sock.remoteAddr)->sin_addr.s_addr);
    if (UNLIKELY(ipOffset < 0 || (uint64_t)ipOffset >= sock->trxTable.ipAddrRangeSize)) {
        HLC_LOG_ERROR("Remote ip is out of range.");
        return HLC_ERR;
    }
    uint32_t portIndex = g_hlcConfig->udpPortMapping[realPort];
    uint32_t ipIndex = (uint32_t)ipOffset;
    return FillRdList(ipIndex, portIndex, sock, rdlist);
}

ssize_t UnicastSendmsg(UdpSocket *sock, const struct sockaddr *destAddr,
    const struct iovec *iov, int iovcnt, ssize_t totalSize)
{
    UbrTrx *sockTrx = NULL;
    RETURN_CODE ret = FindTrxWait(sock, destAddr, &sockTrx);
    if (UNLIKELY(ret == MPA_UDP_NO_TRX)) {
        HLC_LOG_WARN("Failed to find exist trx. Request a connection now.");
        ret = RequestNewConnection(sock, destAddr, &sockTrx);
        if (ret == MPA_UDP_UBR_CONNECT_FAIL) {
            HLC_LOG_WARN("Failed to add connection to udp socket. Package dropped. ret=%d.", ret);
            return totalSize;
        } else if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to request new connection due internal error. ret=%d.", ret);
            errno = EINVAL;
            return -1;
        }
    } else if (ret != HLC_OK) {
        HLC_LOG_ERROR("Error occured when finding trx, fd=%d.", sock->sock.fd);
        errno = EINVAL;
        return -1;
    }

    ssize_t sendSize = UbrTrxSendmsg(sockTrx, iov, iovcnt);
    if (sendSize == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to send the message. Dataq is probably full. Package dropped. ret=%ld", sendSize);
        return totalSize;
    }
    if (UNLIKELY(sendSize < 0)) {
        HLC_LOG_ERROR("Failed to send the message. ret=%ld, fd=%d.", sendSize, sock->sock.fd);
        return -1;
    }
    return sendSize;
}

ssize_t UnicastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen)
{
    UNREFERENCE_PARAM(flags);
    UNREFERENCE_PARAM(addrLen);
    if (sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING) {
        errno = EBADF;
        HLC_LOG_ERROR("Unicast send to fail ,socket is not open or is closing, fd=%d, errno=%d.",
            sock == NULL ? -1 : sock->sock.fd, errno);
        return HLC_ERR;
    }
    UbrTrx *sockTrx = NULL;

    int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr,
        ((const struct sockaddr_in *)destAddr)->sin_addr.s_addr);
    if (ipRangeIndex < 0 || ipRangeIndex >= g_hlcConfig->udpRemoteIpRangeSize) {
        errno = EINVAL;
        HLC_LOG_ERROR("Remote ip need to be in range of min_remote_ip '%s' and max_remote_ip '%s'.",
            g_hlcConfig->minRemoteIp.ip, g_hlcConfig->maxRemoteIp.ip);
        return -1;
    }

    RETURN_CODE ret = FindTrxWait(sock, destAddr, &sockTrx);
    if (UNLIKELY(ret == MPA_UDP_NO_TRX)) {
        HLC_LOG_WARN("Failed to find exist trx. Request a connection now.");
        ret = RequestNewConnection(sock, destAddr, &sockTrx);
        if (ret == MPA_UDP_UBR_CONNECT_FAIL) {
            HLC_LOG_WARN("Failed to add connection to udp socket. Package dropped. ret=%d.", ret);
            return (ssize_t)size;
        } else if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to request new connection due internal error. ret=%d.", ret);
            errno = EINVAL;
            return -1;
        }
    } else if (ret != HLC_OK) {
        HLC_LOG_ERROR("Error occured when finding trx, fd=%d.", sock->sock.fd);
        errno = EINVAL;
        return -1;
    }

    int sendSize = UbrTrxSend(sockTrx, buf, (uint32_t)size);
    if (sendSize == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to send the message. Dataq is probably full. Package dropped. ret=%d", sendSize);
        return (ssize_t) size;
    }
    if (UNLIKELY(sendSize < 0)) {
        HLC_LOG_ERROR("Failed to send the message. ret=%d, fd=%d.", sendSize, sock->sock.fd);
        return -1;
    }

    return sendSize;
}
