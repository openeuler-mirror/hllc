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
        HLC_LOG_ERROR("Fd is greater than socketMgt.capacity.");
        return NULL;
    }

    return g_socketMgr.table[fd];
}

static RETURN_CODE IsFdReadable(int fd)
{
    Socket *socket = NULL;
    TcpComSocket *tcpComSocket = NULL;
    TcpListenSocket *tcpListenSocket = NULL;

    socket = LookupSocketByFd(fd);
    if (socket == NULL) {
        return HLC_ERR;
    }

    switch (socket->type) {
        case SOCKET_TYPE_TCP_LISTEN:
            if (socket->status != SOCKET_STATUS_LISTENED) {
                HLC_DEBUG_LOG("Socket is in wrong status, status=%d", socket->status);
                return HLC_ERR;
            }
            tcpListenSocket = (TcpListenSocket*)socket;
            return IsUbrListenerNeedProcess(tcpListenSocket->listener, 0);
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER:
            if (socket->status != SOCKET_STATUS_CONNECTED && socket->status != SOCKET_STATUS_CLOSING) {
                HLC_DEBUG_LOG("Socket is in wrong status, status=%d", socket->status);
                return HLC_ERR;
            }
            tcpComSocket = (TcpComSocket*)socket;
            return IsUbrTrxNeedProcess(tcpComSocket->trx, 0);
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
        HLC_DEBUG_LOG("Socket is in wrong status, status=%d", socket->status);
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

static void SelectEventProcess(SYS_SELECT_PARAMS *selectArgs, HLC_FD_SET *hlcFdset, int *readyFd)
{
    for (int fd = 0; fd < selectArgs->maxfd; fd++) {
        if (selectArgs->rdset != NULL && FD_ISSET(fd, selectArgs->rdset)) {
            if (IsFdReadable(fd) == HLC_OK) {
                FD_SET(fd, &hlcFdset->rdset);
                (*readyFd)++;
            } else {
                FD_CLR(fd, &hlcFdset->rdset);
            }
        }
        if (selectArgs->wrset != NULL && FD_ISSET(fd, selectArgs->wrset)) {
            if (IsFdWriteable(fd) == HLC_OK) {
                FD_SET(fd, &hlcFdset->wrset);
                (*readyFd)++;
            } else {
                FD_CLR(fd, &hlcFdset->wrset);
            }
        }
        if (selectArgs->exset != NULL && FD_ISSET(fd, selectArgs->exset)) {
            if (IsFdExcept(fd) == HLC_OK) {
                FD_SET(fd, &hlcFdset->exset);
                (*readyFd)++;
            } else {
                FD_CLR(fd, &hlcFdset->exset);
            }
        }
    }

    int rc = sys_select(selectArgs->maxfd, selectArgs->rdset, selectArgs->wrset,
                        selectArgs->exset, selectArgs->timeout);
    if (rc < 0) {
        HLC_LOG_ERROR("Epoll wait system call failed. errno=%d", rc);
        *readyFd = rc;
        return;
    }

    *readyFd += rc;
}

static void MergeFdSets(SYS_SELECT_PARAMS *selectArgs, HLC_FD_SET *hlcFdset)
{
    if (hlcFdset == NULL) {
        return;
    }

    for (int fd = 0; fd < selectArgs->maxfd; fd++) {
        if (selectArgs->rdset != NULL && FD_ISSET(fd, &hlcFdset->rdset)) {
            FD_SET(fd, selectArgs->rdset);
        }

        if (selectArgs->wrset != NULL && FD_ISSET(fd, &hlcFdset->wrset)) {
            FD_SET(fd, selectArgs->wrset);
        }

        if (selectArgs->exset != NULL && FD_ISSET(fd, &hlcFdset->exset)) {
            FD_SET(fd, selectArgs->exset);
        }
    }
}

int HlcSelect(SYS_SELECT_PARAMS *selectArgs, HLC_FD_SET *hlcFdset)
{
    int readyFd = 0;
    if (selectArgs->timeout == NULL) {
        // 阻塞模式
        while (readyFd == 0) {
            SelectEventProcess(selectArgs, hlcFdset, &readyFd);
            if (readyFd != 0) {
                break;
            }
            usleep(1); // [tmp] 后续修改为阶段式轮询 (1.忙轮询 2.间歇轮询)
        }
    } else {
        // 非阻塞模式
        uint64_t timeoutStamp = GetCurNanoSeconds() + (uint64_t)(selectArgs->timeout->tv_sec * SEC_TO_NSEC +
                                selectArgs->timeout->tv_usec * USEC_TO_NSEC);
        do {
            SelectEventProcess(selectArgs, hlcFdset, &readyFd);
        } while (readyFd == 0 && timeoutStamp > GetCurNanoSeconds());
    }

    MergeFdSets(selectArgs, hlcFdset);

    return readyFd;
}

RETURN_CODE ValidateSelectArgs(int maxfd, struct timeval *timeout)
{
    // 检查maxfd参数
    if (maxfd < 0 || maxfd > FD_SETSIZE) {
        HLC_LOG_ERROR("invalid maxfd arg.");
        return HLC_ERR;
    }
    // fd_set可以全部为空，跳过检查

    // 检查timeout
    if (timeout != NULL) {
        if (timeout->tv_sec < 0 || timeout->tv_usec < 0 || timeout->tv_usec >= 1000000U) {
            HLC_LOG_ERROR("invalid timeout arg.");
            return HLC_ERR;
        }
    }

    return HLC_OK;
}

void InitSelectArgs(int maxfd, fd_set *rdset, fd_set *wrset, fd_set *exset, struct timeval *timeout,
                    SYS_SELECT_PARAMS *selectArgs)
{
    selectArgs->maxfd = maxfd;
    selectArgs->rdset = rdset;
    selectArgs->wrset = wrset;
    selectArgs->exset = exset;
    selectArgs->timeout = timeout;
}
