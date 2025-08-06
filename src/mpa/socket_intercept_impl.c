/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <netinet/in.h>
#include "common.h"
#include "log.h"
#include "hlc_startup.h"
#include "hlc.h"
#include "socket_mgr.h"

#define strong_alias(name, aliasname) \
    extern typeof (name) aliasname __attribute__ ((alias (#name), visibility("default")))

// 便于调试
#define HLC_INTERCEPT(ret, name, args) ret hlc_##name args

// 定义别名
#define HLC_MK_DECL(ret, fn, args) strong_alias(hlc_##fn, fn)
#include "declare_syscall.h.tmpl"

HLC_INTERCEPT(int, socket, (int domain, int type, int protocol))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_SYS_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR; // 不可降级
        }
    }

    HLC_LOG_DEBUG("Hlc intercepts 'socket' api successfully.");
    return sys_socket(domain, type, protocol); // 临时实现
}

HLC_INTERCEPT(int, bind, (int fd, __CONST_SOCKADDR_ARG addr, socklen_t len))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_SYS_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR; // 不可降级
        }
    }

    HLC_LOG_DEBUG("Hlc intercepts 'bind' api successfully.");
    return sys_bind(fd, addr, len);
}

HLC_INTERCEPT(int, connect, (int fd, __CONST_SOCKADDR_ARG addr, socklen_t len))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_SYS_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    HLC_LOG_DEBUG("Hlc intercepts 'connect' api successfully.");
    return sys_connect(fd, addr, len);
}

HLC_INTERCEPT(int, listen, (int fd, int n))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_SYS_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    HLC_LOG_DEBUG("Hlc intercepts 'listen' api successfully.");
    return sys_listen(fd, n);
}

HLC_INTERCEPT(int, accept, (int fd, __SOCKADDR_ARG addr, socklen_t * addrLen))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_SYS_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    HLC_LOG_DEBUG("Hlc intercepts 'accept' api successfully.");
    return sys_accept(fd, addr, addrLen);
}

HLC_INTERCEPT(ssize_t, send, (int fd, const void *buf, size_t n, int flags))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_SYS_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    HLC_LOG_DEBUG("Hlc intercepts 'send' api successfully.");
    return sys_send(fd, buf, n, flags);
}

HLC_INTERCEPT(ssize_t, recv, (int fd, void *buf, size_t n, int flags))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_SYS_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    HLC_LOG_DEBUG("Hlc intercepts 'recv' api successfully.");
    return sys_recv(fd, buf, n, flags);
}

HLC_INTERCEPT(int, close, (int fd))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_BASE)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_SYS_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    } else if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        return sys_close(fd);
    }

    HLC_LOG_DEBUG("Hlc intercepts 'close' api successfully.");
    return sys_close(fd);
}
