/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <sys/epoll.h>
#include <stdio.h>
#include <pthread.h>
#include <errno.h>
#include "thread_lock.h"
#include "sock_unix.h"
#include "hlc_config.h"
#include "socket_def.h"
#include "tcp_socket_def.h"
#include "socket_mgr.h"
#include "ubr_listener.h"
#include "ubr_trx.h"
#include "mpa_epoll.h"

#define MSEC_TO_NSEC 1000000
#define WAIT_UNLOCK_TIME_US 10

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
    int rc = EpollMtxInit(&epSocket->ep.mtx);
    if (UNLIKELY(rc != HLC_OK)) {
        HLC_LOG_ERROR("Init mutex failed, epoll fd=%d.", epfd);
        EpollListDestroy(epSocket->ep.waitList);
        epSocket->ep.waitList = NULL;
        EpollListDestroy(epSocket->ep.rdllist);
        epSocket->ep.rdllist = NULL;
        FREE_PTR(epSocket);
        return HLC_ERR;
    }
    g_socketMgr.table[epfd] = (Socket *)epSocket;
    return HLC_OK;
}

int EpollCtl(int epfd, int op, int fd, struct epoll_event *event)
{
    EpollSocket *epSocket = (EpollSocket *)g_socketMgr.table[epfd];
    EventPoll *eventPoll = &epSocket->ep;
    EpItem epItem = {.fd = fd, .event = *event};

    switch (op) {
        case EPOLL_CTL_ADD: {
            if (IsExistInEpollList(eventPoll->waitList, epItem.fd) == HLC_OK) {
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
            return EpollListRemove(eventPoll->waitList, fd);
        }
        case EPOLL_CTL_MOD: {
            RETURN_CODE rc = EpollListReplace(eventPoll->waitList, epItem);
            if (UNLIKELY(rc != HLC_OK)) {
                HLC_LOG_ERROR("Hlc epoll ctl modify invalid fd. epoll fd=%d, ctl fd=%d.", epfd, fd);
                return rc;
            }
            return HLC_OK;
        }
        default:
            errno = EINVAL;
            HLC_LOG_ERROR("The input epoll ctl op is invalid. op=%d", op);
            return HLC_ERR;
    }
    return HLC_OK;
}

STATIC int ReadEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket)
{
    switch (socket->type) {
        case SOCKET_TYPE_TCP_LISTEN: {
            if (socket->status != SOCKET_STATUS_LISTENED) {
                HLC_LOG_ERROR("Listen socket is not ready, fd=%d, current status=%d", socket->status);
                return HLC_ERR;
            }
            TcpListenSocket *tcpListen = (TcpListenSocket *)socket;
            if (IsUbrListenerNeedProcess(tcpListen->listener, epItem.event.events) != HLC_OK) {
                return HLC_ERR;
            }
            if (IsExistInEpollList(eventPoll->rdllist, epItem.fd) == HLC_OK) {
                EpollListModify(eventPoll->rdllist, epItem.fd, EPOLLIN);
                return HLC_OK;
            }
            RETURN_CODE rc = EpollListInsert(eventPoll->rdllist, epItem);
            if (UNLIKELY(rc != HLC_OK)) {
                HLC_LOG_ERROR("Failed to insert event into rdllist. fd=%d.", epItem.fd);
                return rc;
            }
            return HLC_OK;
        }
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER: {
            if (socket->status != SOCKET_STATUS_CONNECTED && socket->status != SOCKET_STATUS_CLOSING) {
                HLC_LOG_ERROR("Communication socket is not ready, current status=%d", socket->status);
                return HLC_ERR;
            }
            TcpComSocket *tcpComm = (TcpComSocket *)socket;
            if (IsUbrTrxNeedProcess(tcpComm->trx, epItem.event.events) != HLC_OK) {
                return HLC_ERR;
            }
            if (IsExistInEpollList(eventPoll->rdllist, epItem.fd) == HLC_OK) {
                EpollListModify(eventPoll->rdllist, epItem.fd, EPOLLIN);
                return HLC_OK;
            }
            RETURN_CODE rc = EpollListInsert(eventPoll->rdllist, epItem);
            if (UNLIKELY(rc != HLC_OK)) {
                HLC_LOG_ERROR("Failed to insert event into rdllist. fd=%d.", epItem.fd);
                return rc;
            }
            return HLC_OK;
        }
        default:
            HLC_LOG_ERROR("Invalid socket type. type=%d", socket->type);
            return HLC_ERR;
    }
    return HLC_ERR;
}

STATIC void EpollEventProcess(EventPoll *eventPoll, struct epoll_event *events, int maxevents, int *rdCnt)
{
    EpListNode *curNode = eventPoll->waitList->head->next;
    while (curNode != eventPoll->waitList->tail) {
        int fd = curNode->epItem.fd;
        Socket *socket = g_socketMgr.table[fd];
        if (socket == NULL) {
            continue;
        }
        if (curNode->epItem.event.events & EPOLLIN) {
            if (ReadEventProcess(eventPoll, curNode->epItem, socket) == HLC_OK) {
                ++(*rdCnt);
            }
        }
        if (curNode->epItem.event.events & EPOLLOUT) {
            HLC_LOG_WARN_LIMIT("EPOLLOUT is not supported, fd=%d", fd);
        }
        if (curNode->epItem.event.events & EPOLLHUP) {
            HLC_LOG_WARN_LIMIT("EPOLLHUP is not supported, fd=%d", fd);
        }
        curNode = curNode->next;
    }
    *rdCnt = *rdCnt > maxevents ? maxevents : *rdCnt;
    curNode = eventPoll->rdllist->head->next;
    for (int i = 0; i < *rdCnt && curNode != eventPoll->rdllist->tail; ++i) {
        // 从就绪队列中copy到用户的events中去
        events[i] = curNode->epItem.event;
        EpListNode *delNode = curNode;
        curNode = curNode->next;
        EpollListRemove(eventPoll->rdllist, delNode->epItem.fd);
    }
    if (*rdCnt == maxevents) {
        return;
    }
    int rc = sys_epoll_wait(eventPoll->epfd, events + *rdCnt, maxevents - *rdCnt, 0);
    if (UNLIKELY(rc == HLC_ERR)) {
        HLC_LOG_ERROR("Epoll wait system call failed. errno=%d", errno);
        *rdCnt = HLC_ERR;
        return;
    }
    *rdCnt += rc;
}

int EpollWait(int epfd, struct epoll_event *events, int maxevents, int timeout)
{
    EpollSocket *epSocket = (EpollSocket *)g_socketMgr.table[epfd];
    EventPoll *eventPoll = &epSocket->ep;
    int rdCnt = 0;
    if (timeout == -1) {  // 阻塞模式epoll_wait
        while (rdCnt == 0) {
            EpollEventProcess(eventPoll, events, maxevents, &rdCnt);
            if (rdCnt != 0) {
                break;
            }
            usleep(1);  // [tmp] 后续修改为阶段式轮询 (1.忙轮询 2.间歇轮询)
        }
    } else {  // 非阻塞模式epoll_wait
        uint64_t timeoutStamp = GetCurNanoSeconds() + (uint64_t)timeout * MSEC_TO_NSEC;
        do {
            EpollEventProcess(eventPoll, events, maxevents, &rdCnt);
        } while (rdCnt == 0 && timeoutStamp > GetCurNanoSeconds());
    }
    return rdCnt;
}

RETURN_CODE EpollMtxInit(EpollMtx *epMtx)
{
    if (UNLIKELY(pthread_mutex_init(&epMtx->mtx, NULL) != 0)) {
        HLC_LOG_ERROR("Epoll mutex init failed.");
        return HLC_ERR;
    }
    epMtx->quit = 0;
    ATOMIC_INIT(epMtx->cnt, 0);
    return HLC_OK;
}

void EpollMtxDestroy(EpollMtx *epMtx)
{
    // 1. 置位 quit=1
    pthread_mutex_lock(&epMtx->mtx);
    epMtx->quit = 1;
    pthread_mutex_unlock(&epMtx->mtx);
    // 2. 等待所有尝试获取锁的操作退出
    while (ATOMIC_LOAD(epMtx->cnt) > 0) {
        usleep(WAIT_UNLOCK_TIME_US);
    }
    // 3. 现在保证没人再等待这把锁
    pthread_mutex_destroy(&epMtx->mtx);
}

int EpollMtxLock(EpollMtx *epMtx)
{
    ATOMIC_ADD(epMtx->cnt, 1);
    pthread_mutex_lock(&epMtx->mtx);
    if (epMtx->quit) {                       // 主线程要求退出
        pthread_mutex_unlock(&epMtx->mtx);
        ATOMIC_SUB(epMtx->cnt, 1);
        return HLC_ERR;                      // 通知调用者退出
    }
    return HLC_OK;
}

void EpollMtxUnLock(EpollMtx *epMtx)
{
    pthread_mutex_unlock(&epMtx->mtx);
    ATOMIC_SUB(epMtx->cnt, 1);
}

EpList *EpollListInit(void)
{
    EpList *epList = (EpList *)malloc(sizeof(EpList));
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_ERROR("Init epoll list allocate memoty failed.");
        return NULL;
    }
    epList->head = (EpListNode *)malloc(sizeof(EpListNode));
    epList->tail = (EpListNode *)malloc(sizeof(EpListNode));
    if (UNLIKELY(epList->head == NULL || epList->tail == NULL)) {
        HLC_LOG_ERROR("Init epoll list allocate memoty failed.");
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
    epList->tail->prev->next = newNode;
    epList->tail->prev = newNode;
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

RETURN_CODE IsExistInEpollList(EpList *epList, int fd)
{
    if (UNLIKELY(epList == NULL)) {
        HLC_LOG_ERROR("Epoll list is null.");
        return HLC_ERR;
    }
    EpListNode *curNode = epList->head->next;
    while (curNode != epList->tail) {
        if (curNode->epItem.fd == fd) {
            return HLC_OK;
        }
        curNode = curNode->next;
    }
    return HLC_ERR;
}
