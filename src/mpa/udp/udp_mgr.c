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
    // 初始1: 释放方(UdpAsyncClearCallback)持有回调中的引用, 归0才最终free
    ATOMIC_INIT(sock->trxAsyncClearCnt, 1);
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

    /* 兜底：若路径未经过 UdpClose（或 UdpClose 中删除失败），此处仍要停掉 unicast accept
     * timer，否则回调会在 socket 标记 closing/被释放后继续访问，造成 ERROR 刷屏或 UAF。 */
    if (sock->listenerTimerFd != 0) {
        DeleteTimerSafe(sock->listenerTimerFd);
        sock->listenerTimerFd = 0;
    }

    DestroyUdpSocketRdlist(&sock->rdlist);
    DestroyUdpSocketRdlist(&sock->epollRdList);

    // 释放TrxTable, trxTable为成员不需要释放
    DestroyUdpSocketTrxTable(&sock->trxTable);

    // 销毁组播建链定时器
    DestroyUdpSocketMultitConnect(&sock->multitConnect);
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
        HLC_LOG_ERROR("Remote ip is out of range, fd=%d.", udpSock->sock.fd);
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
        HLC_LOG_ERROR("Failed to store addr to remote addr. errno=%d, fd=%d.", err, udpSock->sock.fd);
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
        HLC_LOG_ERROR("Invalid socket, udpSock is NULL.");
        return -1;
    }

    if (UNLIKELY(size > UDP_MAX_PACK_SIZE)) {
        errno = EMSGSIZE;
        HLC_LOG_ERROR("The package size is too large, size=%lu, limit=%u, fd=%d.",
            size, UDP_MAX_PACK_SIZE, udpSock->sock.fd);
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
    return UdpSocketRecvfrom(udpSocket, buf, size, flag, NULL, 0);
}

ssize_t UdpSocketRecvMeta(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag, UdpRecvMeta *meta)
{
    return UdpSocketRecvfromMeta(udpSocket, buf, size, flag, NULL, 0, meta);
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
        HLC_LOG_ERROR("Invalid socket, udpSock is NULL.");
        return -1;
    }

    const struct sockaddr *queryKey = GetValidAddress(udpSock, destAddr);
    if (queryKey == NULL) { return -1; }
    if (IsMulticastAddr(queryKey)) {
        return MulticastSendmsg(udpSock, queryKey, iov, (int)msg->msg_iovlen);
    }

    return UnicastSendmsg(udpSock, queryKey, iov, (int)msg->msg_iovlen, (ssize_t)totalSize);
}

// 校验recvmsg入参: socket非空且iov数量不超上限
RETURN_CODE CheckUdpRecvmsgParam(UdpSocket *udpSock, const struct msghdr *message)
{
    if (udpSock == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket, udpSock is NULL.");
        return HLC_ERR;
    }

    // msg_iovlen为size_t无符号类型，需避免“1 + msg_iovlen”在SIZE_MAX时回绕绕过检查
    if (UNLIKELY(message->msg_iovlen >= MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("The iov len exceeds the max supported length. iovlen:%lu, MAX_SUPPORTED:%d",
            (unsigned long)message->msg_iovlen, MAX_SUPPORTED_IOVEC_LEN);
        return HLC_ERR;
    }
    return HLC_OK;
}

ssize_t UdpSocketRecvmsg(UdpSocket *udpSock, struct msghdr *message, int flags)
{
    if (CheckUdpRecvmsgParam(udpSock, message) != HLC_OK) {
        return -1;
    }

    RETURN_CODE ret = UdpAutoBind(udpSock);
    if (ret != HLC_OK) {
        return -1;
    }
    uint64_t curVersion = 0;
    uint64_t recvEndNs = SockTimeoutEndNs(&udpSock->sock.rcvTimeout);
    struct iovec iov[MAX_SUPPORTED_IOVEC_LEN] = {0};
    for (size_t iovIndex = 0; iovIndex < message->msg_iovlen; iovIndex++) {
        iov[iovIndex].iov_len = message->msg_iov[iovIndex].iov_len;
        iov[iovIndex].iov_base = message->msg_iov[iovIndex].iov_base;
    }

    while (1) {
        curVersion = ATOMIC_LOAD(udpSock->trxTable.version);
        if (curVersion == 0) {
            if (UNLIKELY(SockIsTimeoutExpired(recvEndNs))) {
                errno = EAGAIN;
                return -1;
            }
            /*  还未进行第一次建链，无法接收消息, 默认阻塞，退避避免忙等空转 */
            HLC_LOG_WARN_LIMIT("There is no connection in socket fd=%d.", udpSock->sock.fd);
            if (IsSocketNonBlock(flags, (int)udpSock->sock.sflag)) {
                errno = EAGAIN;
                /* 非阻塞模式 */
                return -1;
            }
            usleep(UDP_SOCKET_BUSY_WAIT_US);
            continue;
        }
        if (curVersion != udpSock->trxTable.lastVersion) {
            UbrRcuReadLock();
            if ((ret = ConstructRdList(udpSock, RD_NORMAL)) != HLC_OK) {
                UbrRcuReadUnlock();
                HLC_LOG_ERROR("Failed to re-scan rd list. ret=%d, fd=%d.", ret, udpSock->sock.fd);
                return -1;
            }
            UbrRcuReadUnlock();
            udpSock->trxTable.lastVersion = curVersion;
        }
        /*
            遗留考虑
            1. 考虑connect后pre-specified addr 如何使用后
            2. 考虑control msg 如何传递 （msg_controllen， msg_control）
        */
        ssize_t recvSize = FairRecvmsg(udpSock, iov, (int)message->msg_iovlen,
            message->msg_name, &message->msg_namelen, NULL, flags, recvEndNs);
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

// 处理FairRecv结果: 超时/非阻塞返回-1(上层已设置errno), 其他负值记录日志, 非负值原样返回
ssize_t ProcessUdpRecvResult(UdpSocket *udpSocket, ssize_t recvSize)
{
    if (recvSize >= 0) {
        return recvSize;
    }
    if (errno == EAGAIN) {
        return -1; // 接收超时或非阻塞无数据, 上层已设置errno
    }
    HLC_LOG_ERROR("UbrTrx failed to receive message. ret = %ld, rdlist_version = %ld, errno = %d",
        recvSize, udpSocket->trxTable.version, errno);
    return -1;
}

// 等待trxTable首次建链完成(版本号非0), 期间处理socket关闭/接收超时/非阻塞返回
RETURN_CODE WaitUdpRdlistReady(UdpSocket *udpSocket, int flag, uint64_t recvEndNs, uint64_t *curVersion)
{
    while ((*curVersion = ATOMIC_LOAD(udpSocket->trxTable.version)) == 0) {
        if (UNLIKELY(udpSocket->sock.status >= SOCKET_STATUS_CLOSING)) {
            errno = EBADF;
            HLC_LOG_ERROR("Udp recvfrom fail, socket fd=%d is null or closing, errno=%d.",
                udpSocket->sock.fd, errno);
            return HLC_ERR;
        }
        if (UNLIKELY(SockIsTimeoutExpired(recvEndNs))) {
            errno = EAGAIN;
            return HLC_ERR;
        }
        /*  还未进行第一次建链，无法接收消息, 默认阻塞 */
        if (IsSocketNonBlock(flag, (int)udpSocket->sock.sflag)) {
            errno = EAGAIN;
            HLC_LOG_WARN_LIMIT("UbrTrx failed to receive message. rdlist_version = %ld, errno = %d, flag1=%u, flag2=%d",
                               udpSocket->trxTable.version, errno, udpSocket->sock.sflag, flag);
            /* 如果非阻塞则返回负1 */
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

ssize_t UdpSocketRecvfrom(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag, struct sockaddr *srcAddr,
                          socklen_t *addrLen)
{
    return UdpSocketRecvfromMeta(udpSocket, buf, size, flag, srcAddr, addrLen, NULL);
}

ssize_t UdpSocketRecvfromMeta(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag, struct sockaddr *srcAddr,
                              socklen_t *addrLen, UdpRecvMeta *meta)
{
    if (udpSocket == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket, udpSocket is NULL.");
        return -1;
    }
    RETURN_CODE ret = UdpAutoBind(udpSocket);
    if (ret != HLC_OK) {
        return -1;
    }
    uint64_t curVersion = 0;
    uint64_t recvEndNs = SockTimeoutEndNs(&udpSocket->sock.rcvTimeout);
    while (1) {
        if (WaitUdpRdlistReady(udpSocket, flag, recvEndNs, &curVersion) != HLC_OK) {
            return -1;
        }

        if (curVersion != udpSocket->trxTable.lastVersion) {
            UbrRcuReadLock();
            ret = ConstructRdList(udpSocket, RD_NORMAL);
            UbrRcuReadUnlock();
            if (ret != HLC_OK) {
                HLC_LOG_ERROR("Failed to re-scan rd list. ret=%d, fd=%d", ret, udpSocket->sock.fd);
                return HLC_ERR;
            }
            udpSocket->trxTable.lastVersion = curVersion;
        }

        ssize_t recvSize = FairRecv(udpSocket, buf, size, srcAddr, addrLen, meta, flag, recvEndNs);
        if (LIKELY(recvSize != MPA_UDP_OLD_RDLIST)) {
            return ProcessUdpRecvResult(udpSocket, recvSize);
        }
        // rdlist已过期, 重扫
    }
}

static RETURN_CODE CheckSetSockOptArg(int optionName, const void *optionValue,
    socklen_t optionLen, socklen_t requiredLen)
{
    if (UNLIKELY(optionValue == NULL || optionLen < requiredLen)) {
        HLC_LOG_ERROR("Failed to set setsockopt %d, option_value or option_len is invalid.", optionName);
        errno = EINVAL;
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE UdpSetSockOpt(UdpSocket * const udpSocket, int level, int optionName,
    const void *optionValue, socklen_t optionLen)
{
    UNREFERENCE_PARAM(level);

    if (UNLIKELY(udpSocket == NULL)) {
        HLC_LOG_ERROR("Failed to set setsockopt, socket is null. option_name=%d", optionName);
        errno = EBADF;
        return HLC_ERR;
    }
    /* 目前只支持组播相关配置，加入组播域和退出组播域 */
    /* 上层需保证optioname的正确性 */
    if (optionName == IP_DROP_MEMBERSHIP) {
        if (CheckSetSockOptArg(optionName, optionValue, optionLen,
            (socklen_t)sizeof(struct ip_mreq)) != HLC_OK) {
            return HLC_ERR;
        }
        RETURN_CODE ret = LeaveMulticastGroup(udpSocket, (const struct ip_mreq *)optionValue);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to leave multicast group, fd=%d, ret=%d.", udpSocket->sock.fd, ret);
            return ret;
        }
    } else if (optionName == IP_ADD_MEMBERSHIP) {
        if (CheckSetSockOptArg(optionName, optionValue, optionLen,
            (socklen_t)sizeof(struct ip_mreq)) != HLC_OK) {
            return HLC_ERR;
        }
        RETURN_CODE ret = JoinMulticastGroup(udpSocket, (const struct ip_mreq *)optionValue);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to join multicast group, fd=%d, ret=%d.", udpSocket->sock.fd, ret);
            return ret;
        }
    } else if (optionName == SO_REUSEADDR) {
        if (CheckSetSockOptArg(optionName, optionValue, optionLen,
            (socklen_t)sizeof(int)) != HLC_OK) {
            return HLC_ERR;
        }
        udpSocket->sock.reuseFlag = ((*(const int *)optionValue) == 1);
    } else if (optionName == IP_MULTICAST_LOOP) {
        if (UNLIKELY(optionValue == NULL || optionLen < 1)) {
            HLC_LOG_ERROR("Failed to set setsockopt %d, option_value or option_len is invalid.", optionName);
            errno = EINVAL;
            return HLC_ERR;
        }
        int loopValue;
        if (optionLen >= (socklen_t)sizeof(int)) {
            loopValue = *(const int *)optionValue;
        } else {
            loopValue = *(const unsigned char *)optionValue;
        }
        udpSocket->multicastLoop = (loopValue != 0) ? 1 : 0;
    }
    return HLC_OK;
}

/*
 * 统一释放口: 每次调用释放一个引用, 只有把引用计数减到 0 的最后一次调用才执行 free, 保证恰好释放一次.
 * trxAsyncClearCnt 初始为 1, 该引用为释放方(UdpAsyncClearCallback)在回调中持有的引用;
 * 其他回调进入时 +1, 退出时释放该引用; 释放方在 teardown 完成后释放自己的引用.
 * 最后释放者在 teardown 之后, 且计数归 0 之后任何一方都不会再访问该 socket.
 */
void UdpTryFreeSocket(UdpSocket *udpSocket)
{
    if (udpSocket == NULL) {
        return;
    }
    if (ATOMIC_SUB(udpSocket->trxAsyncClearCnt, 1) != 1) {
        return; // 还有其他持有者在途, 由最后一个退出者负责释放
    }
    FREE_PTR(udpSocket);
}

void *UdpAsyncClearCallback(void *args)
{
    UdpSocket* udpSocket = (UdpSocket *)args;
    int fd = udpSocket->sock.fd;
    // 删除UdpSocket内部资源: rdlist, trxTable, MulticastTable
    DestroyUdpSocket(udpSocket);
    RETURN_CODE ret = CloseUdpSocketListener(udpSocket);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to cleanup udp socket listeners, fd=%d.", fd);
    }

    ret = CloseUdpMultiListener(udpSocket);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to cleanup udp socket multicast listeners, fd=%d.", fd);
    }

    ATOMIC_SUB(g_ubrAsyncClearNum, 1);
    // 引用计数兜底: 释放自己持有的引用, 若其他回调(UbrTrxCloseCallback)仍在途则由其最后释放
    UdpTryFreeSocket(udpSocket);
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

/* 在单个 UdpTrxComponent 内查找第一个“活动继承 UDP trx”（NORMAL 单 trx / MULTICAST MAX_NODE_NUM）。 */
/* 已进入关闭/异步清理流程的 trx 不再参与 fork 持有者判定：其 localShm 可能已被异步清理
 * 线程 unmapping，继续访问 localShm.addr + UBR_TRX_FORK_REF_OFFSET 会触发 UAF。 */
static bool IsTrxClosedOrClosing(UbrTrx *trx)
{
    return trx->localShm.addr == NULL || ATOMIC_LOAD(trx->closeCnt) != MAX_CLOSE_COUNT ||
        ATOMIC_LOAD(trx->closeState) != UBR_CLOSE_FIRST;
}

static UbrTrx *FindLiveTrxInComponent(UdpTrxComponent *component)
{
    if (component->trxlist == NULL) {
        return NULL;
    }
    size_t itemSize = (component->type == UDP_TRX_TYPE_MULTICAST) ? MAX_NODE_NUM : 1;
    for (size_t i = 0; i < itemSize; i++) {
        UbrTrx *trx = component->trxlist[i];
        if (trx != NULL && trx->type == UDP_TRX && !IsTrxClosedOrClosing(trx)) {
            return trx;
        }
    }
    return NULL;
}

/* 遍历 UDP socket 的 trxTable，返回第一个“活动继承 UDP trx”（已建链、本端 shm 已映射）。UDP socket
 * 的 trxTable 布局 components[port][ip]，每列 UdpTrxComponent（NORMAL 单 trx / MULTICAST MAX_NODE_NUM）。
 * 仅在 fork 共享引用决策（UdpClose 最后持有者判定）中使用。 */
static bool FindLiveTrxVisitor(UdpTrxComponent *component, void *ctx)
{
    UbrTrx **out = (UbrTrx **)ctx;
    *out = FindLiveTrxInComponent(component);
    return *out != NULL;
}

static UbrTrx *FindUdpSocketLiveTrx(UdpSocket *udpSocket)
{
    if (UNLIKELY(udpSocket == NULL || udpSocket->trxTable.components == NULL)) {
        return NULL;
    }
    UbrTrx *found = NULL;
    (void)UdpTrxActiveForeach(&udpSocket->trxTable, FindLiveTrxVisitor, &found);
    return found;
}

/* 遍历 UDP socket 的 trxTable，对每个“本进程为最后持有者”的 trx（UbrTrxForkCloseIsLast 决策：fork 共享
 * 计数<=1 视为最后持有者，UDP_QUICK_TRX/计数为 0 恒视为最后持有者）同步向对端 RxEventQ 写入
 * UBR_STATE_CLOSED，解除对端 UbrTrxClose 的同步等待（与完整断链路径写入
 * trx->ubrTx.remoteRxEventQ->flag = UBR_STATE_CLOSED 的语义一致）。UDP 的连接关闭经 UdpClose 完整
 * teardown 后交由异步清理回调（UdpAsyncClearCallback，延后 flyingIoTimeOut）统一销毁，若本进程先退出则
 * 回调不再执行、对端将收不到 CLOSED 而整周期阻塞（disconnectTimeout=30s）。故在 teardown 前置同步回包；
 * 非最后持有者的共享 trx 不回包且仅递减共享计数（本进程的持有），避免对仍在其它进程使用的连接造成假关闭。
 * 对端事件队列无效的 trx 跳过；flag 一律盲写 CLOSED（重复置位幂等），不再远端读规避设备内存归属开销。 */
static void AckPeerCloseInComponent(UdpTrxComponent *component)
{
    if (component->trxlist == NULL) {
        return;
    }
    size_t itemSize = (component->type == UDP_TRX_TYPE_MULTICAST) ? MAX_NODE_NUM : 1;
    for (size_t i = 0; i < itemSize; i++) {
        UbrTrx *trx = component->trxlist[i];
        if (trx == NULL || IsTrxClosedOrClosing(trx) || !UbrTrxForkCloseIsLast(trx) ||
            trx->ubrTx.remoteRxEventQ.addr == NULL) {
            continue;
        }
        UbrEventQMsg *eventQMsg = (UbrEventQMsg *)trx->ubrTx.remoteRxEventQ.addr;
        eventQMsg->flag = UBR_STATE_CLOSED;   /* 盲写，避免远端读；重复置 CLOSED 幂等 */
        HLC_LOG_INFO("Udp trx %s: last holder, ack UBR_STATE_CLOSED to peer.", trx->localShm.name);
    }
}

static bool AckPeerCloseVisitor(UdpTrxComponent *component, void *ctx)
{
    (void)ctx;
    AckPeerCloseInComponent(component);
    return false;
}

static void UdpAckPeerClose(UdpSocket *udpSocket)
{
    if (UNLIKELY(udpSocket == NULL || udpSocket->trxTable.components == NULL)) {
        return;
    }
    (void)UdpTrxActiveForeach(&udpSocket->trxTable, AckPeerCloseVisitor, NULL);
}

/* 本地清理分支（非最后持有者）对同 socket 上“其余”共享 UDP trx 的兜底处理：UDP 组播 socket 的
 * trxTable 可能同时承载多条 trx（MulticastUbrConnect 经 UdpTrxConnect 建链的连接侧 trx 与对端单播
 * 回包承载的收包侧 trx，MULTICAST 槽位最多 MAX_NODE_NUM 条，NORMAL 槽位每条 (port,ip) 各一条）。
 * 此前仅对 FindUdpSocketLiveTrx 找到的第一条做 fork 共享引用计数决策并清理，其余共享 trx（如组播
 * 连接侧 _C）被完全遗漏：既不被 UbrTrxForkCloseIsLast 递减、也不被清理，引用计数永久停留 >0，其
 * 确定性 SHM 名永不被释放 → 下一进程复用同名 SHM 建链失败（Ubs shm exists / delete 6024，即组播
 * 客户端连续两次运行、第二次卡死在 recvfrom 的根因）。此处遍历全部槽位补齐：跳过已在分支条件中
 * 判定并递减的 liveTrx，对每条活动 trx 做最后持有者判定；仍非最后持有者则仅递减计数并释放本进程
 * 本地引用（UbrTrxCloseLocal，6024 容忍回收，对端/其它代不受影响）；已为最后持有者则前置同步回
 * CLOSED 再本地清理，避免本进程退出后该 trx 的异步 socket 级清理不执行而泄漏。 */
static void AckLastHolderClosed(UbrTrx *trx)
{
    if (trx->ubrTx.remoteRxEventQ.addr == NULL) {
        return;
    }
    UbrEventQMsg *eventQMsg = (UbrEventQMsg *)trx->ubrTx.remoteRxEventQ.addr;
    eventQMsg->flag = UBR_STATE_CLOSED;   /* 盲写，避免远端读；重复置 CLOSED 幂等 */
    HLC_LOG_INFO("Udp trx %s: last holder, ack UBR_STATE_CLOSED to peer.", trx->localShm.name);
}

static void CloseSharedTrxsInComponent(UdpTrxComponent *component, UbrTrx *skipTrx)
{
    if (component->trxlist == NULL) {
        return;
    }
    size_t itemSize = (component->type == UDP_TRX_TYPE_MULTICAST) ? MAX_NODE_NUM : 1;
    for (size_t i = 0; i < itemSize; i++) {
        UbrTrx *trx = component->trxlist[i];
        if (trx == NULL || trx == skipTrx || trx->type != UDP_TRX || IsTrxClosedOrClosing(trx)) {
            continue;
        }
        if (UbrTrxForkCloseIsLast(trx)) {
            AckLastHolderClosed(trx);
        }
        (void)UbrTrxCloseLocal(trx);
    }
}

static bool CloseSharedTrxsVisitor(UdpTrxComponent *component, void *ctx)
{
    CloseSharedTrxsInComponent(component, *(UbrTrx **)ctx);
    return false;
}

static void UdpCloseSharedTrxs(UdpSocket *udpSocket, UbrTrx *skipTrx)
{
    if (UNLIKELY(udpSocket == NULL || udpSocket->trxTable.components == NULL)) {
        return;
    }
    (void)UdpTrxActiveForeach(&udpSocket->trxTable, CloseSharedTrxsVisitor, &skipTrx);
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

    // fork 共享引用决策（与 TCP TcpComSocketClose 的 UbrTrxForkCloseIsLast 同构）：若本 socket 存在
    // 活动继承 UDP trx 且本进程并非最后一个持有者（fork 后父子经 keep-mode 共享连接、共享计数>0），
    // 只做本地清理（UbrTrxCloseLocal + 状态置 CLOSED），不触发完整 teardown（UdpAddClearTimer →
    // UdpAsyncClearCallback：DestroyUdpSocket 释放 rdlist/trxTable、CloseUdpSocketListener 销毁共享
    // _LISTENER、CloseUdpMultiListener 销毁组播监听），连接由其它进程继续使用，与父子 close 顺序无关。
    UbrTrx *liveTrx = FindUdpSocketLiveTrx(udpSocket);
    if (liveTrx != NULL && !UbrTrxForkCloseIsLast(liveTrx)) {
        udpSocket->sock.status = SOCKET_STATUS_CLOSED;
        (void)UbrTrxCloseLocal(liveTrx);
        // 若同 socket 还承载其他共享 UDP trx（组播场景：除 FindUdpSocketLiveTrx 命中的收包侧 trx 外，
        // 通常还有 MulticastUbrConnect 建链的连接侧 trx，见 UdpCloseSharedTrxs 注释），一并做最后
        // 持有者判定并释放本进程引用，避免其引用计数/确定性 SHM 名被遗漏而泄漏，导致后续复用同名
        // SHM 建链失败（第二次运行卡死）。
        UdpCloseSharedTrxs(udpSocket, liveTrx);
        LatencyEnd((uint32_t)udpSocket->sock.fd, UDP_CLOSE_LATENCY, startT);
        return HLC_OK;
    }

    udpSocket->sock.status = SOCKET_STATUS_CLOSING;
    udpSocket->sock.closeType = UBR_SEND_CLOSE;
    // 完整 teardown：同步对每个最后持有者的连接向对端回 CLOSED（解除对端 UbrTrxClose 同步等待），
    // 再交由异步清理（UdpAsyncClearCallback）统一销毁资源；本进程若先退出，对端仍能立即解除阻塞。
    UdpAckPeerClose(udpSocket);
    // 删除timer（清 0 避免后续 Destroy 路径重复删除/在 CLOSING 上继续触发回调）
    DeleteTimerSafe(udpSocket->listenerTimerFd);
    udpSocket->listenerTimerFd = 0;
    if (UdpAddClearTimer(udpSocket) != HLC_OK) {
        // 添加定时器失败（降级策略直接等待flying_io时间）
        sleep(g_hlcConfig->flyingIoTimeOut);
        HLC_LOG_ERROR("Udp add close timer failed, fd=%d.", udpSocket->sock.fd);
        DestroyUdpSocket(udpSocket);
        RETURN_CODE ret = CloseUdpSocketListener(udpSocket);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to cleanup udp socket listeners, fd=%d.", udpSocket->sock.fd);
        }

        ret = CloseUdpMultiListener(udpSocket);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to cleanup udp socket multicast listeners, fd=%d.", udpSocket->sock.fd);
        }
        udpSocket->sock.status = SOCKET_STATUS_CLOSED;
        UdpTryFreeSocket(udpSocket);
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
        uint64_t destroyStartTime = GetCurNanoSeconds();
        ret = UbrListenerDestroy(udpSocket->listener);
        while (ret == SHM_ERR_RESOURCE_ATTACHED) {
            if (GetCurNanoSeconds() - destroyStartTime >= LISTENER_DESTROY_MAX_RETRY_INTERVAL_NS) {
                HLC_LOG_ERROR("Destroy listener timeout, resources are still attached, fd=%d.", udpSocket->sock.fd);
                break;
            }
            HLC_LOG_WARN_LIMIT("Attempt to destroy listener. Some resources are still attached.");
            usleep(LISTENER_DESTROY_RETRY_INTERVAL);
            ret = UbrListenerDestroy(udpSocket->listener);
        }

        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to destroy listener. ret=%d, fd=%d.", ret, udpSocket->sock.fd);
        }
        udpSocket->listener = NULL;
    }

    return HLC_OK;
}

RETURN_CODE UdpSocketInEventReady(UdpSocket *udpSocket, uint32_t epEvent)
{
    /* 关闭过程中不要懒创建 listener/accept timer，否则会在 CLOSING 的 socket 上反复触发
     * AcceptNewConnection（"Sock is null or closing" 刷屏），甚至 use-after-free。 */
    if (UNLIKELY(udpSocket->sock.status >= SOCKET_STATUS_CLOSING)) {
        return HLC_ERR;
    }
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

    /* 先将epoll的rdlist更新到最新。整个“校验version→重建→遍历trx”位于RCU读临界区：
     * teardown 先摘链并递增 version，再等待本读计数归零后才 munmap/回收 trx。 */
    UbrRcuReadLock();
    uint64_t curVersion = ATOMIC_LOAD(udpSocket->trxTable.version);
    if (curVersion != udpSocket->trxTable.epollLastVersion) {
        RETURN_CODE ret = ConstructRdList(udpSocket, RD_EPOLL);
        if (ret != HLC_OK) {
            UbrRcuReadUnlock();
            HLC_LOG_ERROR("Failed to construct epoll's rdlist. ret=%d.", ret);
            return HLC_ERR;
        }
        udpSocket->trxTable.epollLastVersion = curVersion;
    }

    for (uint32_t i = 0; i < udpSocket->epollRdList.size; i++) {
        if (IsUbrTrxReadable(udpSocket->epollRdList.components[i].trx, epEvent) == HLC_OK) {
            UbrRcuReadUnlock();
            return HLC_OK;
        }
    }
    UbrRcuReadUnlock();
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

    /* shm 名中的两个 node 字段恒有一个是本节点：连接侧为 (本节点, 对端)，接收侧为
     * (对端, 本节点)。只能按“被关闭 trx”的身份精确摘除槽位，绝不能按下标无条件清空
     * connectNode/acceptNode，否则会摘掉本节点环回 trx（更严重的是它不会被 UbrTrxClose，
     * 变成脱离 trxlist/rdlist 的悬挂 trx，映射与定时器永久泄漏）。 */
    uint32_t localNode = g_hlcConfig->nodeLocation - 1;
    uint32_t remoteNode = (connectNode == localNode) ? acceptNode : connectNode;

    if (remoteNode != localNode && trxList[remoteNode] != NULL) {
        uint64_t offset = GetMulticastAddrOffset(udpSocket, (const struct sockaddr_in *)remoteAddr, remoteNode);
        uint64_t multiTableSize = (uint64_t)g_hlcConfig->udpMulticastIpRangeSize *
            udpSocket->trxTable.portRangeSize * MAX_NODE_NUM;
        if (UNLIKELY(offset == UINT64_MAX || offset >= multiTableSize)) {
            HLC_LOG_ERROR("Multicast addr or offset is out of range.");
            return HLC_ERR;
        }
        MultitConnect *multitConnect = GetMultitConnect(&udpSocket->multitConnect, offset, false);
        if (multitConnect != NULL) {
            multitConnect->connectedStatus = UDP_MULTI_CONNECTING;
        }
    }

    /* 仅摘除与本次关闭 trx 同名的槽位；不做“按对端节点兜底清空”，以免误删同一对端另一
     * 方向仍存活的 trx。shm 名（remote/local）在回调前已由调用方拷贝，清理后仍可精确匹配。
     * 恒不触碰本节点环回槽位，避免产生脱离 trxlist 的悬挂 trx。 */
    for (uint32_t i = 0; i < MAX_NODE_NUM; i++) {
        UbrTrx *trx = trxList[i];
        if (trx == NULL) {
            continue;
        }
        if ((trx->remoteShm.name[0] != '\0' &&
             strncmp(trx->remoteShm.name, shmName, SHM_MAX_NAME_BUFF_LEN) == 0) ||
            (trx->localShm.name[0] != '\0' &&
             strncmp(trx->localShm.name, shmName, SHM_MAX_NAME_BUFF_LEN) == 0)) {
            trxList[i] = NULL;
        }
    }
    return HLC_OK;
}

/*
 * 校验异步close回调时的socket是否仍然有效, 并返回对应的UdpSocket.
 * 回调由异步 close 定时器触发，socket 可能已被 UdpAsyncClearCallback 释放并被该 fd 复用，不能信任裸指针.
 * 返回NULL表示socket已失效(调用方按HLC_OK处理).
 */
UdpSocket *GetValidUdpSocketForClose(const char *shmName, Socket *socket, int fd)
{
    if (UNLIKELY(socket == NULL || fd < 0 || (uint32_t)fd >= g_socketMgr.capacity)) {
        HLC_LOG_ERROR("Sock is null or fd invalid, fd=%d.", fd);
        return NULL;
    }
    if (UNLIKELY(g_socketMgr.table[fd] != socket || socket->type != SOCKET_TYPE_UDP)) {
        HLC_LOG_WARN_LIMIT("Udp socket is stale or reused, fd=%d, name=%s.", fd, shmName);
        return NULL;
    }
    if (UNLIKELY(socket->status >= SOCKET_STATUS_CLOSING)) { // 主动close时后，socket此时已释放
        HLC_LOG_ERROR("Sock is closing, fd=%d.", fd);
        return NULL;
    }

    UdpSocket *udpSocket = GET_UDP_SOCKET(socket);
    if (UNLIKELY(udpSocket->trxTable.components == NULL)) {
        HLC_LOG_WARN_LIMIT("Udp trx table has been destroyed, fd=%d, name=%s.", fd, shmName);
        return NULL;
    }
    return udpSocket;
}

typedef struct {
    UbrTrx *trx;
    bool detached;
} UdpDetachTrxCtx;

static bool UdpComponentContainsTrx(const UdpTrxComponent *component, const UbrTrx *trx)
{
    if (component == NULL || component->trxlist == NULL) {
        return false;
    }
    size_t itemSize = (component->type == UDP_TRX_TYPE_MULTICAST) ? MAX_NODE_NUM : 1;
    for (size_t i = 0; i < itemSize; i++) {
        if (component->trxlist[i] == trx) {
            return true;
        }
    }
    return false;
}

static bool UdpDetachTrxVisitor(UdpTrxComponent *component, void *ctx)
{
    UdpDetachTrxCtx *detachCtx = (UdpDetachTrxCtx *)ctx;
    if (!UdpComponentContainsTrx(component, detachCtx->trx)) {
        return false;
    }
    size_t itemSize = (component->type == UDP_TRX_TYPE_MULTICAST) ? MAX_NODE_NUM : 1;
    for (size_t i = 0; i < itemSize; i++) {
        if (component->trxlist[i] == detachCtx->trx) {
            component->trxlist[i] = NULL;
        }
    }
    detachCtx->detached = true;
    bool empty = true;
    for (size_t i = 0; i < itemSize; i++) {
        if (component->trxlist[i] != NULL) {
            empty = false;
            break;
        }
    }
    if (empty) {
        UbrTrx **oldList = component->trxlist;
        component->trxlist = NULL;
        UbrRcuRetireFree(oldList);
    }
    return true;
}

/* 兜底摘除：按 trx 指针在活跃 component 哈希中定位并摘链，不依赖 shm 名/地址解析。
 * 用于 AfterUdpSocketClose 的异常路径，保证即使名字解析或地址范围校验失败，也不会在
 * trx 仍被 trxlist/rdlist 引用的情况下继续释放其 shm。 */
static void UdpDetachTrxByPtr(UdpSocket *udpSocket, UbrTrx *trx)
{
    if (udpSocket == NULL || trx == NULL) {
        return;
    }
    UdpDetachTrxCtx detachCtx = {trx, false};
    (void)UdpTrxActiveForeach(&udpSocket->trxTable, UdpDetachTrxVisitor, &detachCtx);
    ATOMIC_ADD(udpSocket->trxTable.version, 1);
}

RETURN_CODE AfterUdpSocketClose(const char *shmName, Socket *socket, int fd, UbrTrx *trx)
{
    UdpSocket *udpSocket = GetValidUdpSocketForClose(shmName, socket, fd);
    if (udpSocket == NULL) {
        return HLC_OK;
    }

    struct sockaddr remoteAddr = {0};
    UDP_TRX_TYPE type = UDP_TRX_TYPE_NORMAL;
    if (ResolveUdpRemoteAddr(shmName, udpSocket, &remoteAddr, &type) != HLC_OK) {
        /* 解析失败也必须让读者重建：按指针兜底摘链并推进 version，随后释放才是安全的。 */
        HLC_LOG_WARN_LIMIT("Resolve udp addr failed on close, force detach by ptr. name=%s.", shmName);
        UdpDetachTrxByPtr(udpSocket, trx);
        return HLC_OK;
    }

    UdpTrxComponent *component = GetTrxComponent(udpSocket, &remoteAddr);
    if (UNLIKELY(component == NULL)) {
        HLC_LOG_WARN_LIMIT("Get component failed on close, force detach by ptr. fd=%d.", udpSocket->sock.fd);
        UdpDetachTrxByPtr(udpSocket, trx);
        return HLC_OK;
    }
    /* component->trxlist 的指针/槽位与 ConstructRdList、UdpTrxActiveForeach 的读者共享，
     * 二者都必须在 activeLock 下访问；否则读者可能先看到非 NULL 再被并发置 NULL，导致
     * component->trxlist[i] 空指针解引用。UdpDetachTrxByPtr 内部会再加锁，必须在锁外调用。 */
    bool detached = false;
    pthread_mutex_lock(&udpSocket->trxTable.activeLock);
    UbrTrx **trxList = component->trxlist;
    if (UNLIKELY(trxList == NULL)) {
        pthread_mutex_unlock(&udpSocket->trxTable.activeLock);
        /* 已无 trxlist，仍推进版本号，确保读者不会继续使用旧 rdlist 中的该 trx。 */
        ATOMIC_ADD(udpSocket->trxTable.version, 1);
        return HLC_OK;
    }

    if (component->type == UDP_TRX_TYPE_MULTICAST) {
        detached = (ClearMulticastTrx(udpSocket, trxList, shmName, &remoteAddr) == HLC_OK) &&
            !UdpComponentContainsTrx(component, trx);
    } else if (LIKELY(trxList[0] == trx)) {
        /* 先摘链（version 随后递增让读者重建），容器本身延迟到 RCU grace 结束后 free：
         * 并发 ConstructRdList 可能已读到旧 trxList 指针，不能在此立即释放。 */
        component->trxlist = NULL;
        UbrRcuRetireFree(trxList);
        detached = true;
    }
    pthread_mutex_unlock(&udpSocket->trxTable.activeLock);

    if (UNLIKELY(!detached)) {
        /* 未命中本 trx（组播槽位未匹配/摘除失败或非组播槽位不符）：按指针兜底摘除。 */
        HLC_LOG_WARN_LIMIT("Detach udp trx failed, force detach by ptr. name=%s.", shmName);
        UdpDetachTrxByPtr(udpSocket, trx);
        return HLC_OK;
    }
    ATOMIC_ADD(udpSocket->trxTable.version, 1);
    return HLC_OK;
}
