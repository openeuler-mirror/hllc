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

#ifndef SOCKET_MGR_H_
#define SOCKET_MGR_H_

#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "socket_def.h"
#include "sock_unix.h"
#include "common.h"

// 对外暴露hlc劫持标准接口的方法申明
#define HLC_MK_DECL(ret, fn, args) extern ret hlc_##fn args
#include "declare_syscall.h.tmpl"

// Linux平台SOCK_NONBLOCK与O_NONBLOCK等价
static inline bool IsSocketNonBlock(int interfaceFlag, int socketFlag)
{
    return (((uint32_t)interfaceFlag & MSG_DONTWAIT) != 0U) ||
           (((uint32_t)socketFlag & SOCK_NONBLOCK) != 0U);
}

#ifdef __cplusplus
extern "C"
{
#endif

#define WAIT_UNLOCK_TIME_US 1000

typedef struct {
    Socket **table;
    uint32_t capacity;
    pthread_mutex_t lock;   // 保护table的读与epoll在途引用获取，避免close并发释放导致的UAF
} SocketMgr;

// 对外暴露socket table
extern SocketMgr g_socketMgr;

RETURN_CODE SocketMgrInit(void);
void SocketMgrResetLockAfterFork(void);
void SocketMgrDeInit(void);
int MpaCloseFd(int fd);
/* 仅拆除 HLC 侧接管状态，保留内核 fd（dup2/dup3 覆盖 newfd 时使用） */
int MpaDetachFd(int fd);

#ifdef __cplusplus
}
#endif
#endif // SOCKET_MGR_H_