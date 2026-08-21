/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SOCK_UNIX_H_
#define SOCK_UNIX_H_

#include <sys/socket.h>
#include <sys/epoll.h>
#include <sys/poll.h>
#include "common.h"

#define HLC_MK_DECL(ret, fn, args) extern ret (*sys_##fn) args
#include "declare_syscall.h.tmpl"

RETURN_CODE InitSyscall(void);
#endif // SOCK_UNIX_H_