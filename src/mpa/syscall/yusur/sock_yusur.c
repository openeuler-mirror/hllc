/*
 * Copyright (c) 2026 Huawei Technologies Co., Ltd.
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
#include <sys/epoll.h>
#include <sys/poll.h>
#include <netinet/in.h>
#include <stddef.h>
#include <dlfcn.h>
#include <unistd.h>
#include <stdio.h>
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

    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_INFO("HLC config is NULL, skip yusur api loading.");
        return HLC_OK;
    }

    if (g_hlcConfig->nicType != NIC_TYPE_YUS) {
        HLC_LOG_INFO("Nic type is %d, will skip yusur's api loading", g_hlcConfig->nicType);
        return HLC_OK;
    }

    void* dlhandle = dlopen(g_hlcConfig->yusLibPath, RTLD_NOW | RTLD_GLOBAL | HLC_DLOPEN_DEEPBIND | RTLD_NODELETE);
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
        if (CheckFn(dlhandle, yus_##fn, #fn) != HLC_OK) { \
            return HLC_ERR;                               \
        }                                       \
    } while (0)
#include "declare_syscall.h.tmpl"

    (void)dlclose(dlhandle);

    g_isYusApiLoaded = true;
    HLC_LOG_INFO("Init yuscall api success.");
    return HLC_OK;
}
