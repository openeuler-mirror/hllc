/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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

STATIC void PollEventProcess(struct pollfd *fds, nfds_t nfds, int *rdCnt, const sigset_t *sigmask)
{
    for (uint32_t i = 0; i < nfds; i++) {
        int fd = fds[i].fd;
        if (UNLIKELY(fd < 0 || fd >= (int)g_socketMgr.capacity)) {
            HLC_LOG_ERROR("Invalid fd in poll fds, fd=%d.", fd);
            continue;
        }
        // 表锁内取引用并递增生命周期引用计数, 与关闭侧“持表锁置quit+等cnt归零+置空table”互斥,
        // 保证读者拿到引用后(cnt>0)关闭线程不会并发free该socket(UAF)
        pthread_mutex_lock(&g_socketMgr.lock);
        Socket *socket = g_socketMgr.table[fd];
        if (socket != NULL) {
            ATOMIC_ADD(socket->cnt, 1);
        }
        pthread_mutex_unlock(&g_socketMgr.lock);

        if (socket == NULL) {
            struct timespec timeout = {.tv_sec = 0, .tv_nsec = 0};
            int ret = hlc_nic_ppoll(&fds[i], 1, &timeout, sigmask);
            if (UNLIKELY(ret < 0)) {
                HLC_LOG_ERROR("Poll system call failed, ret=%d, errno=%d, fd=%d", ret, errno, fd);
                *rdCnt = HLC_ERR;
                return;
            }
            *rdCnt += ret;
            continue;
        }
        if (fds[i].events & POLLIN) {
            int ret = PollInEventProcess(socket);
            if (UNLIKELY(ret == HLC_ERR)) {
                ATOMIC_SUB(socket->cnt, 1);
                HLC_LOG_ERROR("Invalid fd in poll fds, fd=%d.", fd);
                continue;
            }
            if (ret == HLC_OK) {
                *rdCnt += 1;
                fds[i].revents |= POLLIN;
            } else {
                fds[i].revents &= ~POLLIN;
            }
        }
        uint32_t revents = (uint32_t)fds[i].revents;
        if (((uint32_t)fds[i].events & (uint32_t)POLLOUT) != 0u) {
            int ret = PollOutEventProcess(socket);
            if (UNLIKELY(ret == HLC_ERR)) {
                ATOMIC_SUB(socket->cnt, 1);
                HLC_LOG_ERROR("Invalid fd in poll fds, fd=%d.", fd);
                continue;
            }
            if (ret == HLC_OK) {
                *rdCnt += 1;
                revents |= (uint32_t)POLLOUT;
            } else {
                revents &= ~(uint32_t)POLLOUT;
            }
            fds[i].revents = (short)revents;
        }
        ATOMIC_SUB(socket->cnt, 1);
    }
}

int Poll(struct pollfd *fds, nfds_t nfds, const struct timespec *ptimeout, const sigset_t *sigmask)
{
    uint32_t idx = 0;
    for (; idx < nfds; idx++) {
        if (g_socketMgr.table[fds[idx].fd] != NULL) {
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

    int rdCnt = 0;
    if (timeout < 0) {  // 阻塞模式poll
        MUXER_BLOCK_STATE state = GetMuxerBlockState();
        uint64_t spinEndTime = GetCurNanoSeconds() + (uint64_t)g_hlcConfig->muxerSpinUsec * USEC_TO_NSEC;
        uint32_t sleepTime = 1;
        while (1) {
            switch (state) {
                case MUXER_POLLING:
                    PollEventProcess(fds, nfds, &rdCnt, sigmask);
                    state = spinEndTime < GetCurNanoSeconds() ? MUXER_SLEEPING : state;
                    break;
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
    } else {  // 非阻塞模式epoll_wait
        uint64_t timeoutStamp = GetCurNanoSeconds() + (uint64_t)timeout;
        do {
            PollEventProcess(fds, nfds, &rdCnt, sigmask);
            if (rdCnt == 0 && timeoutStamp > GetCurNanoSeconds()) {
                usleep(1); // 无就绪fd时退避，避免忙等占满CPU
            }
        } while (rdCnt == 0 && timeoutStamp > GetCurNanoSeconds());
    }
    return rdCnt;
}
