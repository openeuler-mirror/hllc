/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp mgr实现类
* Created: 2025/08/16
*/
#include <stdint.h>
#include <stdatomic.h>
#include <errno.h>
#include <string.h>
#include <time.h>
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
#include "latency_mgr.h"
#include "latency.h"
#include "statistics.h"
#include "udp_utils.h"
#include "udp_mcast.h"
#include "udp_ucast.h"
#include "udp_mgr.h"

#define UDP_SOCKET_BUSY_WAIT_US 1000

// 初始化UdpSocket内部数据结构
static RETURN_CODE InitUdpSocket(UdpSocket *sock, int fd, int domain, int sflag)
{
    if (sock == NULL) {
        HLC_LOG_ERROR("Udp socket ptr is NULL.");
        return HLC_ERR;
    }

    /* 通用socket字段赋值 */
    sock->sock.status = SOCKET_STATUS_CREATED;
    sock->sock.sflag = (uint32_t)sflag;
    sock->sock.type = SOCKET_TYPE_UDP;
    sock->sock.fd = fd;
    sock->sock.domain = domain;
    sock->sock.remoteAddrLen = 0;
    sock->sock.reuseFlag = 0;
    sock->multicastLoop = 1; // 默认开启组播回环
    sock->reuseIndex = 0;
    ((struct sockaddr_in *)&sock->sock.localAddr)->sin_family = AF_INET;
    (void)inet_pton(AF_INET, g_hlcConfig->ip, &((struct sockaddr_in *)&sock->sock.localAddr)->sin_addr);
    ((struct sockaddr_in *)&sock->sock.localAddr)->sin_port = 0;

    RETURN_CODE ret;
    /* UDP Socket字段赋值 */
    if ((ret = InitUdpSocketRdList(&sock->rdlist)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to Init udp socket rdlist.");
        return HLC_ERR;
    }

    if ((ret = InitUdpSocketRdList(&sock->epollRdList)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to Init udp socket epollRdList.");
        return HLC_ERR;
    }

    if ((ret = InitUdpSocketTrxTable(&sock->trxTable)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to Init udp socket trxTable.");
        return HLC_ERR;
    }
    if ((ret = InitUdpSocketConnectStatusTable(&sock->multitConnect)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to init udp multicast connect status table. ret=%d.", ret);
        return HLC_ERR;
    }
    if ((ret = CreateMulticastStatusTable()) != HLC_OK) {
        HLC_LOG_ERROR("Failed to create multicast status table. ret=%d", ret);
        return ret;
    }

    if ((ret = StartMulticastMapTimer()) != HLC_OK) {
        HLC_LOG_ERROR("Failed to create multicast map timer. ret=%d", ret);
        return ret;
    }

    if ((ret = InitReusePorts(sock->trxTable.portRangeSize)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to init udp reuse ports. ret=%d", ret);
        return ret;
    }

    return HLC_OK;
}

// 释放UdpSocket内部数据结构
static void DestroyUdpSocket(UdpSocket *sock)
{
    if (sock == NULL) { return; }

    DestroyUdpSocketRdlist(&sock->rdlist);
    DestroyUdpSocketRdlist(&sock->epollRdList);

    // 释放TrxTable, trxTable为成员不需要释放
    DestroyUdpSocketTrxTable(&sock->trxTable);

    // 销毁组播建链定时器
    DestroyUdpSocketMultitConnect(sock->multitConnect);
}

void UdpSocketFree(UdpSocket *sock)
{
    if (sock == NULL) { return; }

    DestroyUdpSocket(sock);
    FREE_PTR(sock);
}

RETURN_CODE UdpSocketCreate(Socket **out, int fd, int domain, int sflag)
{
    if (out == NULL) {
        HLC_LOG_ERROR("Output socket ptr is NULL.");
        return HLC_ERR;
    }
    *out = NULL; /* 初始化输出指针 */
    UdpSocket *sock = (UdpSocket*)calloc(1, sizeof(UdpSocket));
    if (sock == NULL) {
        HLC_LOG_ERROR("Allocate udp socket failed, errno=%d.", errno);
        return HLC_ERR;
    }

    if (InitUdpSocket(sock, fd, domain, sflag) != HLC_OK) {
        HLC_LOG_ERROR("Init udp socket failed.");
        // Destroy
        DestroyUdpSocket(sock);
        FREE_PTR(sock); // 清理udp socket;
        *out = NULL;
        return HLC_ERR;
    }

    /* 设置返回值 */
    *out = &(sock->sock);
    return HLC_OK;
}

RETURN_CODE UdpSocketConnect(UdpSocket *udpSock, const struct sockaddr *addr, socklen_t addrLen)
{
    int64_t offset = IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr,
        ((const struct sockaddr_in *)addr)->sin_addr.s_addr);
    int64_t offsetM = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr,
        ((const struct sockaddr_in *)addr)->sin_addr.s_addr);
    if ((offset < 0 || offset >= g_hlcConfig->udpRemoteIpRangeSize) &&
        (offsetM < 0 || offsetM >= g_hlcConfig->udpMulticastIpRangeSize)) {
        errno = EINVAL;
        HLC_LOG_ERROR("Remote ip is out of range.");
        return HLC_ERR;
    }

    uint16_t remotePort = ntohs(((const struct sockaddr_in *)addr)->sin_port);
    if (UNLIKELY(g_hlcConfig == NULL || g_hlcConfig->udpPortMapping == NULL ||
        g_hlcConfig->udpPortMapping[remotePort] >= udpSock->trxTable.portRangeSize)) {
        errno = EINVAL;
        HLC_LOG_ERROR("Remote port %u is out of range.", (uint32_t)remotePort);
        return HLC_ERR;
    }

    errno_t err = memcpy_s(&udpSock->sock.remoteAddr, sizeof(udpSock->sock.remoteAddr), addr, addrLen);
    if (UNLIKELY(err != EOK)) {
        HLC_LOG_ERROR("Failed to store addr to remote addr. errno=%d.", err);
        return HLC_ERR;
    }
    udpSock->sock.remoteAddrLen = addrLen;
    udpSock->connectedAddrSet = 1;
    return HLC_OK;
}

/*
 * 首次发送需要同步完成建链
 */
ssize_t UdpSocketSend(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags)
{
    return UdpSocketSendTo(udpSock, buf, size, flags, NULL, 0);
}

ssize_t UdpSocketSendTo(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen)
{
    if (UNLIKELY(udpSock == NULL)) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }

    if (UNLIKELY(size > UDP_MAX_PACK_SIZE)) {
        errno = EMSGSIZE;
        HLC_LOG_ERROR("The package size is too large, size=%lu, limit=%u. fd=%d", size, UDP_MAX_PACK_SIZE);
        return -1;
    }

    RETURN_CODE ret = UdpAutoBind(udpSock);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to auto bind ip+port. ret=%d, fd=%d", ret, udpSock->sock.fd);
        return ret;
    }

    const struct sockaddr *queryKey = GetValidAddress(udpSock, destAddr);
    if (queryKey == NULL) { return -1; }
    if (IsMulticastAddr(queryKey)) {
        ssize_t retSize = MulticastSendto(udpSock, buf, size, flags, queryKey, addrLen);
        return retSize;
    }

    return UnicastSendto(udpSock, buf, size, flags, queryKey, addrLen);
}

ssize_t UdpSocketRecv(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag)
{
    UNREFERENCE_PARAM(flag);

    return UdpSocketRecvfrom(udpSocket, buf, size, flag, NULL, 0);
}

ssize_t UdpSocketSendmsg(UdpSocket *udpSock, const struct msghdr *msg, int flags)
{
    UNREFERENCE_PARAM(flags);
    // msg_iovlen为size_t无符号类型，需避免“1 + msg_iovlen”在SIZE_MAX时回绕绕过检查
    if (UNLIKELY(msg->msg_iovlen >= MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("The iov len exceeds the max supported length. iovlen:%lu, MAX_SUPPORTED:%d",
            (unsigned long)msg->msg_iovlen, MAX_SUPPORTED_IOVEC_LEN);
        return HLC_ERR;
    }
    struct sockaddr *destAddr = msg->msg_name;

    struct iovec iov[MAX_SUPPORTED_IOVEC_LEN] = {0};
    size_t totalSize = 0;
    size_t iovIndex = 0;
    /* 目前该接口只适配了单一特殊场景，暂未考虑控制信息的存在
     * 后续需考虑iov[iovIndex].iov_base = msg->msg_control 的传输方式
     */
    for (; iovIndex < msg->msg_iovlen; iovIndex++) {
        iov[iovIndex].iov_base = msg->msg_iov[iovIndex].iov_base;
        iov[iovIndex].iov_len = msg->msg_iov[iovIndex].iov_len;
        if (UNLIKELY(msg->msg_iov[iovIndex].iov_len > SIZE_MAX - totalSize)) {
            HLC_LOG_ERROR("The total send size overflows when accumulating iov length. iovIndex:%u", iovIndex);
            return HLC_ERR;
        }
        totalSize += msg->msg_iov[iovIndex].iov_len;
    }

    if (UNLIKELY(totalSize > SSIZE_MAX)) {
        HLC_LOG_ERROR("The total send size exceeds SSIZE_MAX. totalSize:%lu", (unsigned long)totalSize);
        return HLC_ERR;
    }

    if (udpSock == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }

    const struct sockaddr *queryKey = GetValidAddress(udpSock, destAddr);
    if (queryKey == NULL) { return -1; }
    if (IsMulticastAddr(queryKey)) {
        return MulticastSendmsg(udpSock, queryKey, iov, (int)msg->msg_iovlen);
    }

    return UnicastSendmsg(udpSock, queryKey, iov, (int)msg->msg_iovlen, (ssize_t)totalSize);
}

ssize_t UdpSocketRecvmsg(UdpSocket *udpSock, struct msghdr *message, int flags)
{
    UNREFERENCE_PARAM(flags);
    if (udpSock == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }

    // msg_iovlen为size_t无符号类型，需避免“1 + msg_iovlen”在SIZE_MAX时回绕绕过检查
    if (UNLIKELY(message->msg_iovlen >= MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("The iov len exceeds the max supported length. iovlen:%lu, MAX_SUPPORTED:%d",
            (unsigned long)message->msg_iovlen, MAX_SUPPORTED_IOVEC_LEN);
        return HLC_ERR;
    }

    RETURN_CODE ret = UdpAutoBind(udpSock);
    if (ret != HLC_OK) {
        return -1;
    }

    uint64_t curVersion = 0;
    struct iovec iov[MAX_SUPPORTED_IOVEC_LEN] = {0};
    for (size_t iovIndex = 0; iovIndex < message->msg_iovlen; iovIndex++) {
        iov[iovIndex].iov_len = message->msg_iov[iovIndex].iov_len;
        iov[iovIndex].iov_base = message->msg_iov[iovIndex].iov_base;
    }

    while (1) {
        curVersion = ATOMIC_LOAD(udpSock->trxTable.version);
        if (curVersion == 0) {
            /*  还未进行第一次建链，无法接收消息, 默认阻塞，退避避免忙等空转 */
            HLC_LOG_WARN_LIMIT("There is no connection in socket fd=%d.", udpSock->sock.fd);
            if (udpSock->sock.sflag & O_NONBLOCK) {
                errno = EAGAIN;
                /* 非阻塞模式 */
                return -1;
            }
            usleep(UDP_SOCKET_BUSY_WAIT_US);
            continue;
        }
        if (curVersion != udpSock->trxTable.lastVersion) {
            if ((ret = ConstructRdList(udpSock, RD_NORMAL)) != HLC_OK) {
                HLC_LOG_ERROR("Failed to re-scan rd list. ret=%d", ret);
                return -1;
            }
            udpSock->trxTable.lastVersion = curVersion;
        }
        /*
            遗留考虑
            1. 考虑connect后pre-specified addr 如何使用后
            2. 考虑control msg 如何传递 （msg_controllen， msg_control）
        */
        ssize_t recvSize = FairRecvmsg(udpSock, iov, (int)message->msg_iovlen,
            message->msg_name, &message->msg_namelen);
        if (recvSize == MPA_UDP_OLD_RDLIST) {
            continue;
        }
        return recvSize;
    }
}

int UdpSocketSendmmsg(UdpSocket *udpSock, struct mmsghdr *msgvec, unsigned int vlen, int flags)
{
    int cnt = 0;
    for (uint32_t i = 0; i < vlen; ++i) {
        ssize_t sendMsgLen = UdpSocketSendmsg(udpSock, (const struct msghdr *)&(msgvec[i].msg_hdr), flags);
        msgvec[i].msg_len = (uint32_t) sendMsgLen;
        if (sendMsgLen < 0) {
            HLC_LOG_ERROR_LIMIT("UdpSocketSendmmsg failed, ret=%ld, socket fd=%d, msg idx=%u",
                sendMsgLen, udpSock->sock.fd, i);
            continue;
        }
        ++cnt;
    }
    return cnt > 0 ? cnt : HLC_ERR;
}

int UdpSocketRecvmmsg(UdpSocket *udpSock, struct mmsghdr *msgvec, unsigned int vlen,
    int flags, struct timespec *timeout)
{
    uint64_t endTime = 0;
    if (timeout != NULL) {
        if (timeout->tv_sec < 0 || timeout->tv_nsec < 0 || timeout->tv_nsec >= SEC_TO_NSEC) {
            errno = EINVAL;
            return -1;
        }
        uint64_t now = GetCurNanoSeconds();
        uint64_t nsec = (uint64_t)timeout->tv_nsec;
        uint64_t remain = UINT64_MAX - now;
        endTime = (nsec > remain || (uint64_t)timeout->tv_sec > (remain - nsec) / SEC_TO_NSEC)
                      ? UINT64_MAX
                      : now + (uint64_t)timeout->tv_sec * SEC_TO_NSEC + nsec;
    }
    int cnt = 0;
    for (uint32_t i = 0; i < vlen; ++i) {
        if (timeout != NULL && GetCurNanoSeconds() > endTime) {
            break;
        }
        ssize_t recvMsgLen = UdpSocketRecvmsg(udpSock, &(msgvec[i].msg_hdr), flags);
        msgvec[i].msg_len = (uint32_t)recvMsgLen;
        if (recvMsgLen < 0) {
            HLC_LOG_ERROR_LIMIT("UdpSocketRecvmmsg failed, ret=%ld, socket fd=%d, msg idx=%u, errno=%d",
                recvMsgLen, udpSock->sock.fd, i, errno);
            break;
        }
        msgvec[i].msg_len = (unsigned int)recvMsgLen;
        if (msgvec[i].msg_len == 0) {
        }
        ++cnt;
    }
    return cnt > 0 ? cnt : -1;
}

RETURN_CODE HlcUdpListen(UdpSocket *udpSocket)
{
    RETURN_CODE ret = HLC_ERR;
    if (udpSocket->listener == NULL) {
        if ((ret = CreateListener(udpSocket)) != HLC_OK) {
            return -1;
        }
    }

    if (udpSocket->listenerTimerFd == 0) {
        ret = StartAcceptTimer(udpSocket);
        if (ret == HLC_ERR) {
            return -1;
        }
    }
    return HLC_OK;
}

ssize_t UdpSocketRecvfrom(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag,
    struct sockaddr *srcAddr, socklen_t *addrLen)
{
    UNREFERENCE_PARAM(flag);
    if (udpSocket == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }
    RETURN_CODE ret = UdpAutoBind(udpSocket);
    if (ret != HLC_OK) {
        return -1;
    }
    uint64_t curVersion = 0;
scann:
    while ((curVersion = udpSocket->trxTable.version) == 0) {
        if (UNLIKELY(udpSocket == NULL || udpSocket->sock.status >= SOCKET_STATUS_CLOSING)) {
            errno = EBADF;
            HLC_LOG_ERROR("Udp recvfrom fail, socket fd=%d is null or closing, errno=%d.", udpSocket->sock.fd,
                udpSocket == NULL ? -1 : udpSocket->sock.fd, errno);
            return -1;
        }
        /*  还未进行第一次建链，无法接收消息, 默认阻塞，退避避免忙等空转 */
        HLC_LOG_WARN_LIMIT("There is no connection is sockect fd=%d.", udpSocket->sock.fd);
        usleep(UDP_SOCKET_BUSY_WAIT_US);
    }

    if (curVersion != udpSocket->trxTable.lastVersion) {
        ret = ConstructRdList(udpSocket, RD_NORMAL);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to re-scan rd list. ret=%d", ret);
            return HLC_ERR;
        }
        udpSocket->trxTable.lastVersion = curVersion;
    }

    ssize_t recvSize = FairRecv(udpSocket, buf, size, srcAddr, addrLen);
    if (UNLIKELY(recvSize == MPA_UDP_OLD_RDLIST)) {
        goto scann;
    }
    if (recvSize < 0) {
        HLC_LOG_ERROR("UbrTrx failed to receive message. ret = %ld, rdlist_version = %ld, errno = %d",
            recvSize, udpSocket->trxTable.version, errno);
        return -1;
    }
    return recvSize;
}

RETURN_CODE UdpSetSockOpt(UdpSocket * const udpSocket, int level, int optionName,
    const void *optionValue, socklen_t optionLen)
{
    UNREFERENCE_PARAM(optionLen);
    UNREFERENCE_PARAM(level);

    RETURN_CODE ret = HLC_OK;
    /* 目前只支持组播相关配置，加入组播域和退出组播域 */
    /* 上层需保证optioname的正确性 */
    if (optionName == IP_DROP_MEMBERSHIP) {
        ret = LeaveMulticastGroup(udpSocket, (const struct ip_mreq  *)optionValue);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to leave multicast group.");
            return ret;
        }
    } else if (optionName == IP_ADD_MEMBERSHIP) {
        ret = JoinMulticastGroup(udpSocket, (const struct ip_mreq  *)optionValue);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to join multicast group.");
            return ret;
        }
    } else if (optionName == SO_REUSEADDR) {
        int isReuseAddr = ((*(const int*)optionValue) == 1);
        udpSocket->sock.reuseFlag = isReuseAddr;
    } else if (optionName == IP_MULTICAST_LOOP) {
        if (UNLIKELY(optionValue == NULL || optionLen < (socklen_t)sizeof(int))) {
            HLC_LOG_ERROR("Failed to set IP_MULTICAST_LOOP, option_value or option_len is invalid. fd=%d",
                udpSocket->sock.fd);
            errno = EINVAL;
            return HLC_ERR;
        }
        udpSocket->multicastLoop = (*(const int *)optionValue) != 0 ? 1 : 0;
    }
    return HLC_OK;
}

void *UdpAsyncClearCallback(void *args)
{
    UdpSocket* udpSocket = (UdpSocket *)args;
    // 删除UdpSocket内部资源: rdlist, trxTable, MulticastTable
    DestroyUdpSocket(udpSocket);
    RETURN_CODE ret = CloseUdpSocketListener(udpSocket);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to cleanup udp socket listeners.");
    }

    ret = CloseUdpMultiListener(udpSocket);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to cleanup udp socket listeners.");
    }

    ATOMIC_SUB(g_ubrAsyncClearNum, 1);
    FREE_PTR(udpSocket);
    return NULL;
}

RETURN_CODE UdpAddClearTimer(UdpSocket *udpSocket)
{
    if (UNLIKELY(udpSocket == NULL)) {
        HLC_LOG_ERROR("Udp add close timer failed, Udp is null.");
        return HLC_ERR;
    }

    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = g_hlcConfig->flyingIoTimeOut, .tv_nsec = 0}
    };
    int timerFd = TimerStart(&timeSpec, UdpAsyncClearCallback, (void*)udpSocket, NULL);
    if (UNLIKELY(timerFd == -1)) {
        HLC_LOG_ERROR("Start udp close timer failed, udp socket fd=%d", udpSocket->sock.fd);
        return HLC_ERR;
    }
    ATOMIC_ADD(g_ubrAsyncClearNum, 1);
    return HLC_OK;
}

RETURN_CODE UdpClose(UdpSocket *udpSocket)
{
    uint64_t startT = LatencyStart();
    if (UNLIKELY(udpSocket == NULL || udpSocket->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_WARN("The Socket is already closing or closed. fd=%d, errno=%d",
            udpSocket == NULL ? -1 : udpSocket->sock.fd, errno);
        return HLC_OK;
    }

    udpSocket->sock.status = SOCKET_STATUS_CLOSING;
    udpSocket->sock.closeType = UBR_SEND_CLOSE;
    // 删除timer
    DeleteTimerSafe(udpSocket->listenerTimerFd);
    if (UdpAddClearTimer(udpSocket) != HLC_OK) {
        // 添加定时器失败（降级策略直接等待flying_io时间）
        sleep(g_hlcConfig->flyingIoTimeOut);
        HLC_LOG_ERROR("Udp add close timer failed, fd=%d.", udpSocket->sock.fd);
        DestroyUdpSocket(udpSocket);
        RETURN_CODE ret = CloseUdpSocketListener(udpSocket);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to cleanup udp socket listeners.");
        }

        ret = CloseUdpMultiListener(udpSocket);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to cleanup udp socket multicast listeners.");
        }
        udpSocket->sock.status = SOCKET_STATUS_CLOSED;
        FREE_PTR(udpSocket);
        return HLC_ERR;
    }

    udpSocket->sock.status = SOCKET_STATUS_CLOSED;
    LatencyEnd((uint32_t)udpSocket->sock.fd, UDP_CLOSE_LATENCY, startT);
    PrintfCloseDelay((uint32_t)udpSocket->sock.fd, UDP_CLOSE_LATENCY);
    return HLC_OK;
}

RETURN_CODE CloseUdpSocketListener(UdpSocket * const udpSocket)
{
    RETURN_CODE ret = HLC_ERR;
    if (udpSocket->listener != NULL) {
        /* 尝试删除socket中的listener */
        ret = UbrListenerDestroy(udpSocket->listener);
        while (ret == SHM_ERR_RESOURCE_ATTACHED) {
            HLC_LOG_WARN_LIMIT("Attempt to destroy listener. Some resources are still attached.");
            ret = UbrListenerDestroy(udpSocket->listener);
            usleep(LISTENER_DESTROY_RETRY_INTERVAL);
        }

        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to destroy listener. ret=%d.", ret);
        }
        udpSocket->listener = NULL;
    }

    return HLC_OK;
}

RETURN_CODE UdpSocketInEventReady(UdpSocket *udpSocket, uint32_t epEvent)
{
    if (udpSocket->listener == NULL) {
        char ipStr[SHM_MAX_NAME_BUFF_LEN];
        /* 将bind的地址转换为ip:port的字符串 */
        SockAddr2IpStr(&udpSocket->sock.localAddr, ipStr, SHM_MAX_NAME_BUFF_LEN);
        UbrListener *listener = UbrListenerCreate(ipStr, (const uint32_t)udpSocket->sock.fd);
        if (UNLIKELY(listener == NULL)) {
            HLC_LOG_ERROR_LIMIT("Failed to create listener for socket fd=%d.", udpSocket->sock.fd);
            return HLC_ERR;
        }
        udpSocket->listener = listener;
    }

    if (udpSocket->listenerTimerFd == 0) {
        if (UNLIKELY(StartAcceptTimer(udpSocket) == HLC_ERR)) {
            HLC_LOG_ERROR("Failed to start accept timer for socket fd=%d.", udpSocket->sock.fd);
            return HLC_ERR;
        }
    }

    /* 先将epoll的rdlist更新到最新 */
    uint64_t curVersion = udpSocket->trxTable.version;
    if (curVersion != udpSocket->trxTable.epollLastVersion) {
        RETURN_CODE ret = ConstructRdList(udpSocket, RD_EPOLL);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to construct epoll's rdlist. ret=%d.", ret);
            return HLC_ERR;
        }
        udpSocket->trxTable.epollLastVersion = curVersion;
    }

    for (uint32_t i = 0; i < udpSocket->epollRdList.size; i++) {
        if (IsUbrTrxReadable(udpSocket->epollRdList.components[i].trx, epEvent) == HLC_OK) {
            return HLC_OK;
        }
    }
    return MPA_MUXER_NOT_READY;
}

static RETURN_CODE ResolveUdpRemoteAddr(const char *shmName, UdpSocket *udpSocket,
    struct sockaddr *remoteAddr, UDP_TRX_TYPE *type)
{
    *type = ShmType(shmName);
    int32_t ret = (*type == UDP_TRX_TYPE_MULTICAST) ?
        GetMulticastIpFromMemName(shmName, remoteAddr) :
        GetRemoteAddrFromMemName(shmName, &udpSocket->sock.localAddr, remoteAddr, *type);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to get addr from mem name. name=%s, type=%d, ret=%d.", shmName, *type, ret);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE ClearMulticastTrx(UdpSocket *udpSocket, UbrTrx **trxList,
    const char *shmName, const struct sockaddr *remoteAddr)
{
    uint32_t connectNode = 0;
    uint32_t acceptNode = 0;
    if (GetNodeFromMemName(shmName, &connectNode, &acceptNode) != HLC_OK) {
        return HLC_ERR;
    }

    if (trxList[acceptNode] != NULL) {
        uint64_t offset = GetMulticastAddrOffset(udpSocket, (const struct sockaddr_in *)remoteAddr, acceptNode);
        uint64_t multiTableSize = (uint64_t)g_hlcConfig->udpMulticastIpRangeSize *
            udpSocket->trxTable.portRangeSize * MAX_NODE_NUM;
        if (UNLIKELY(offset == UINT64_MAX || offset >= multiTableSize)) {
            HLC_LOG_ERROR("Multicast addr or offset is out of range.");
            return HLC_ERR;
        }
        udpSocket->multitConnect[offset].connectedStatus = UDP_MULTI_CONNECTING;
    }
    trxList[connectNode] = NULL;
    trxList[acceptNode] = NULL;
    return HLC_OK;
}

RETURN_CODE AfterUdpSocketClose(const char *shmName, Socket *socket)
{
    if (UNLIKELY(socket == NULL || socket->status >= SOCKET_STATUS_CLOSING)) { // 主动close时后，socket此时已释放
        HLC_LOG_ERROR("Sock is null or closing, fd=%d.", socket == NULL ? -1 : socket->fd);
        return HLC_OK;
    }

    UdpSocket *udpSocket = GET_UDP_SOCKET(socket);
    struct sockaddr remoteAddr = {0};
    UDP_TRX_TYPE type = UDP_TRX_TYPE_NORMAL;
    if (ResolveUdpRemoteAddr(shmName, udpSocket, &remoteAddr, &type) != HLC_OK) {
        return HLC_ERR;
    }

    UdpTrxComponent *component = GetTrxComponent(udpSocket, &remoteAddr);
    if (UNLIKELY(component == NULL)) {
        HLC_LOG_ERROR("Failed to get component.");
        return HLC_ERR;
    }
    UbrTrx **trxList = component->trxlist;
    if (UNLIKELY(trxList == NULL)) {
        HLC_LOG_WARN("Trx list of component is NULL, name=%s.", shmName);
        return HLC_OK;
    }

    if (component->type == UDP_TRX_TYPE_MULTICAST) {
        if (ClearMulticastTrx(udpSocket, trxList, shmName, &remoteAddr) != HLC_OK) {
            return HLC_ERR;
        }
    } else {
        component->trxlist = NULL;
        FREE_PTR(trxList);
    }
    ATOMIC_ADD(udpSocket->trxTable.version, 1);
    return HLC_OK;
}
