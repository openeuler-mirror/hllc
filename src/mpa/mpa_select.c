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
#include "mpa_select.h"

typedef enum {
    POLL_READ,
    POLL_WRITE,
    POLL_EXCEPT,
    POLL_ERR,
} POLL_TYPE;

static Socket *LookupSocketByFd(int fd)
{
    if (fd > (int)g_socketMgr.capacity) {
        errno = EINVAL;
        HLC_LOG_ERROR("Fd is greater than socketMgt.capacity.");
        return NULL;
    }

    if (g_socketMgr.table[fd] == NULL) {
        errno = EBADF;
        return NULL;
    }

    return g_socketMgr.table[fd];
}

static RETURN_CODE IsFdReadable(int fd)
{
    Socket *socket = NULL;
    TcpComSocket *tcpComSocket = NULL;
    TcpListenSocket *tcpListenSocket = NULL;
    UdpSocket *udpSocket = NULL;

    socket = LookupSocketByFd(fd);
    if (socket == NULL) {
        return HLC_ERR;
    }

    switch (socket->type) {
        case SOCKET_TYPE_TCP_LISTEN:
            if (socket->status != SOCKET_STATUS_LISTENED) {
                HLC_LOG_ERROR("Socket is in wrong status, status=%d, fd=%d.", socket->status, socket->fd);
                return HLC_ERR;
            }
            tcpListenSocket = (TcpListenSocket*)socket;
            return IsUbrListenerNeedProcess(tcpListenSocket->listener, 0);
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER:
            if (socket->status != SOCKET_STATUS_CONNECTED) {
                HLC_LOG_ERROR("Socket is in wrong status, status=%d, fd=%d.", socket->status, socket->fd);
                return HLC_ERR;
            }
            tcpComSocket = (TcpComSocket*)socket;
            return IsUbrTrxNeedProcess(tcpComSocket->trx, 0);
        case SOCKET_TYPE_UDP:
            if (socket->status == SOCKET_STATUS_CLOSING || socket->status == SOCKET_STATUS_CLOSED) {
                HLC_LOG_ERROR("Socket is in wrong status, status=%d, fd=%d.", socket->status, socket->fd);
                return HLC_ERR;
            }
            udpSocket = (UdpSocket *)socket;
            return UdpSocketInEventReady(udpSocket, 0);
            break;
        default:
            break;
    }

    return HLC_ERR;
}

static RETURN_CODE IsFdWriteable(int fd)
{
    TcpComSocket *tcpComSocket = NULL;
    UbrDataStatusQMsg *ubrDataStatusQ = NULL;
    UbrTx tx;
    Socket *socket = LookupSocketByFd(fd);
    if (socket == NULL) {
        return HLC_ERR;
    }
    if (socket->status != SOCKET_STATUS_CONNECTED) {
        HLC_LOG_ERROR("Socket is in wrong status, status=%d", socket->status);
        return HLC_ERR;
    }

    if (socket->type == SOCKET_TYPE_TCP_CLIENT || socket->type == SOCKET_TYPE_TCP_SERVER) {
        tcpComSocket = (TcpComSocket*)socket;
        if (tcpComSocket->trx == NULL || tcpComSocket->trx->localShm.addr == NULL) {
            HLC_LOG_ERROR("Trx is not ready.");
            return HLC_ERR;
        }

        tx = tcpComSocket->trx->ubrTx;
        ubrDataStatusQ = (UbrDataStatusQMsg*)(tx.localDataStatusQ.addr);
        uint32_t tail = ubrDataStatusQ->tail;
        uint32_t cap = tx.capacity;
        uint32_t remainChunkNum = (tx.writePos >= tail) ? (tail + cap - tx.writePos) :
                                  (tail - tx.writePos);
        if (remainChunkNum > 0) {
            return HLC_OK;
        }
    }
    return HLC_ERR;
}

static RETURN_CODE IsFdExcept(int fd)
{
    Socket *socket = LookupSocketByFd(fd);
    if (socket == NULL) {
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

static void CopySysArgs(SYS_SELECT_PARAMS *sysSelectArgs, SYS_SELECT_PARAMS *hlcselectArgs)
{
    sysSelectArgs->maxfd = hlcselectArgs->maxfd;
    FD_ZERO(sysSelectArgs->rdset);
    FD_ZERO(sysSelectArgs->wrset);
    FD_ZERO(sysSelectArgs->exset);
    for (int fd = 0; fd < hlcselectArgs->maxfd; fd++) {
        if (LookupSocketByFd(fd) != NULL) {
            continue;
        }
        Setfd(fd, hlcselectArgs->rdset, sysSelectArgs->rdset);
        Setfd(fd, hlcselectArgs->wrset, sysSelectArgs->wrset);
        Setfd(fd, hlcselectArgs->exset, sysSelectArgs->exset);
    }
}

static void SelectEventProcess(SYS_SELECT_PARAMS *sysSelectArgs, SYS_SELECT_PARAMS *hlcselectArgs,
                               HLC_FD_SET *hlcFdset, int *readyFd)
{
    CopySysArgs(sysSelectArgs, hlcselectArgs);
    for (int fd = 0; fd < hlcselectArgs->maxfd; fd++) {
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

    int rc = sys_select(sysSelectArgs->maxfd, sysSelectArgs->rdset, sysSelectArgs->wrset,
                        sysSelectArgs->exset, &timeout);
    if (rc < 0) {
        HLC_LOG_ERROR("Epoll wait system call failed. errno=%d", rc);
        *readyFd = rc;
        return;
    }

    *readyFd += rc;
}

static void ClearArgs(SYS_SELECT_PARAMS *selectArgs)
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

static void MergeFdSets(SYS_SELECT_PARAMS *sysSelectArgs, SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset)
{
    if (hlcFdset == NULL) {
        return;
    }
    ClearArgs(hlcselectArgs);

    for (int fd = 0; fd < hlcselectArgs->maxfd; fd++) {
        Setfd(fd, &hlcFdset->rdset, hlcselectArgs->rdset);
        Setfd(fd, &hlcFdset->wrset, hlcselectArgs->wrset);
        Setfd(fd, &hlcFdset->exset, hlcselectArgs->exset);

        Setfd(fd, sysSelectArgs->rdset, hlcselectArgs->rdset);
        Setfd(fd, sysSelectArgs->wrset, hlcselectArgs->wrset);
        Setfd(fd, sysSelectArgs->exset, hlcselectArgs->exset);
    }
}

int HlcSelect(SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset)
{
    // maxfd为0且三个fdset都为空，直接返回0，是否为空在入参校验已经做了检查
    if (hlcselectArgs->maxfd == 0) {
        return 0;
    }
    // 复制一份参数供sys_select调用
    int readyFd = 0;
    SYS_SELECT_PARAMS sysSelectArgs = {0};
    sysSelectArgs.rdset = (fd_set *)malloc(sizeof(fd_set));
    if (sysSelectArgs.rdset == NULL) {
        HLC_LOG_ERROR("Memory allocation for rdset failed\n");
        return HLC_ERR;
    }
    sysSelectArgs.wrset = (fd_set *)malloc(sizeof(fd_set));
    if (sysSelectArgs.wrset == NULL) {
        HLC_LOG_ERROR("Memory allocation for wrset failed\n");
        FREE_PTR(sysSelectArgs.rdset); // 释放已分配的内存
        return HLC_ERR;
    }
    sysSelectArgs.exset = (fd_set *)malloc(sizeof(fd_set));
    if (sysSelectArgs.exset == NULL) {
        HLC_LOG_ERROR("Memory allocation for exset failed\n");
        FREE_PTR(sysSelectArgs.rdset); // 释放已分配的内存
        FREE_PTR(sysSelectArgs.wrset); // 释放已分配的内存
        return HLC_ERR;
    }

    if (hlcselectArgs->timeout == NULL) {
        // 阻塞模式
        while (readyFd == 0) {
            SelectEventProcess(&sysSelectArgs, hlcselectArgs, hlcFdset, &readyFd);
            if (readyFd != 0) {
                break;
            }
            usleep(1); // [tmp] 后续修改为阶段式轮询 (1.忙轮询 2.间歇轮询)
        }
    } else {
        // 非阻塞模式
        uint64_t timeoutStamp = GetCurNanoSeconds() + (uint64_t)(hlcselectArgs->timeout->tv_sec * SEC_TO_NSEC +
                                hlcselectArgs->timeout->tv_usec * USEC_TO_NSEC);
        do {
            SelectEventProcess(&sysSelectArgs, hlcselectArgs, hlcFdset, &readyFd);
        } while (readyFd == 0 && timeoutStamp > GetCurNanoSeconds());
    }

    MergeFdSets(&sysSelectArgs, hlcselectArgs, hlcFdset);

    FREE_PTR(sysSelectArgs.rdset);
    FREE_PTR(sysSelectArgs.wrset);
    FREE_PTR(sysSelectArgs.exset);
    return readyFd;
}

static RETURN_CODE IsFdsetNull(fd_set *fdset)
{
    if (fdset == NULL) {
        return HLC_OK;
    }

    for (int fd = 0; fd < FD_SETSIZE; fd++) {
        if (FD_ISSET(fd, fdset)) {
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

RETURN_CODE ValidateSelectArgs(int maxfd, struct timeval *timeout,
                               fd_set *rdset, fd_set *wrset, fd_set *exset)
{
    // 检查maxfd参数
    if (maxfd < 0 || maxfd > FD_SETSIZE) {
        errno = EINVAL;
        HLC_LOG_ERROR("invalid maxfd arg, maxfd=%d", maxfd);
        return HLC_ERR;
    }

    if (maxfd == 0 && (IsFdsetNull(rdset) == HLC_ERR ||
        IsFdsetNull(wrset) == HLC_ERR || IsFdsetNull(exset) == HLC_ERR)) {
        errno = EINVAL;
        HLC_LOG_ERROR("invalid maxfd arg, maxfd=%d", maxfd);
        return HLC_ERR;
    }

    // fd_set可以全部为空，跳过检查

    // 检查timeout
    if (timeout != NULL) {
        if (timeout->tv_sec < 0 || timeout->tv_usec < 0 || timeout->tv_usec >= 1000000U) {
            errno = EFAULT;
            HLC_LOG_ERROR("invalid timeout arg.");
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
