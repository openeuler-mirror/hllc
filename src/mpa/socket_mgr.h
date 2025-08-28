/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef SOCKET_MGR_H_
#define SOCKET_MGR_H_

#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "socket_def.h"
#include "sock_unix.h"
#include "common.h"

// 对外暴露hlc劫持标准接口的方法申明
#define HLC_MK_DECL(ret, fn, args) extern ret hlc_##fn args
#include "declare_syscall.h.tmpl"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct {
    Socket **table;
    uint32_t capacity;
} SocketMgr;

typedef struct {
    uint8_t *map;
    uint32_t capacity;
} PortMap;

// 对外暴露socket table
extern SocketMgr g_socketMgr;
extern PortMap g_portMap;

RETURN_CODE SocketMgrInit(void);
void SocketMgrDeInit(void);

#ifdef __cplusplus
}
#endif
#endif // SOCKET_MGR_H_