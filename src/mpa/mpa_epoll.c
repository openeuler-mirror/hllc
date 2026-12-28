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

#include "common.h"
#include <sys/epoll.h>
#include <stdio.h>
#include <pthread.h>
#include <errno.h>
#include <stdbool.h>
#include "thread_lock.h"
#include "sock_unix.h"
#include "socket_def.h"
#include "tcp_socket_def.h"
#include "udp_sock_def.h"
#include "udp_mgr.h"
#include "socket_mgr.h"
#include "ubr_listener.h"
#include "ubr_trx.h"
#include "mpa_epoll_util.h"
#include "sock_dispatcher.h"
#include "mpa_epoll.h"

int EpollCreate(int epfd)
{
    EpollSocket *epSocket = (EpollSocket *)malloc(sizeof(EpollSocket));
    if (UNLIKELY(epSocket == NULL)) {
        HLC_LOG_ERROR("Create epoll allocate memory failed, epoll fd=%d.", epfd);
        errno = ENOMEM;
        return HLC_ERR;
    }
    epSocket->sock.type = SOCKET_TYPE_EPOLL;
    epSocket->ep.epfd = epfd;
    epSocket->ep.waitList = EpollListInit();
    epSocket->ep.rdllist = EpollListInit();
    if (UNLIKELY(epSocket->ep.waitList == NULL || epSocket->ep.rdllist == NULL)) {
        HLC_LOG_ERROR("Create epoll list failed, epoll fd=%d.", epfd);
        EpollListDestroy(epSocket->ep.waitList);
        epSocket->ep.waitList = NULL;
        EpollListDestroy(epSocket->ep.rdllist);
        epSocket->ep.rdllist = NULL;
        FREE_PTR(epSocket);
        errno = ENOMEM;
        return HLC_ERR;
    }
    ATOMIC_INIT(epSocket->ep.cnt, 0);
    ATOMIC_INIT(epSocket->ep.quit, false);
    ATOMIC_INIT(epSocket->ep.sysFdCnt, 0);
    ATOMIC_INIT(epSocket->sock.epInUse, 0);
    epSocket->sock.refCount = 1;
    int rc = pthread_mutex_init(&epSocket->sock.lock, NULL);
    if (UNLIKELY(rc != 0)) {
        HLC_LOG_ERROR("Failed to init epoll socket lock. epoll fd=%d, rc=%d, err=%s.", epfd, rc, HLC_STRERROR(rc));
        EpollListDestroy(epSocket->ep.waitList);
        epSocket->ep.waitList = NULL;
        EpollListDestroy(epSocket->ep.rdllist);
        epSocket->ep.rdllist = NULL;
        FREE_PTR(epSocket);
        return HLC_ERR;
    }
    // 写表需持表锁, 与epoll_ctl/prepare的表锁读取、close的表锁内置空互斥, 避免数据竞争
    LOCK_GUARD(g_socketMgr.lock);
    g_socketMgr.table[epfd] = &(epSocket->sock);
    return HLC_OK;
}

int EpollCtlSysFd(int epfd, int op)
{
    if (UNLIKELY(g_socketMgr.table[epfd] == NULL)) {
        HLC_LOG_ERROR("Hlc epoll ctl input invalid epfd, epoll fd=%d.", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    EpollSocket *epSocket = GET_EPOLL_SOCKET(g_socketMgr.table[epfd]);
    EventPoll *eventPoll = &epSocket->ep;
    SPIN_LOCK_GUARD(eventPoll->waitList->spinLock);
    if (op == EPOLL_CTL_ADD) {
        ATOMIC_ADD(epSocket->ep.sysFdCnt, 1);
    } else if (op == EPOLL_CTL_DEL) {
        if (ATOMIC_LOAD(epSocket->ep.sysFdCnt) > 0) {
            ATOMIC_SUB(epSocket->ep.sysFdCnt, 1);
        }
    }
    return HLC_OK;
}

int EpollCtl(int epfd, int op, int fd, Socket *targetSocket, struct epoll_event *event)
{
    if (UNLIKELY(g_socketMgr.table[epfd] == NULL)) {
        HLC_LOG_ERROR("Hlc epoll ctl input invalid epfd, epoll fd=%d.", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    EpollSocket *epSocket = GET_EPOLL_SOCKET(g_socketMgr.table[epfd]);
    EventPoll *eventPoll = &epSocket->ep;
    SPIN_LOCK_GUARD(eventPoll->waitList->spinLock);
    switch (op) {
        case EPOLL_CTL_ADD: {
            EpItem epItem = {.fd = fd, .event = *event};
            if (IsExistInEpollList(eventPoll->waitList, epItem.fd, NULL) == HLC_OK) {
                errno = EEXIST;
                return HLC_ERR;
            }
            RETURN_CODE rc = EpollListInsert(eventPoll->waitList, epItem);
            if (UNLIKELY(rc != HLC_OK)) {
                return rc;
            }
            return HLC_OK;
        }
        case EPOLL_CTL_DEL: {
            if (fd >= 0 && fd < (int)g_socketMgr.capacity && g_socketMgr.table[fd] != NULL) {
                ATOMIC_STORE(g_socketMgr.table[fd]->isAsyncConnectFailed, false);
            }
            return EpollListRemove(eventPoll->waitList, fd);
        }
        case EPOLL_CTL_MOD: {
            EpItem epItem = {.fd = fd, .event = *event};
            RETURN_CODE rc = EpollListReplace(eventPoll->waitList, epItem);
            if (UNLIKELY(rc != HLC_OK)) {
                HLC_LOG_ERROR("Hlc epoll ctl modify invalid fd. epoll fd=%d, ctl fd=%d.", epfd, fd);
                return rc;
            }
            // 使用调用方在表锁内获取的引用, 不再锁外重读table[fd], 避免与close并发释放socket导致UAF
            if (targetSocket != NULL &&
                (targetSocket->type == SOCKET_TYPE_TCP_CLIENT || targetSocket->type == SOCKET_TYPE_TCP_SERVER)) {
                TcpComSocket *tcpComm = GET_TCP_COM_SOCKET(targetSocket);
                if (tcpComm->trx != NULL) {
                    tcpComm->trx->ubrTx.epLastCap = 0;
                }
            }
            return HLC_OK;
        }
        default:
            errno = EINVAL;
            HLC_LOG_ERROR("The input epoll ctl op is invalid. op=%d, epfd=%d.", op, epfd);
            return HLC_ERR;
    }
}

STATIC RETURN_CODE AddEventIntoRdList(EpList *rdllist, EpItem epItem, uint32_t epEvent)
{
    if (UNLIKELY(rdllist == NULL)) {
        HLC_LOG_ERROR("Add event into rdllist failed, rdllist is null.");
        return HLC_ERR;
    }
    SPIN_LOCK_GUARD(rdllist->spinLock);
    if (IsExistInEpollList(rdllist, epItem.fd, NULL) == HLC_OK) {
        EpollListModify(rdllist, epItem.fd, epEvent);
        return HLC_OK;
    }
    EpItem retEpItem = {.fd = epItem.fd, .event.events = epEvent, .event.data = epItem.event.data};
    RETURN_CODE rc = EpollListInsert(rdllist, retEpItem);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Failed to insert event into rdllist. fd=%d.", epItem.fd);
        return rc;
    }
    return HLC_OK;
}

STATIC int TcpListenEpInProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    if (socket->status != SOCKET_STATUS_LISTENED) {
        HLC_LOG_WARN("Listen socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        if (socket->closeType == UBR_SEND_CLOSE) {
            return MPA_MUXER_DEL_CURNODE;
        }
        return HLC_ERR;
    }
    TcpListenSocket *tcpListen = GET_TCP_LISTEN_SOCKET(socket);
    RETURN_CODE rc = IsUbrListenerNeedProcess(tcpListen->listener, epItem.event.events);
    if (rc != HLC_OK) {
        return rc;
    }
    rc = AddEventIntoRdList(eventPoll->rdllist, epItem, EPOLLIN);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Add epoll event into rdllist failed. fd=%d.", epItem.fd);
    }
    return rc;
}

STATIC int TcpCommEpInProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    RETURN_CODE rc = HLC_OK;
    TcpComSocket *tcpComm = GET_TCP_COM_SOCKET(socket);
    do {
        if (socket->status == SOCKET_STATUS_CONNECTING) {
            return MPA_MUXER_NOT_READY;
        }
        
        if (socket->status >= SOCKET_STATUS_CLOSING && socket->closeType == UBR_CALL_BACK_CLOSE) { // 需补充shutdown状态判断
            if (!(epItem.event.events & EPOLLET)) {
                break;
            }
            if (socket->closeFlag) {
                return MPA_MUXER_NOT_READY;
            }
            socket->closeFlag = 1;
            break;
        }
        if (socket->status != SOCKET_STATUS_CONNECTED) {
            if (socket->closeType == UBR_SEND_CLOSE) {
                return MPA_MUXER_DEL_CURNODE;
            }
            // 非阻塞建链未完成/已失败待上报时, 保留节点以等待EPOLLHUP事件上报
            // (hllc建链失败后状态为终态CLOSED, 须凭失败标记放行, 否则节点先被IN判死导致HUP无法上报)
            if ((socket->sflag & SOCK_NONBLOCK) &&
                (socket->status < SOCKET_STATUS_CLOSING || ATOMIC_LOAD(socket->isAsyncConnectFailed))) {
                return MPA_MUXER_NOT_READY;
            }
            HLC_LOG_WARN("Tcp socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
            return HLC_ERR;
        }
        rc = IsUbrTrxReadable(tcpComm->trx, epItem.event.events);
        if (rc != HLC_OK) {
            return rc;
        }
    } while (0);
    rc = AddEventIntoRdList(eventPoll->rdllist, epItem, EPOLLIN);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Add epoll event into rdllist failed. fd=%d.", epItem.fd);
    }
    return rc;
}

STATIC int UdpEpInProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    if (socket->status == SOCKET_STATUS_CLOSING || socket->status == SOCKET_STATUS_CLOSED) {
        HLC_LOG_WARN("Udp socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        if (socket->closeType == UBR_SEND_CLOSE) {
            return MPA_MUXER_DEL_CURNODE;
        }
        return HLC_ERR;
    }
    UdpSocket *udpSocket = GET_UDP_SOCKET(socket);
    RETURN_CODE rc = UdpSocketInEventReady(udpSocket, epItem.event.events);
    if (rc != HLC_OK) {
        return rc;
    }
    rc = AddEventIntoRdList(eventPoll->rdllist, epItem, EPOLLIN);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Add epoll event into rdllist failed. fd=%d.", epItem.fd);
    }
    return rc;
}

STATIC int EpInEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    switch (socket->type) {
        case SOCKET_TYPE_TCP_LISTEN:
            return TcpListenEpInProcess(eventPoll, epItem, socket);
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER:
            return TcpCommEpInProcess(eventPoll, epItem, socket);
        case SOCKET_TYPE_UDP:
            return UdpEpInProcess(eventPoll, epItem, socket);
        case SOCKET_TYPE_TCP:
            return HLC_RETRY;
        default:
            HLC_LOG_ERROR("Invalid socket type. type=%d, fd=%d.", socket->type, socket->fd);
            return HLC_ERR;
    }
}

STATIC int TcpCommEpOutProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    if (socket->status == SOCKET_STATUS_CONNECTING) {
        HLC_LOG_WARN("Tcp socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        return MPA_MUXER_NOT_READY;
    }
    
    if (socket->status != SOCKET_STATUS_CONNECTED) {
        if (socket->closeType == UBR_SEND_CLOSE) {
            return MPA_MUXER_DEL_CURNODE;
        }
        if (socket->sflag & SOCK_NONBLOCK) {    // 非阻塞模式可能之后建链完成, 不能判死
            return MPA_MUXER_NOT_READY;
        }
        HLC_LOG_WARN("Tcp socket is not ready, fd=%d, current status=%d", socket->fd, socket->status);
        return HLC_ERR;
    }
    TcpComSocket *tcpComm = GET_TCP_COM_SOCKET(socket);
    RETURN_CODE rc = IsUbrTrxWriteable(tcpComm->trx, epItem.event.events);
    if (rc != HLC_OK) {
        return rc;
    }
    rc = AddEventIntoRdList(eventPoll->rdllist, epItem, EPOLLOUT);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Add epoll event into rdllist failed. fd=%d.", epItem.fd);
    }
    return rc;
}

STATIC int EpOutEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    switch (socket->type) {
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER:
            return TcpCommEpOutProcess(eventPoll, epItem, socket);
        case SOCKET_TYPE_TCP:
            return HLC_RETRY;
        case SOCKET_TYPE_TCP_LISTEN:
            return HLC_RETRY;
        default:
            HLC_LOG_ERROR("Invalid socket type. type=%d, fd=%d.", socket->type, socket->fd);
            return HLC_ERR;
    }
}

STATIC int TcpCommEpHupProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    // 仅非阻塞建链失败(状态已置终态CLOSED)时才上报HUP, 避免误报
    if (socket->status != SOCKET_STATUS_CLOSED || !ATOMIC_LOAD(socket->isAsyncConnectFailed)) {
        return MPA_MUXER_NOT_READY;
    }
    ATOMIC_STORE(socket->isAsyncConnectFailed, false);
    RETURN_CODE rc = AddEventIntoRdList(eventPoll->rdllist, epItem, EPOLLHUP);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Add epoll event into rdllist failed. fd=%d.", epItem.fd);
    }
    return rc;
}

STATIC int EpHupEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    switch (socket->type) {
        case SOCKET_TYPE_TCP:
        case SOCKET_TYPE_TCP_CLIENT:
            return TcpCommEpHupProcess(eventPoll, epItem, socket);
        case SOCKET_TYPE_TCP_LISTEN:
        case SOCKET_TYPE_TCP_SERVER:
        case SOCKET_TYPE_UDP:
            return MPA_MUXER_NOT_READY;
        default:
            HLC_LOG_WARN_LIMIT("EPOLLHUP is not supported, fd=%d, type=%d", socket->fd, socket->type);
            return HLC_ERR;
    }
}

/* 处理 waitList 中的无效 fd：重新加回 sys epoll，然后从 waitList 移除节点 */
static void EpollHandleInvalidFd(EventPoll *eventPoll, EpListNode *curNode, int fd)
{
    HLC_LOG_WARN("Invalid fd in epoll wait list, epfd=%d, fd=%d, data=%016llx",
                 eventPoll->epfd, fd, curNode->epItem.event.data.u64);

    struct epoll_event event = {0};
    event.events = curNode->epItem.event.events;
    event.data = curNode->epItem.event.data;
    int rc = hlc_nic_epoll_ctl(eventPoll->epfd, EPOLL_CTL_ADD, fd, &event);
    HLC_LOG_INFO("sys_epoll_ctl .fd = %d, rc = %d, event=%u", fd, rc, event.events);

    (void)EpollListRemove(eventPoll->waitList, fd);
}

/* 处理单个节点的 EPOLLIN / EPOLLOUT / EPOLLHUP 事件 */
static void EpollProcessEvents(EventPoll *eventPoll, EpListNode *curNode,
                               Socket *socket, int fd)
{
    if (curNode->epItem.event.events & EPOLLIN) {
        RETURN_CODE rc = EpInEventProcess(eventPoll, curNode->epItem, socket);
        if (rc == HLC_ERR) {
            HLC_LOG_WARN("Invalid fd in epoll wait list, epfd=%d, fd=%d.", eventPoll->epfd, fd);
            curNode->status = EPOLL_NODE_FREE;
            return;
        } else if (rc == MPA_MUXER_DEL_CURNODE) {
            (void)EpollListRemove(eventPoll->waitList, fd);
            return;
        }
    }
    if (curNode->epItem.event.events & EPOLLOUT) {
        RETURN_CODE rc = EpOutEventProcess(eventPoll, curNode->epItem, socket);
        if (rc == HLC_ERR) {
            HLC_LOG_WARN("Invalid fd in epoll wait list, epfd=%d, fd=%d.", eventPoll->epfd, fd);
            curNode->status = EPOLL_NODE_FREE;
            return;
        } else if (rc == MPA_MUXER_DEL_CURNODE) {
            (void)EpollListRemove(eventPoll->waitList, fd);
            return;
        }
    }
    if (curNode->epItem.event.events & EPOLLHUP) {
        RETURN_CODE rc = EpHupEventProcess(eventPoll, curNode->epItem, socket);
        if (rc == HLC_ERR) {
            HLC_LOG_WARN("Invalid fd in epoll wait list, epfd=%d, fd=%d.", eventPoll->epfd, fd);
            curNode->status = EPOLL_NODE_FREE;
            return;
        } else if (rc == MPA_MUXER_DEL_CURNODE) {
            (void)EpollListRemove(eventPoll->waitList, fd);
            return;
        }
    }
}

STATIC void HlcEpollProcess(EventPoll *eventPoll)
{
    SPIN_LOCK_GUARD(eventPoll->waitList->spinLock);
    EpListNode *curNode = eventPoll->waitList->head->next;
    EpListNode *nextNode = NULL;
    for (; curNode != eventPoll->waitList->tail; curNode = nextNode) {
        nextNode = curNode->next;
        int fd = curNode->epItem.fd;
        // 与MpaCloseFd协调: close在表锁内置空table[fd]并等待epInUse归零后才释放socket。
        // 此处必须在表锁内读取table[fd]并递增epInUse取得在途引用, 否则close可能并发释放
        // 后置空前的socket, 造成已释放指针的解引用(UAF)。释放引用在循环体末尾统一进行。
        pthread_mutex_lock(&g_socketMgr.lock);
        Socket *socket = g_socketMgr.table[fd];
        if (socket != NULL) {
            ATOMIC_ADD(socket->epInUse, 1);
        }
        pthread_mutex_unlock(&g_socketMgr.lock);
        if (socket == NULL) {
            EpollHandleInvalidFd(eventPoll, curNode, fd);
            continue;
        }
        if (curNode->status != EPOLL_NODE_FREE) {
            EpollProcessEvents(eventPoll, curNode, socket, fd);
        }
        // 处理完毕释放途中引用; 原子递减无需持表锁, 不会与close持表锁等待epInUse归零互锁
        ATOMIC_SUB(socket->epInUse, 1);
    }
}

STATIC void EpollEventProcess(EventPoll *eventPoll, struct epoll_event *events, int maxevents, int *rdCnt,
    const sigset_t *sigmask)
{
    HlcEpollProcess(eventPoll);
    {
        SPIN_LOCK_GUARD(eventPoll->rdllist->spinLock);
        uint32_t readyNum = eventPoll->rdllist->length;
        readyNum = readyNum > (uint32_t)maxevents ? (uint32_t)maxevents : readyNum;
        EpListNode *curNode = eventPoll->rdllist->head->next;
        for (uint32_t i = 0; i < readyNum && curNode != eventPoll->rdllist->tail; ++i, ++(*rdCnt)) {
            // 从就绪队列中copy到用户的events中去
            events[i] = curNode->epItem.event;
            EpListNode *delNode = curNode;
            curNode = curNode->next;
            (void)EpollListRemove(eventPoll->rdllist, delNode->epItem.fd);
        }
    }
    if (*rdCnt == maxevents) {
        return;
    }
    if (ATOMIC_LOAD(eventPoll->sysFdCnt) > 0) {
        int rc = hlc_nic_epoll_pwait(eventPoll->epfd, events + *rdCnt, maxevents - *rdCnt, 0, sigmask);
        if (UNLIKELY(rc == HLC_ERR)) {
            HLC_LOG_ERROR("Epoll wait system call failed. errno=%d, epfd=%d.", errno, eventPoll->epfd);
            *rdCnt = HLC_ERR;
            return;
        }
        *rdCnt += rc;
    }
}

static int EpollWaitBlockMode(EpollSocket *epSocket, EventPoll *eventPoll,
    struct epoll_event *events, int maxevents, const sigset_t *sigmask)
{
    MUXER_BLOCK_STATE state = GetMuxerBlockState();
    uint64_t spinEndTime = GetCurNanoSeconds() + (uint64_t)g_hlcConfig->muxerSpinUsec * USEC_TO_NSEC;
    uint32_t sleepTime = 1;
    int rdCnt = 0;
    while (1) {
        if (UNLIKELY(ATOMIC_LOAD(epSocket->ep.quit))) {
            HLC_LOG_ERROR("Epoll wait must be quit. epfd=%d.", epSocket->sock.fd);
            errno = EBADF;
            return HLC_ERR;
        }
        switch (state) {
            case MUXER_POLLING:
            case MUXER_SPINNING:
                EpollEventProcess(eventPoll, events, maxevents, &rdCnt, sigmask);
                state = spinEndTime < GetCurNanoSeconds() ? MUXER_SLEEPING : state;
                break;
            case MUXER_SLEEPING:
                usleep(sleepTime == 0 ? 1 : sleepTime);
                sleepTime = (sleepTime << 1) > g_hlcConfig->muxerMaxUsleep ?
                    g_hlcConfig->muxerMaxUsleep : (sleepTime << 1);
                state = MUXER_SPINNING;
                break;
            default:
                HLC_LOG_ERROR("Block mode epoll state is error. epfd=%d, state=%d.",
                    epSocket->sock.fd, state);
                return HLC_ERR;
        }
        if (rdCnt != 0) {
            return rdCnt;
        }
    }
}

static int EpollWaitNonblockMode(EpollSocket *epSocket, EventPoll *eventPoll,
    struct epoll_event *events, int maxevents, int timeout, const sigset_t *sigmask)
{
    uint64_t timeoutStamp = GetCurNanoSeconds() + (uint64_t)timeout * MSEC_TO_NSEC;
    int rdCnt = 0;
    do {
        if (UNLIKELY(ATOMIC_LOAD(epSocket->ep.quit))) {
            HLC_LOG_ERROR("Epoll wait must be quit. epfd=%d.", epSocket->sock.fd);
            errno = EBADF;
            return HLC_ERR;
        }
        EpollEventProcess(eventPoll, events, maxevents, &rdCnt, sigmask);
    } while (rdCnt == 0 && timeoutStamp > GetCurNanoSeconds());
    return rdCnt;
}

int EpollWait(int epfd, struct epoll_event *events, int maxevents, int timeout, const sigset_t *sigmask)
{
    // 重读table可能因dup后部分关闭(refCount>0)被置NULL，必须做NULL校验后再取epSocket，
    // 否则GET_EPOLL_SOCKET(NULL)经offsetof减法得到野地址；非NULL即本fd仍未真正关闭的同一存活对象
    Socket *socket = g_socketMgr.table[epfd];
    if (UNLIKELY(socket == NULL)) {
        HLC_LOG_ERROR("Hlc epoll wait input invalid epfd, epoll fd=%d.", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    EpollSocket *epSocket = GET_EPOLL_SOCKET(socket);
    EventPoll *eventPoll = &epSocket->ep;
    if (timeout == -1) {  // 阻塞模式epoll_wait
        return EpollWaitBlockMode(epSocket, eventPoll, events, maxevents, sigmask);
    }
    // 非阻塞模式epoll_wait
    return EpollWaitNonblockMode(epSocket, eventPoll, events, maxevents, timeout, sigmask);
}

EpList *EpollListInit(void)
{
    EpList *epList = (EpList *)malloc(sizeof(EpList));
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_ERROR("Init epoll list allocate memoty failed.");
        return NULL;
    }
    if (UNLIKELY(pthread_spin_init(&epList->spinLock, PTHREAD_PROCESS_PRIVATE) != 0)) {
        HLC_LOG_ERROR("Epoll list spin lock init failed.");
        FREE_PTR(epList);
        return NULL;
    }
    epList->head = (EpListNode *)malloc(sizeof(EpListNode));
    epList->tail = (EpListNode *)malloc(sizeof(EpListNode));
    if (UNLIKELY(epList->head == NULL || epList->tail == NULL)) {
        HLC_LOG_ERROR("Init epoll list allocate memoty failed.");
        pthread_spin_destroy(&epList->spinLock);
        FREE_PTR(epList->head);
        FREE_PTR(epList->tail);
        FREE_PTR(epList);
        return NULL;
    }
    // 初始化哨兵链接关系
    epList->head->prev = NULL;
    epList->head->next = epList->tail;
    epList->tail->prev = epList->head;
    epList->tail->next = NULL;
    epList->length = 0;
    return epList;
}

void EpollListDestroy(EpList *epList)
{
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_INFO("Epoll list is null, not need to destroy.");
        return;
    }
    EpListNode *curNode = epList->head->next;
    while (curNode != epList->tail) {
        EpListNode *next = curNode->next;
        FREE_PTR(curNode);
        curNode = next;
    }
    pthread_spin_destroy(&epList->spinLock);
    FREE_PTR(epList->head);
    FREE_PTR(epList->tail);
    FREE_PTR(epList);
}

RETURN_CODE EpollListInsert(EpList *epList, EpItem epItem)
{
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_ERROR("Epoll list is null.");
        return HLC_ERR;
    }
    EpListNode *newNode = (EpListNode *)malloc(sizeof(EpListNode));
    if (UNLIKELY(newNode == NULL)) {
        HLC_LOG_ERROR("Insert epoll list allocate memory failed.");
        errno = ENOMEM;
        return HLC_ERR;
    }

    newNode->epItem = epItem;
    newNode->prev = epList->tail->prev;
    newNode->next = epList->tail;
    newNode->status = EPOLL_NODE_USED;
    epList->tail->prev->next = newNode;
    epList->tail->prev = newNode;
    epList->length++;
    return HLC_OK;
}

RETURN_CODE EpollListRemove(EpList *epList, int fd)
{
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_ERROR("Epoll list is null.");
        return HLC_ERR;
    }

    EpListNode *curNode = epList->head->next;
    while (curNode != epList->tail) {
        if (curNode->epItem.fd != fd) {
            curNode = curNode->next;
            continue;
        }
        curNode->prev->next = curNode->next;
        curNode->next->prev = curNode->prev;
        FREE_PTR(curNode);
        epList->length--;
        return HLC_OK;
    }
    errno = ENOENT;
    return HLC_ERR;
}

RETURN_CODE EpollListReplace(EpList *epList, EpItem epItem)
{
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_ERROR("Epoll list is null.");
        return HLC_ERR;
    }

    EpListNode *curNode = epList->head->next;
    while (curNode != epList->tail) {
        if (curNode->epItem.fd != epItem.fd) {
            curNode = curNode->next;
            continue;
        }
        curNode->epItem = epItem;
        return HLC_OK;
    }
    errno = ENOENT;
    return HLC_ERR;
}

void EpollListModify(EpList *epList, int fd, uint32_t epEvent)
{
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_ERROR("Epoll list is null.");
        return;
    }

    EpListNode *curNode = epList->head->next;
    while (curNode != epList->tail) {
        if (curNode->epItem.fd != fd) {
            curNode = curNode->next;
            continue;
        }
        curNode->epItem.event.events |= epEvent;
        return;
    }
}

RETURN_CODE IsExistInEpollList(EpList *epList, int fd, struct epoll_event *event)
{
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_ERROR("Epoll list is null.");
        return HLC_ERR;
    }

    EpListNode *curNode = epList->head->next;
    while (curNode != epList->tail) {
        if (curNode->epItem.fd == fd) {
            if (event != NULL) {
                event->data.u64 = curNode->epItem.event.data.u64;
                event->events = curNode->epItem.event.events;
            }
            return HLC_OK;
        }
        curNode = curNode->next;
    }
    return HLC_ERR;
}
