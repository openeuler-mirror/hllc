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