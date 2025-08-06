/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <sys/socket.h>
#include <netinet/in.h>
#include <stddef.h>
#include <dlfcn.h>
#include <unistd.h>
#include <stdio.h>
#include <stdint.h>
#include "common.h"
#include "sock_unix.h"

#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#define HLC_MK_DECL(ret, fn, args) ret (*sys_##fn) args = NULL
#include "declare_syscall.h.tmpl"

static uint32_t g_isSysApiLoaded = 0;

RETURN_CODE InitSyscall(void)
{
    if (g_isSysApiLoaded > 0) {
        return HLC_OK; // has been loaded
    }

    // dlopen加载函数
    void* dlhandle;
    const char* lib = "/usr/lib64/libc.so.6";
    dlhandle = dlopen(lib, RTLD_NOW | RTLD_GLOBAL);
    if (dlhandle == 0) {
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
        if (sys_##fn == NULL) {                 \
            return HLC_ERR;                     \
        }                                       \
    } while (0)
#include "declare_syscall.h.tmpl"

    dlclose(dlhandle);
    g_isSysApiLoaded = 1;
    return HLC_OK;
}