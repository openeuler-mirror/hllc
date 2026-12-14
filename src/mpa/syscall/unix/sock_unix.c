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

#include <sys/socket.h>
#include <netinet/in.h>
#include <stddef.h>
#include <dlfcn.h>
#include <unistd.h>
#include <stdio.h>
#include <stdbool.h>
#include "log.h"
#include "common.h"
#include "sock_unix.h"

#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#define HLC_MK_DECL(ret, fn, args) ret (*sys_##fn) args = NULL
#include "declare_syscall.h.tmpl"

static volatile bool g_isSysApiLoaded = false;
static const char* g_commonPaths[] = {
    // Ubuntu/Debian x86_64
    "/usr/lib/x86_64-linux-gnu/libc.so.6",
    "/lib/x86_64-linux-gnu/libc.so.6",

    // openEuler/CentOS/RHEL x86_64
    "/usr/lib64/libc.so.6",
    "/lib64/libc.so.6",

    // Ubuntu/Debian arm64
    "/usr/lib/aarch64-linux-gnu/libc.so.6",
    "/lib/aarch64-linux-gnu/libc.so.6",

    // 通用路径
    "/usr/lib/libc.so.6",
    "/lib/libc.so.6",
    NULL
};

RETURN_CODE InitSyscall(void)
{
    if (g_isSysApiLoaded) {
        return HLC_OK; // has been loaded
    }

    // dlopen加载函数
    void* dlhandle = NULL;
    for (int i = 0; g_commonPaths[i] != NULL; i++) {
        dlhandle = dlopen(g_commonPaths[i], RTLD_NOW | RTLD_GLOBAL | RTLD_NODELETE);
        if (dlhandle != 0) {
            break;
        }
    }
    if (dlhandle == NULL) {
        return HLC_ERR;
    }
#define HLC_MK_DECL_OPTIONAL(ret, fn, args) \
    do {                                    \
        sys_##fn = dlsym(dlhandle, #fn);    \
    } while (0)

#define HLC_MK_DECL(ret, fn, args)              \
    do {                                        \
        if (sys_##fn != NULL) {                 \
            break;                              \
        }                                       \
        HLC_MK_DECL_OPTIONAL(ret, fn, args);    \
        if (CheckFn(dlhandle, sys_##fn, #fn) != HLC_OK) { \
            return HLC_ERR;                               \
        }                                       \
    } while (0)
#include "declare_syscall.h.tmpl"

    (void)dlclose(dlhandle);
    g_isSysApiLoaded = true;
    return HLC_OK;
}