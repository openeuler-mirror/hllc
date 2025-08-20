/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include "common.h"
#include "log.h"
#include "ubr_trx.h"
#include "tcp_mgr.h"

static inline int IsSocketNonBlock(int interfaceFlag, int socketFlag)
{
    return (interfaceFlag & MSG_DONTWAIT) ? 1 : (socketFlag & SOCK_NONBLOCK);
}

RETURN_CODE TcpSocketCreate(Socket **out, int fd, int domain, int sflag)
{
    if (out == NULL) {
        HLC_LOG_ERROR("Output socket ptr is NULL.");
        return HLC_ERR;
    }

    TcpSocket *sock = (TcpSocket*)calloc(1, sizeof(TcpSocket));
    if (sock == NULL) {
        HLC_LOG_ERROR("Allocate tcp socket failed, errno=%d.", errno);
    }

    sock->sock.status = SOCKET_STATUS_CREATED;
    sock->sock.sflag = (uint32_t)sflag;
    sock->sock.type = SOCKET_TYPE_TCP;
    sock->sock.fd = fd;
    sock->sock.domain = domain;
    *out = &(sock->sock);
    return HLC_OK;
}

int TcpSend(TcpComSocket *sock, const void *buf, size_t buflen, int flags)
{
    if (UNLIKELY(sock == NULL)) {
        // 正常不会跑到这个分支
        HLC_LOG_ERROR("Tcp com socket is null");
        return HLC_ERR;
    }

    int lastErrno = errno;
    Socket *innerSock = &sock->sock.sock;
    int isNonBlock = IsSocketNonBlock(flags, (int)(innerSock->sflag));
    if (UNLIKELY(innerSock->status >= SOCKET_STATUS_CLOSING)) { // 错误使用情况，正在close或close后调用
        HLC_LOG_ERROR("Tcp connection has been closed normally, fd=%d.", innerSock->fd);
        // errno = ?
        errno = EPIPE;
        return HLC_ERR;
    } else if (UNLIKELY(innerSock->status < SOCKET_STATUS_CONNECTING)) { // 错误使用情况，未建链时调用
        HLC_LOG_ERROR("Tcp connection has not been connected, fd=%d.", innerSock->fd);
        errno = ENOTCONN; // 确认是否有errno
        return HLC_ERR;
    }

    if (UNLIKELY(innerSock->status == SOCKET_STATUS_CONNECTING)) { // 异常调用情况，正在建链时调用
        if (isNonBlock) { // 阻塞模式
            errno = innerSock->bgErrno == 0 ? innerSock->bgErrno : EAGAIN; // 重试，正在建立连接
            HLC_LOG_ERROR("Tcp socket has not been connected, err=%d.", errno);
            return HLC_ERR;
        } else { // 非阻塞模式
            while (innerSock->status == SOCKET_STATUS_CONNECTING) { // 等待建链完成
                usleep(1); // 暂时以usleep释放cpu
            }

            if (innerSock->bgErrno != 0) {
                errno = innerSock->bgErrno;
                HLC_LOG_ERROR("Socket connect failed, err=%d.", errno);
                return HLC_ERR;
            }
        }
    }

    // Non-block mode
    int rc = 0;
    if (isNonBlock) {
        rc = UbrTrxSend(sock->trx, buf, (uint32_t)buflen);
        if (UNLIKELY(rc == HLC_ERR)) {
            HLC_LOG_ERROR("Non-blocking send msg in failed, connection has been closed.");
            errno = EPIPE;
            return HLC_ERR;
        } else if (UNLIKELY(rc == HLC_RETRY)) {
            errno = EAGAIN;
            // debug: need to retry, no log here
            return HLC_ERR;
        }

        return rc; // ret: sent data's byte n
    }

    // Block mode
    while ((rc = UbrTrxSend(sock->trx, buf, (uint32_t)buflen)) == HLC_RETRY) {};
    if (UNLIKELY(rc < 0)) {
        HLC_LOG_ERROR("Send msg failed, connection has been closed.");
        errno = EPIPE;
        return HLC_ERR;
    }

    errno = lastErrno;
    return rc;
}

int TcpRecv(TcpComSocket *sock, void *buf, size_t buflen, int flags)
{
    if (UNLIKELY(sock == NULL)) {
        // 正常不会跑到这个分支
        HLC_LOG_ERROR("Tcp com socket is null");
        return HLC_ERR;
    }

    int lastErrno = errno;
    Socket *innerSock = &sock->sock.sock;
    int isNonBlock = IsSocketNonBlock(flags, (int)(innerSock->sflag));

    if (UNLIKELY(innerSock->status >= SOCKET_STATUS_CLOSED)) { // 错误使用情况，close后调用
        HLC_LOG_ERROR("Tcp connection has been closed normally, fd=%d.", innerSock->fd);
        errno = EPIPE;
        return 0; // 被正常关闭
    } else if (UNLIKELY(innerSock->status < SOCKET_STATUS_CONNECTING)) { // 错误使用情况，未建链调用
        HLC_LOG_ERROR("Tcp connection has not been connected, fd=%d.", innerSock->fd);
        errno = EPIPE; // 需要确认是否是这个errno
        return HLC_ERR;
    }

    if (UNLIKELY(innerSock->status == SOCKET_STATUS_CONNECTING)) { // 异常调用情况，正在建链过程中调用
        if (isNonBlock) {
            errno = innerSock->bgErrno == 0 ? innerSock->bgErrno : EAGAIN;
            HLC_LOG_ERROR("Tcp socket has not been connected, err=%d.", errno);
            return HLC_ERR;
        } else {
            while (innerSock->status == SOCKET_STATUS_CONNECTING) { // 等待建链完成
                usleep(1); // 暂时以usleep释放cpu, 确认是否要添加超时等待
            }

            if (innerSock->bgErrno != 0) {
                errno = innerSock->bgErrno;
                HLC_LOG_ERROR("Socket connect failed, err=%d.", errno);
                return HLC_ERR;
            }
            // connect success
        }
    }

    int rc = 0;
    // Non-block mode
    if (isNonBlock) {
        rc = UbrTrxRecv(sock->trx, buf, (uint32_t)buflen);
        if (UNLIKELY(rc == HLC_ERR)) {
            HLC_LOG_ERROR("Non-blocking send msg in failed, connection has been closed.");
            errno = EPIPE;
            return HLC_ERR; // 被关闭
        } else if (UNLIKELY(rc == HLC_RETRY)) {
            // 重试
            errno = EAGAIN;
            // debug: need to retry, no log here
            return HLC_ERR;
        }

        return rc; // recvd pkt's bytes
    }

    // Block mode
    while ((rc = UbrTrxRecv(sock->trx, buf, (uint32_t)buflen)) == HLC_RETRY) {};
    if (UNLIKELY(rc < 0)) {
        HLC_LOG_ERROR("Send msg failed, connection has been closed.");
        errno = EPIPE;
        return HLC_ERR;
    }

    errno = lastErrno;
    return 0;
}