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
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <stdbool.h>
#include "hlc_config.h"
#include "common.h"
#include "sock_unix.h"
#include "sock_yusur.h"
#include "sock_dispatcher.h"

#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#define HLC_MK_DECL(ret, fn, args) ret (*hlc_nic_##fn) args = NULL
#include "declare_syscall.h.tmpl"

static RETURN_CODE InitOtherNicApi(void)
{
    // 加载中科API
    if (InitYuscall() != HLC_OK) {
        return HLC_ERR;
    }

    return HLC_OK;
}

static volatile bool g_isSockDispatcherLoaded = false;
RETURN_CODE InitSockDispatcher(void)
{
    if (g_isSockDispatcherLoaded) {
        HLC_LOG_INFO("The sock dispatcher has been inited.");
        return HLC_OK;
    }

    HLC_LOG_INFO("Init sock dispatcher start.");
    if (InitOtherNicApi() != HLC_OK) {
        HLC_LOG_ERROR("Init nic sock api failed.");
        return HLC_ERR;
    }

    uint32_t type = (g_hlcConfig == NULL) ? NIC_TYPE_DEFAULT : g_hlcConfig->nicType;
#define HLC_MK_DECL(ret, fn, args)                                                          \
    do {                                                                                    \
        switch (type) {                                                                     \
            case NIC_TYPE_DEFAULT:                                                          \
                hlc_nic_##fn = sys_##fn;                                                    \
                break;                                                                      \
            case NIC_TYPE_YUS:                                                              \
                hlc_nic_##fn = yus_##fn;                                                    \
                break;                                                                      \
            default:                                                                        \
                HLC_LOG_ERROR("The NIC type is invalid, type=%d.", type);                   \
        }                                                                                   \
        if (hlc_nic_##fn == NULL) {                                                         \
            HLC_LOG_ERROR("The API is NULL, API name is '" #fn "', type=%d.", type);        \
            return HLC_ERR;                                                                 \
        }                                                                                   \
    } while (0)
#include "declare_syscall.h.tmpl"

    g_isSockDispatcherLoaded = true;
    HLC_LOG_INFO("Init sock dispatcher success.");
    return HLC_OK;
}
