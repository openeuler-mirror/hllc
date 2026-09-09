/*
* Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
*/

#include <sys/socket.h>
#include <sys/epoll.h>
#include <sys/poll.h>
#include <netinet/in.h>
#include <stddef.h>
#include <dlfcn.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include "log.h"
#include "common.h"
#include "hlc_config.h"
#include "sock_yusur.h"

#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#define HLC_MK_DECL(ret, fn, args) ret (*yus_##fn) args = NULL
#include "declare_syscall.h.tmpl"

static volatile bool g_isYusApiLoaded = false;
RETURN_CODE InitYuscall(void)
{
    if (g_isYusApiLoaded) {
        return HLC_OK;
    }

    if (g_hlcConfig->nicType != NIC_TYPE_YUS) {
        HLC_LOG_INFO("Nic type is %d, will skip yusur's api loading", g_hlcConfig->nicType);
        return HLC_OK;
    }
    char *canonicalPath = realpath(g_hlcConfig->yusLibPath, NULL);
    if (canonicalPath == NULL) {
        HLC_LOG_WARN("libinstanta.so realpath failed");
        return HLC_OK;
    }
    void* dlhandle = dlopen(canonicalPath, RTLD_NOW | RTLD_GLOBAL | RTLD_DEEPBIND);
    free(canonicalPath);
    if (dlhandle == 0) {
        HLC_LOG_WARN("dlopen libinstanta.so failed");
        return HLC_OK;
    }

#define HLC_MK_DECL_OPTIONAL(ret, fn, args) \
    do {                                    \
        yus_##fn = dlsym(dlhandle, #fn);    \
    } while (0)

#define HLC_MK_DECL(ret, fn, args)              \
    do {                                        \
        if (yus_##fn != NULL) {                 \
            break;                              \
        }                                       \
        HLC_MK_DECL_OPTIONAL(ret, fn, args);    \
        if (yus_##fn == NULL) {                 \
            return HLC_ERR;                     \
        }                                       \
    } while (0)
#include "declare_syscall.h.tmpl"

    dlclose(dlhandle);

    g_isYusApiLoaded = true;
    HLC_LOG_INFO("Init yuscall api success.");
    return HLC_OK;
}