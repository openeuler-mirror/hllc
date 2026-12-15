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

#ifndef HLC_DTFUZZ_COMMON_H
#define HLC_DTFUZZ_COMMON_H

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <sys/poll.h>
#include <sys/select.h>
#include <sys/uio.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <linux/sockios.h>
#include "gtest/gtest.h"
#include "secodeFuzz.h"
#include "hlc.h"
#include "hlc_config.h"
#include "socket_mgr.h"
#include "socket_def.h"
#include "tcp_mgr.h"
#include "udp_mgr.h"
#include "udp_utils.h"
#include "mpa_epoll.h"
#include "ubr_mgr.h"
#include "statistics.h"
#include "dump_mgr.h"
#include "latency_mgr.h"
#include "timer_mgr.h"
#include "shm_mgr.h"
#include "shm_ubs.h"
#include "ub_event_cb.h"
#include "ip_utils.h"
#include "sock_unix.h"


namespace {

/* 迭代次数默认值保持冒烟级；深度跑（例如每个接口 3000 万次）通过环境变量放大，
 * 无需改代码重编：
 *   HLC_FUZZ_TIMES          轻量接口（默认 200）
 *   HLC_FUZZ_TIMES_SLOW     建/销 socket、组播、数据面等慢接口（默认 30）
 *   HLC_FUZZ_TIMES_CONNECT  connect/close 等会等异步线程的接口（默认 20）
 *   HLC_FUZZ_TIMES_FORK     fork 拦截器（默认 20）
 *   HLC_FUZZ_TIMES_STAT     统计/延迟快照（默认 5）
 *   HLC_FUZZ_TIMES_CONFIG   配置加载（默认 20）
 *   HLC_FUZZ_TIMES_SHM      shm 工具（默认 3）
 * 未设置或非法（非正整数）时回落到默认值。 */
int EnvFuzzTimes(const char *envName, int def)
{
    const char *v = getenv(envName);
    if (v == NULL || *v == '\0') {
        return def;
    }
    char *end = NULL;
    long n = strtol(v, &end, 10);
    if (end == v || *end != '\0' || n <= 0 || n > INT32_MAX) {
        fprintf(stderr, "Ignore invalid %s=\"%s\", fallback to %d.\n", envName, v, def);
        return def;
    }
    return (int)n;
}

const int FUZZ_TIMES = EnvFuzzTimes("HLC_FUZZ_TIMES", 200);
const int FUZZ_TIMES_SLOW = EnvFuzzTimes("HLC_FUZZ_TIMES_SLOW", 30);
const int FUZZ_TIMES_FORK = EnvFuzzTimes("HLC_FUZZ_TIMES_FORK", 20);
/* close 现在会等异步 connect 线程退出，单次可能到 connect_timeout，迭代数要小。 */
const int FUZZ_TIMES_CONNECT = EnvFuzzTimes("HLC_FUZZ_TIMES_CONNECT", 20);
const int FUZZ_TIMES_STAT = EnvFuzzTimes("HLC_FUZZ_TIMES_STAT", 5);
const int FUZZ_TIMES_CONFIG = EnvFuzzTimes("HLC_FUZZ_TIMES_CONFIG", 20);
const int FUZZ_TIMES_SHM = EnvFuzzTimes("HLC_FUZZ_TIMES_SHM", 3);
constexpr int MAX_TEST_FD = 1023;

int FuzzInt(int idx, int def, int lo, int hi, const char *name)
{
    return *(int *)DT_SetGetNumberRangeV3(idx, def, lo, hi, (char *)name);
}

bool FuzzBool(int idx, const char *name)
{
    return FuzzInt(idx, 0, 0, 1, name) != 0;
}

void FillAddr(struct sockaddr_in *addr, int family, int port, bool any)
{
    (void)memset(addr, 0, sizeof(*addr));
    addr->sin_family = (sa_family_t)family;
    addr->sin_port = htons((uint16_t)port);
    addr->sin_addr.s_addr = any ? htonl(INADDR_ANY) : htonl(INADDR_LOOPBACK);
}

int FuzzPort(int idx)
{
    int lo = 0;
    int hi = 65535;
    if (g_hlcConfig != NULL && g_hlcConfig->hlcTcpPort.arrayList.portArray != NULL) {
        lo = (int)g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort;
        hi = (int)g_hlcConfig->hlcTcpPort.arrayList.portArray[0].maxPort;
    }
    return FuzzInt(idx, lo, lo, hi, "port");
}

/* 构造一个与 type 匹配的最小 Socket，并挂到 g_socketMgr.table[fd]。
 * 仅用于参数校验路径；TCP 数据面使用零初始化 UbrTrx，避免依赖真实连接。 */
struct FuzzSocket {
    void *mem;
    UbrTrx *trx;
    Socket *sock;
};

FuzzSocket MakeFuzzSocket(int type, int status, int fd)
{
    FuzzSocket fs = {NULL, NULL, NULL};
    if (type == SOCKET_TYPE_UDP) {
        UdpSocket *u = (UdpSocket *)calloc(1, sizeof(UdpSocket));
        if (u == NULL) {
            return fs;
        }
        fs.mem = u;
        fs.sock = &u->sock;
    } else {
        TcpComSocket *t = (TcpComSocket *)calloc(1, sizeof(TcpComSocket));
        if (t == NULL) {
            return fs;
        }
        fs.mem = t;
        fs.sock = &t->sock.sock;
        if (type == SOCKET_TYPE_TCP_SERVER || type == SOCKET_TYPE_TCP_CLIENT) {
            fs.trx = (UbrTrx *)calloc(1, sizeof(UbrTrx));
            if (fs.trx == NULL) {
                free(t);
                fs.mem = NULL;
                fs.sock = NULL;
                return fs;
            }
            t->trx = fs.trx;
        }
        ATOMIC_INIT(t->closingCnt, 0);
    }
    fs.sock->fd = fd;
    fs.sock->type = (SOCKET_TYPE)type;
    fs.sock->status = (SOCKET_STATUS)status;
    fs.sock->domain = AF_INET;
    fs.sock->sflag = 0;
    fs.sock->bgErrno = 0;
    ATOMIC_INIT(fs.sock->cnt, 0);
    ATOMIC_INIT(fs.sock->epInUse, 0);
    return fs;
}

void FreeFuzzSocket(FuzzSocket *fs, int fd)
{
    if (fs->sock != NULL && fd >= 0 && fd < MAX_TEST_FD + 1 && g_socketMgr.table != NULL) {
        g_socketMgr.table[fd] = NULL;
    }
    free(fs->trx);
    free(fs->mem);
    fs->trx = NULL;
    fs->mem = NULL;
    fs->sock = NULL;
}

int MakeRealSocket(int type)
{
    return socket(AF_INET, type, 0);
}

static void FillMcastAddr(struct sockaddr_in *addr, int idx, int port)
{
    (void)memset(addr, 0, sizeof(*addr));
    addr->sin_family = AF_INET;
    addr->sin_port = htons((uint16_t)port);
    addr->sin_addr.s_addr = htonl(0xE1000000u + (uint32_t)idx);
}

static void *FuzzTimerCallback(void *args)
{
    (void)args;
    return NULL;
}

} // namespace

class DtfuzzAllInterceptTest : public ::testing::Test {
public:
    static void SetUpTestCase()
    {
        /* secodefuzz 的泄漏检查在 ASAN 下会 ptrace 挂起进程，这里关闭。 */
        DT_Enable_Leak_Check(0, 0);
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }
};

#endif // HLC_DTFUZZ_COMMON_H
