/*
 * Copyright (c) 2026 Huawei Technologies Co., Ltd.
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

#include <sys/poll.h>
#include <errno.h>
#include "common.h"
#include "sock_unix.h"
#include "hlc_config.h"
#include "socket_def.h"
#include "tcp_socket_def.h"
#include "udp_sock_def.h"
#include "udp_mgr.h"
#include "socket_mgr.h"
#include "ubr_listener.h"
#include "ubr_trx.h"
#include "mpa_epoll.h"
#include "mpa_poll_util.h"
#include "sock_dispatcher.h"
#include "mpa_poll.h"

STATIC int TcpCommPollInProcess(Socket *socket)
{
    if ((socket->status >= SOCKET_STATUS_CLOSING) && (socket->closeType == UBR_CALL_BACK_CLOSE)) {
        return HLC_OK;
    }
    if (socket->status != SOCKET_STATUS_CONNECTED) {
        HLC_LOG_WARN("Tcp socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        return HLC_ERR;
    }
    TcpComSocket *tcpComm = GET_TCP_COM_SOCKET(socket);
    return IsUbrTrxReadable(tcpComm->trx, 0);
}

STATIC int UdpPollInProcess(Socket *socket)
{
    if (socket->status == SOCKET_STATUS_CLOSING || socket->status == SOCKET_STATUS_CLOSED) {
        HLC_LOG_WARN("Udp socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        return HLC_ERR;
    }
    UdpSocket *udpSocket = GET_UDP_SOCKET(socket);
    return UdpSocketInEventReady(udpSocket, 0);
}

STATIC int TcpListenPollInProcess(Socket *socket)
{
    if (socket->status != SOCKET_STATUS_LISTENED) {
        HLC_LOG_WARN("Listen socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        return HLC_ERR;
    }
    TcpListenSocket *tcpListen = GET_TCP_LISTEN_SOCKET(socket);
    return IsUbrListenerNeedProcess(tcpListen->listener, 0);
}

STATIC int TcpCommPollOutProcess(Socket *socket)
{
    if ((socket->status >= SOCKET_STATUS_CLOSING) && (socket->closeType == UBR_CALL_BACK_CLOSE)) {
        return HLC_OK;
    }
    if (socket->status == SOCKET_STATUS_CONNECTING) {
        if (socket->bgErrno != EINPROGRESS) {
            // 非阻塞连接已结束但失败（如ECONNREFUSED），报告writable，
            // 由调用方通过getsockopt(SO_ERROR)获取具体错误码。
            return HLC_OK;
        }
        return MPA_MUXER_NOT_READY;
    }
    if (socket->status != SOCKET_STATUS_CONNECTED) {
        HLC_LOG_WARN("Tcp socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        return HLC_ERR;
    }
    TcpComSocket *tcpComm = GET_TCP_COM_SOCKET(socket);
    if (UNLIKELY(tcpComm->trx == NULL)) {
        /* 建链线程刚置 CONNECTED、trx 尚未发布完成：本轮不报告可写，下一轮再判定。 */
        return MPA_MUXER_NOT_READY;
    }
    return IsUbrTrxWriteable(tcpComm->trx, 0);
}

STATIC int UdpPollOutProcess(const Socket *socket)
{
    if (socket->status == SOCKET_STATUS_CLOSING || socket->status == SOCKET_STATUS_CLOSED) {
        HLC_LOG_WARN("Udp socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        return HLC_ERR;
    }
    return HLC_OK;
}

STATIC int PollOutEventProcess(Socket *socket)
{
    switch (socket->type) {
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER:
            return TcpCommPollOutProcess(socket);
        case SOCKET_TYPE_TCP:
            return HLC_RETRY;
        case SOCKET_TYPE_UDP:
            return UdpPollOutProcess(socket);
        default:
            HLC_LOG_ERROR("Invalid socket type. type=%d", socket->type);
            return HLC_ERR;
    }
}

STATIC int PollInEventProcess(Socket *socket)
{
    switch (socket->type) {
        case SOCKET_TYPE_TCP_LISTEN:
            return TcpListenPollInProcess(socket);
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER:
            return TcpCommPollInProcess(socket);
        case SOCKET_TYPE_TCP:
            return HLC_RETRY;
        case SOCKET_TYPE_UDP:
            return UdpPollInProcess(socket);
        default:
            HLC_LOG_ERROR("Invalid socket type. type=%d, fd=%d.", socket->type, socket->fd);
            return HLC_ERR;
    }
}

/* 表锁内取引用并递增生命周期引用计数, 与关闭侧“持表锁置quit+等cnt归零+置空table”互斥,
 * 保证读者拿到引用后(cnt>0)关闭线程不会并发free该socket(UAF) */
STATIC Socket *PollAcquireSocket(int fd)
{
    pthread_mutex_lock(&g_socketMgr.lock);
    Socket *socket = g_socketMgr.table[fd];
    if (socket != NULL) {
        ATOMIC_ADD(socket->cnt, 1);
    }
    pthread_mutex_unlock(&g_socketMgr.lock);
    return socket;
}

/* 非加速fd: 直接透传系统接口做一次非阻塞poll */
STATIC int PollProcessNoSocket(struct pollfd *pfd, const sigset_t *sigmask)
{
    struct timespec timeout = {.tv_sec = 0, .tv_nsec = 0};
    int ret = hlc_nic_ppoll(pfd, 1, &timeout, sigmask);
    if (UNLIKELY(ret < 0)) {
        HLC_LOG_ERROR("Poll system call failed, ret=%d, errno=%d, fd=%d", ret, errno, pfd->fd);
        return HLC_ERR;
    }
    return ret;
}

STATIC int PollProcessInEvent(Socket *socket, struct pollfd *pfd, int *rdCnt)
{
    if ((pfd->events & POLLIN) == 0) {
        return HLC_OK;
    }
    int ret = PollInEventProcess(socket);
    if (UNLIKELY(ret == HLC_ERR)) {
        return HLC_ERR;
    }
    if (ret == HLC_OK) {
        *rdCnt += 1;
        pfd->revents |= POLLIN;
    } else {
        pfd->revents &= ~POLLIN;
    }
    return HLC_OK;
}

STATIC int PollProcessOutEvent(Socket *socket, struct pollfd *pfd, int *rdCnt)
{
    if (((uint32_t)pfd->events & (uint32_t)POLLOUT) == 0u) {
        return HLC_OK;
    }
    int ret = PollOutEventProcess(socket);
    if (UNLIKELY(ret == HLC_ERR)) {
        return HLC_ERR;
    }
    uint32_t revents = (uint32_t)pfd->revents;
    if (ret == HLC_OK) {
        *rdCnt += 1;
        revents |= (uint32_t)POLLOUT;
    } else {
        revents &= ~(uint32_t)POLLOUT;
    }
    pfd->revents = (short)revents;
    return HLC_OK;
}

STATIC void PollEventProcess(struct pollfd *fds, nfds_t nfds, int *rdCnt, const sigset_t *sigmask)
{
    for (nfds_t i = 0; i < nfds; i++) {
        int fd = fds[i].fd;
        if (UNLIKELY(fd < 0 || fd >= (int)g_socketMgr.capacity)) {
            HLC_LOG_ERROR("Invalid fd in poll fds, fd=%d.", fd);
            continue;
        }
        Socket *socket = PollAcquireSocket(fd);
        if (socket == NULL) {
            int ret = PollProcessNoSocket(&fds[i], sigmask);
            if (UNLIKELY(ret == HLC_ERR)) {
                *rdCnt = HLC_ERR;
                return;
            }
            *rdCnt += ret;
            continue;
        }
        int ret = PollProcessInEvent(socket, &fds[i], rdCnt);
        if (ret == HLC_OK) {
            ret = PollProcessOutEvent(socket, &fds[i], rdCnt);
        }
        ATOMIC_SUB(socket->cnt, 1);
        if (UNLIKELY(ret == HLC_ERR)) {
            HLC_LOG_ERROR("Invalid fd in poll fds, fd=%d.", fd);
        }
    }
}

STATIC int PollBlocking(struct pollfd *fds, nfds_t nfds, const sigset_t *sigmask)
{
    int rdCnt = 0;
    MUXER_BLOCK_STATE state = GetMuxerBlockState();
    uint64_t spinEndTime = GetCurNanoSeconds() + (uint64_t)g_hlcConfig->muxerSpinUsec * USEC_TO_NSEC;
    uint32_t sleepTime = 1;
    while (1) {
        switch (state) {
            case MUXER_POLLING:
            case MUXER_SPINNING:
                PollEventProcess(fds, nfds, &rdCnt, sigmask);
                state = spinEndTime < GetCurNanoSeconds() ? MUXER_SLEEPING : state;
                break;
            case MUXER_SLEEPING:
                usleep(sleepTime == 0 ? 1 : sleepTime);
                sleepTime = (sleepTime << 1) > g_hlcConfig->muxerMaxUsleep ?
                    g_hlcConfig->muxerMaxUsleep : (sleepTime << 1);
                state = MUXER_SPINNING;
                break;
            default:
                HLC_LOG_ERROR("Block mode poll state is error. state=%d, nfds=%lu.", state, nfds);
                return HLC_ERR;
        }
        if (rdCnt != 0) {
            return rdCnt;
        }
    }
}

STATIC int PollNonBlocking(struct pollfd *fds, nfds_t nfds, uint64_t timeout, const sigset_t *sigmask)
{
    int rdCnt = 0;
    uint64_t timeoutStamp = GetCurNanoSeconds() + timeout;
    do {
        PollEventProcess(fds, nfds, &rdCnt, sigmask);
        if (rdCnt == 0 && timeoutStamp > GetCurNanoSeconds()) {
            usleep(1); // 无就绪fd时退避，避免忙等占满CPU
        }
    } while (rdCnt == 0 && timeoutStamp > GetCurNanoSeconds());
    return rdCnt;
}

int Poll(struct pollfd *fds, nfds_t nfds, const struct timespec *ptimeout, const sigset_t *sigmask)
{
    nfds_t idx = 0;
    for (; idx < nfds; idx++) {
        int fd = fds[idx].fd;
        if (UNLIKELY(fd < 0 || fd >= (int)g_socketMgr.capacity)) {
            continue;
        }
        if (g_socketMgr.table[fd] != NULL) {
            break;
        }
    }

    if (idx == nfds) { // 无加速fd, 直接透传系统接口(sigmask为NULL时ppoll等价于poll)
        return hlc_nic_ppoll(fds, nfds, ptimeout, sigmask);
    }

    // 由timespec超时换算纳秒时长, ptimeout为NULL表示无限阻塞
    int64_t timeout = -1;
    if (ptimeout != NULL) {
        timeout = (int64_t)ptimeout->tv_sec * SEC_TO_NSEC + (int64_t)ptimeout->tv_nsec;
    }

    if (timeout < 0) {  // 阻塞模式poll
        return PollBlocking(fds, nfds, sigmask);
    }
    return PollNonBlocking(fds, nfds, (uint64_t)timeout, sigmask);
}
