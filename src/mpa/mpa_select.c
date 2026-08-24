/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#include <sys/time.h>
#include "socket_mgr.h"
#include "ubr_listener.h"
#include "ubr_trx.h"
#include "log.h"
#include "common.h"
#include "tcp/tcp_socket_def.h"
#include "udp_sock_def.h"
#include "udp_mgr.h"
#include "mpa_epoll.h"
#include "mpa_select_util.h"
#include "sock_dispatcher.h"
#include "mpa_select.h"

typedef enum {
    POLL_READ,
    POLL_WRITE,
    POLL_EXCEPT,
    POLL_ERR,
} POLL_TYPE;

STATIC RETURN_CODE IsFdReadable(int fd)
{
    TcpComSocket *tcpComSocket = NULL;
    TcpListenSocket *tcpListenSocket = NULL;
    UdpSocket *udpSocket = NULL;

    Socket *socket = g_socketMgr.table[fd];
    if (socket == NULL) {
        errno = EBADF;
        return HLC_ERR;
    }

    switch (socket->type) {
        case SOCKET_TYPE_TCP_LISTEN:
            if (socket->status != SOCKET_STATUS_LISTENED) {
                if (!socket->closeFlag) {
                    HLC_LOG_WARN("Listen socket is not ready, status=%d, fd=%d.", socket->status, socket->fd);
                    socket->closeFlag = 1;
                }
                return HLC_ERR;
            }
            tcpListenSocket = GET_TCP_LISTEN_SOCKET(socket);
            return IsUbrListenerNeedProcess(tcpListenSocket->listener, 0);
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER:
            if ((socket->status >= SOCKET_STATUS_CLOSING) && g_socketMgr.table[socket->fd] != NULL) {
                return HLC_OK;
            }
            if (socket->status != SOCKET_STATUS_CONNECTED) {
                if (!socket->closeFlag) {
                    HLC_LOG_WARN("Tcp socket is not ready, status=%d, fd=%d.", socket->status, socket->fd);
                    socket->closeFlag = 1;
                }
                return HLC_ERR;
            }
            tcpComSocket = GET_TCP_COM_SOCKET(socket);
            return IsUbrTrxReadable(tcpComSocket->trx, 0);
        case SOCKET_TYPE_UDP:
            if (socket->status == SOCKET_STATUS_CLOSING || socket->status == SOCKET_STATUS_CLOSED) {
                if (!socket->closeFlag) {
                    HLC_LOG_WARN("Udp socket is not ready, status=%d, fd=%d.", socket->status, socket->fd);
                    socket->closeFlag = 1;
                }
                return HLC_ERR;
            }
            udpSocket = GET_UDP_SOCKET(socket);
            return UdpSocketInEventReady(udpSocket, 0);
            break;
        default:
            break;
    }

    return HLC_ERR;
}

STATIC RETURN_CODE IsFdWriteable(int fd)
{
    TcpComSocket *tcpComSocket = NULL;
    UbrDataStatusQMsg *ubrDataStatusQ = NULL;
    UbrTx tx;
    Socket *socket = g_socketMgr.table[fd];
    if (socket == NULL) {
        errno = EBADF;
        return HLC_ERR;
    }
    if (socket->status != SOCKET_STATUS_CONNECTED) {
        if (!socket->closeFlag) {
            HLC_LOG_WARN("Tcp socket is not ready, status=%d, fd=%d.", socket->status, socket->fd);
            socket->closeFlag = 1;
        }
        return HLC_ERR;
    }

    if (socket->type == SOCKET_TYPE_TCP_CLIENT || socket->type == SOCKET_TYPE_TCP_SERVER) {
        tcpComSocket = GET_TCP_COM_SOCKET(socket);
        if (tcpComSocket->trx == NULL || tcpComSocket->trx->localShm.addr == NULL) {
            HLC_LOG_ERROR("Trx is not ready.");
            return HLC_ERR;
        }

        tx = tcpComSocket->trx->ubrTx;
        ubrDataStatusQ = (UbrDataStatusQMsg*)(tx.localDataStatusQ.addr);
        uint32_t tail = ubrDataStatusQ->tail;
        uint32_t cap = tx.capacity;
        uint32_t remainChunkNum = (tx.writePos > tail) ? (tail + cap - tx.writePos) : (tail - tx.writePos);
        if (remainChunkNum > 0) {
            return HLC_OK;
        }
    }
    return HLC_ERR;
}

STATIC RETURN_CODE IsFdExcept(int fd)
{
    Socket *socket = g_socketMgr.table[fd];
    if (socket == NULL) {
        errno = EBADF;
        return HLC_ERR;
    }

    if (socket->status == SOCKET_STATUS_CLOSED) {
        return HLC_OK;
    }

    return HLC_ERR;
}

static void Setfd(int fd, fd_set *src, fd_set *dst)
{
    if (src != NULL && FD_ISSET(fd, src)) {
        FD_SET(fd, dst);
    }
}

static void CopySysArgs(HLC_FD_SET *sysSelectArgs, SYS_SELECT_PARAMS *hlcselectArgs)
{
    FD_ZERO(&sysSelectArgs->rdset);
    FD_ZERO(&sysSelectArgs->wrset);
    FD_ZERO(&sysSelectArgs->exset);
    for (int fd = 0; fd < hlcselectArgs->maxfd; fd++) {
        if (g_socketMgr.table[fd] != NULL) {
            continue;
        }
        Setfd(fd, hlcselectArgs->rdset, &sysSelectArgs->rdset);
        Setfd(fd, hlcselectArgs->wrset, &sysSelectArgs->wrset);
        Setfd(fd, hlcselectArgs->exset, &sysSelectArgs->exset);
    }
}

static inline void CopyFdSet(HLC_FD_SET *dest, HLC_FD_SET *src, int maxFd)
{
    FD_ZERO(&dest->rdset);
    FD_ZERO(&dest->wrset);
    FD_ZERO(&dest->exset);
    for (int fd = 0; fd < maxFd; fd++) {
        Setfd(fd, &src->rdset, &dest->rdset);
        Setfd(fd, &src->wrset, &dest->wrset);
        Setfd(fd, &src->exset, &dest->exset);
    }
}

static bool IsClosedHlcFdInSelect(int fd, const HLC_FD_SET *sysSelectArgs, const SYS_SELECT_PARAMS *hlcselectArgs)
{
    bool inRdSet = hlcselectArgs->rdset != NULL && FD_ISSET(fd, hlcselectArgs->rdset);
    bool inWrSet = hlcselectArgs->wrset != NULL && FD_ISSET(fd, hlcselectArgs->wrset);
    bool inExSet = hlcselectArgs->exset != NULL && FD_ISSET(fd, hlcselectArgs->exset);
 
    bool isHlcFd = (inRdSet && !FD_ISSET(fd, &sysSelectArgs->rdset)) ||
                   (inWrSet && !FD_ISSET(fd, &sysSelectArgs->wrset)) ||
                   (inExSet && !FD_ISSET(fd, &sysSelectArgs->exset));
    if (!isHlcFd) {
        return false;
    }
 
    return g_socketMgr.table == NULL || (uint32_t)fd >= g_socketMgr.capacity || g_socketMgr.table[fd] == NULL;
}

STATIC void SelectEventProcess(HLC_FD_SET *sysSelectArgs, SYS_SELECT_PARAMS *hlcselectArgs,
                               HLC_FD_SET *hlcFdset, int *readyFd)
{
    for (int fd = 0; fd < hlcselectArgs->maxfd; fd++) {
        if (IsClosedHlcFdInSelect(fd, sysSelectArgs, hlcselectArgs)) {
            errno = EBADF;
            *readyFd = HLC_ERR;
            HLC_LOG_INFO("HLC fd was closed while selecting, fd=%d.", fd);
            return;
        }
        if (hlcselectArgs->rdset != NULL && FD_ISSET(fd, hlcselectArgs->rdset)) {
            if (IsFdReadable(fd) == HLC_OK) {
                FD_SET(fd, &hlcFdset->rdset);
                (*readyFd)++;
            } else {
                FD_CLR(fd, &hlcFdset->rdset);
            }
        }
        if (hlcselectArgs->wrset != NULL && FD_ISSET(fd, hlcselectArgs->wrset)) {
            if (IsFdWriteable(fd) == HLC_OK) {
                FD_SET(fd, &hlcFdset->wrset);
                (*readyFd)++;
            } else {
                FD_CLR(fd, &hlcFdset->wrset);
            }
        }
        if (hlcselectArgs->exset != NULL && FD_ISSET(fd, hlcselectArgs->exset)) {
            if (IsFdExcept(fd) == HLC_OK) {
                FD_SET(fd, &hlcFdset->exset);
                (*readyFd)++;
            } else {
                FD_CLR(fd, &hlcFdset->exset);
            }
        }
    }

    struct timeval timeout;
    timeout.tv_sec = 0;
    timeout.tv_usec = 0;

    int rc = hlc_nic_select(hlcselectArgs->maxfd, &sysSelectArgs->rdset, &sysSelectArgs->wrset,
        &sysSelectArgs->exset, &timeout);
    if (rc < 0) {
        HLC_LOG_ERROR("Select wait system call failed. errno=%d", errno);
        *readyFd = rc;
        return;
    }

    *readyFd += rc;
}

STATIC void ClearArgs(SYS_SELECT_PARAMS *selectArgs)
{
    if (selectArgs->rdset != NULL) {
        FD_ZERO(selectArgs->rdset);
    }
    if (selectArgs->wrset != NULL) {
        FD_ZERO(selectArgs->wrset);
    }
    if (selectArgs->exset != NULL) {
        FD_ZERO(selectArgs->exset);
    }
}

static void MergeFdSets(HLC_FD_SET *sysSelectArgs, SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset)
{
    ClearArgs(hlcselectArgs);

    for (int fd = 0; fd < hlcselectArgs->maxfd; fd++) {
        Setfd(fd, &hlcFdset->rdset, hlcselectArgs->rdset);
        Setfd(fd, &hlcFdset->wrset, hlcselectArgs->wrset);
        Setfd(fd, &hlcFdset->exset, hlcselectArgs->exset);

        Setfd(fd, &sysSelectArgs->rdset, hlcselectArgs->rdset);
        Setfd(fd, &sysSelectArgs->wrset, hlcselectArgs->wrset);
        Setfd(fd, &sysSelectArgs->exset, hlcselectArgs->exset);
    }
}

STATIC int HlcSelectBlockMode(SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset,
    HLC_FD_SET *sysSelectArgs, HLC_FD_SET *tmpSysSelectArgs)
{
    int readyFd = 0;
    MUXER_BLOCK_STATE state = GetMuxerBlockState();
    uint64_t spinEndTime = GetCurNanoSeconds() + (uint64_t)g_hlcConfig->muxerSpinUsec * USEC_TO_NSEC;
    uint32_t sleepTime = 1;

    while (1) {
        CopyFdSet(tmpSysSelectArgs, sysSelectArgs, hlcselectArgs->maxfd);
        switch (state) {
            case MUXER_POLLING:
                SelectEventProcess(tmpSysSelectArgs, hlcselectArgs, hlcFdset, &readyFd);
                break;
            case MUXER_SPINNING:
                SelectEventProcess(tmpSysSelectArgs, hlcselectArgs, hlcFdset, &readyFd);
                state = spinEndTime < GetCurNanoSeconds() ? MUXER_SLEEPING : state;
                break;
            case MUXER_SLEEPING:
                usleep(sleepTime);
                sleepTime = (sleepTime << 1) > g_hlcConfig->muxerMaxUsleep ?
                    g_hlcConfig->muxerMaxUsleep : (sleepTime << 1);
                state = MUXER_SPINNING;
                break;
            default:
                HLC_LOG_ERROR("Block mode select state is error.");
                return HLC_ERR;
        }

        if (readyFd != 0) {
            return readyFd;
        }
    }
}

STATIC int HlcSelectTimeoutMode(SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset,
    HLC_FD_SET *sysSelectArgs, HLC_FD_SET *tmpSysSelectArgs)
{
    int readyFd = 0;
    uint64_t timeoutStamp = GetCurNanoSeconds() + (uint64_t)(hlcselectArgs->timeout->tv_sec * SEC_TO_NSEC +
        hlcselectArgs->timeout->tv_usec * USEC_TO_NSEC);

    do {
        CopyFdSet(tmpSysSelectArgs, sysSelectArgs, hlcselectArgs->maxfd);
        SelectEventProcess(tmpSysSelectArgs, hlcselectArgs, hlcFdset, &readyFd);
    } while (readyFd == 0 && timeoutStamp > GetCurNanoSeconds());

    return readyFd;
}

int HlcSelect(SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset)
{
    // maxfd为0且三个fdset都为空，直接返回0，是否为空在入参校验已经做了检查
    if (hlcselectArgs->maxfd == 0) {
        return 0;
    }
    // 复制一份参数供sys_select调用
    HLC_FD_SET sysSelectArgs;
    CopySysArgs(&sysSelectArgs, hlcselectArgs);
    HLC_FD_SET tmpSysSelectArgs;
    int readyFd = (hlcselectArgs->timeout == NULL) ?
        HlcSelectBlockMode(hlcselectArgs, hlcFdset, &sysSelectArgs, &tmpSysSelectArgs) :
        HlcSelectTimeoutMode(hlcselectArgs, hlcFdset, &sysSelectArgs, &tmpSysSelectArgs);
    if (readyFd == HLC_ERR) {
        return HLC_ERR;
    }
    CopyFdSet(&sysSelectArgs, &tmpSysSelectArgs, hlcselectArgs->maxfd);
    MergeFdSets(&sysSelectArgs, hlcselectArgs, hlcFdset);
    return readyFd;
}

RETURN_CODE ValidateSelectArgs(int maxfd, struct timeval *timeout)
{
    // 检查maxfd参数
    if (maxfd < 0 || maxfd > FD_SETSIZE || maxfd >= (int)g_socketMgr.capacity) {
        errno = EINVAL;
        HLC_LOG_ERROR("Invalid maxfd arg, maxfd=%d", maxfd);
        return HLC_ERR;
    }

    // 检查timeout
    if (timeout != NULL) {
        if (timeout->tv_sec < 0 || timeout->tv_usec < 0 || timeout->tv_usec >= 1000000U) {
            errno = EFAULT;
            HLC_LOG_ERROR("Invalid timeout arg.");
            return HLC_ERR;
        }
    }

    return HLC_OK;
}

void InitSelectArgs(int maxfd, fd_set *rdset, fd_set *wrset, fd_set *exset, struct timeval *timeout,
                    SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset)
{
    FD_ZERO(&hlcFdset->rdset);
    FD_ZERO(&hlcFdset->wrset);
    FD_ZERO(&hlcFdset->exset);
    hlcselectArgs->maxfd = maxfd;
    hlcselectArgs->rdset = rdset;
    hlcselectArgs->wrset = wrset;
    hlcselectArgs->exset = exset;
    hlcselectArgs->timeout = timeout;
}
