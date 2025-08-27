/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef MPA_EPOLL_H_
#define MPA_EPOLL_H_

#include <sys/epoll.h>
#include <stdint.h>
#include <pthread.h>
#include "common.h"
#include "socket_def.h"

#ifdef __cplusplus
#include <atomic>
using AtomicInt = std::atomic<int>;
#define ATOMIC_STORE(var, value) var.store(value)
#define ATOMIC_LOAD(var) var.load()
#define ATOMIC_ADD(var, value) var.fetch_add(value)
#define ATOMIC_SUB(var, value) var.fetch_sub(value)
#else
#include <stdatomic.h>
typedef atomic_int AtomicInt;
#define ATOMIC_STORE(var, value) atomic_init(&(var), value)
#define ATOMIC_LOAD(var) atomic_load(&(var))
#define ATOMIC_ADD(var, value) atomic_fetch_add(&(var), value)
#define ATOMIC_SUB(var, value) atomic_fetch_sub(&(var), value)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int fd;
    struct epoll_event event;
} EpItem;

typedef struct EpListNode {
    EpItem epItem;
    struct EpListNode *prev;
    struct EpListNode *next;
} EpListNode;

typedef struct {
    EpListNode *head;   // 头哨兵节点 (不存储数据)
    EpListNode *tail;   // 尾哨兵节点 (不存储数据)
} EpList;

typedef struct {
    pthread_mutex_t mtx;    // 业务互斥量
    int quit;               // 1 = 要求所有等待者退出
    AtomicInt cnt;         // 记录当前想要尝试获取锁的数量
} EpollMtx;

typedef struct {
    EpList *waitList;
    EpList *rdllist;
    EpollMtx mtx;
    int epfd;
} EventPoll;

typedef struct {
    Socket sock;    // 借用type字段区分类型
    EventPoll ep;   // 用户态epoll信息
} EpollSocket;      // 借用g_socketMgr存储用户态epoll信息

int EpollCreate(int epfd);
int EpollCtl(int epfd, int op, int fd, struct epoll_event *event);
int EpollWait(int epfd, struct epoll_event *events, int maxevents, int timeout);

RETURN_CODE EpollMtxInit(EpollMtx *epMtx);
void EpollMtxDestroy(EpollMtx *epMtx);
int EpollMtxLock(EpollMtx *epMtx);
void EpollMtxUnLock(EpollMtx *epMtx);

EpList *EpollListInit(void);
void EpollListDestroy(EpList *epList);

/**
 * @description: 创建新的数据节点并将其插入到epList的尾部
 * @param *epList [in] 管理epoll的链表
 * @param epItem [in] 需要添加的fd信息
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE EpollListInsert(EpList *epList, EpItem epItem);

/**
 * @description: 从epList中删除指定fd的信息
 * @param *epList [in] 管理epoll的链表
 * @param fd [in] 需要删除的fd
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE EpollListRemove(EpList *epList, int fd);
/**
 * @description: 替换EpList中的epoll事件信息
 * @param *epList [in] 需要修改的eplist
 * @param epItem [in] 用于替换的epoll事件信息
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE EpollListReplace(EpList *epList, EpItem epItem);
/**
 * @description: 新增EpList中的epoll事件信息
 * @param *epList [in] 需要修改的eplist
 * @param fd [in] 需要修改的fd
 * @param epEvent [in] 需要新增的epoll事件信息
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
void EpollListModify(EpList *epList, int fd, uint32_t epEvent);
RETURN_CODE IsExistInEpollList(EpList *epList, int fd);

#ifdef __cplusplus
}
#endif

#endif // MPA_EPOLL_H_