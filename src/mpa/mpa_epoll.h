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

#ifndef MPA_EPOLL_H_
#define MPA_EPOLL_H_

#include <sys/epoll.h>
#include <stdint.h>
#include <pthread.h>
#include "common.h"
#include "socket_def.h"
#include "hlc_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MUXER_POLLING,
    MUXER_SPINNING,
    MUXER_SLEEPING,
} MUXER_BLOCK_STATE;

typedef enum {
    EPOLL_NODE_USED,
    EPOLL_NODE_FREE,
} EpollNodeStatus;

static inline MUXER_BLOCK_STATE GetMuxerBlockState(void)
{
    if (g_hlcConfig->muxerMaxUsleep == 0) {
        return MUXER_POLLING;
    }
    return MUXER_SPINNING;
}

typedef struct {
    int fd;
    struct epoll_event event;
} EpItem;

typedef struct EpListNode {
    EpItem epItem;
    struct EpListNode *prev;
    struct EpListNode *next;
    EpollNodeStatus status;
} EpListNode;

typedef struct {
    EpListNode *head;   // 头哨兵节点 (不存储数据)
    EpListNode *tail;   // 尾哨兵节点 (不存储数据)
    pthread_spinlock_t spinLock;    // 业务互斥量
    uint32_t length;
} EpList;

typedef struct {
    EpList *waitList;
    EpList *rdllist;
    AtomicBool quit;        // true = 要求所有等待者退出
    AtomicUint cnt;         // 记录当前想要尝试获取锁的数量
    AtomicInt sysFdCnt;    // 记录当前系统fd数量
    int epfd;
} EventPoll;

typedef struct {
    Socket sock;    // 借用type字段区分类型
    EventPoll ep;   // 用户态epoll信息
} EpollSocket;      // 借用g_socketMgr存储用户态epoll信息

#define GET_EPOLL_SOCKET(sockPtr) \
    (EpollSocket *)((uint8_t *)(sockPtr) - __builtin_offsetof(EpollSocket, sock))

int EpollCreate(int epfd);
int EpollCtlSysFd(int epfd, int op);
int EpollCtl(int epfd, int op, int fd, Socket *targetSocket, struct epoll_event *event);
int EpollWait(int epfd, struct epoll_event *events, int maxevents, int timeout, const sigset_t *sigmask);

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
RETURN_CODE IsExistInEpollList(EpList *epList, int fd, struct epoll_event *event);

#ifdef __cplusplus
}
#endif

#endif // MPA_EPOLL_H_