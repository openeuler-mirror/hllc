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

#ifndef SOCKET_DEF_H_
#define SOCKET_DEF_H_

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <pthread.h>
#include "common.h"
#include "ubr_listener.h"
#include "ubr_trx.h"

typedef enum {
    SOCKET_TYPE_EPOLL = 0,
    SOCKET_TYPE_TCP,
    SOCKET_TYPE_TCP_LISTEN,
    SOCKET_TYPE_TCP_SERVER,
    SOCKET_TYPE_TCP_CLIENT,
    SOCKET_TYPE_UDP,
} SOCKET_TYPE;

typedef enum {
    SOCKET_STATUS_CREATED = 0,
    SOCKET_STATUS_BIND,
    SOCKET_STATUS_LISTENED,
    SOCKET_STATUS_CONNECTING,
    SOCKET_STATUS_CONNECTED,
    SOCKET_STATUS_CLOSING,
    SOCKET_STATUS_CLOSED,
} SOCKET_STATUS;

typedef struct Socket {
    volatile SOCKET_STATUS status;
    uint32_t sflag; // socket's flag
    SOCKET_TYPE type; // socket's type
    int bgErrno;
    int fd; // socket's fd
    int domain; // AF_INET, AF_INET6
    int closeFlag;    // et模式下是否已经上报读事件, 0: 未上报, 1: 已上报; select多路复用下是否进行了日志打印
    int reuseFlag;    // 是否开启端口复用
    struct sockaddr localAddr;
    socklen_t localAddrLen;
    struct sockaddr remoteAddr;
    socklen_t remoteAddrLen;
    UbrCloseType closeType;     // 标识断链是主动发起的，还是由对端发起的; ep只在对端发起断链才触发本端的读事件
    int32_t refCount;
    AtomicBool isAsyncConnectFailed; // 非阻塞建链失败标记: 建链线程失败时置位, epoll层据此上报EPOLLHUP通知上层
    AtomicInt epInUse;  // epoll_ctl等持有的在途引用计数; close需等待其归零后才释放socket, 避免并发UAF
    pthread_mutex_t lock;
    AtomicBool quit;    // true = 要求所有持有引用的读者退出
    AtomicUint cnt;     // 生命周期引用计数: 记录在途读者数量, 关闭侧等待归零后再free, 防UAF
    /* 收/发超时放在结构体末尾: 若插入中部会使localAddr等热字段偏移跨缓存行, 增加收发热路径访存开销 */
    struct timeval sntTimeout;
    struct timeval rcvTimeout;
#ifdef __cplusplus
    // C++ 下 Socket 须保持可拷贝与可默认构造(现有代码存在整结构体拷贝/默认构造:
    // 如 TcpComSocketCreate/TcpListenSocketCreate 及 gtest 用例), 但 std::atomic 成员默认拷贝已被 delete,
    // 且声明构造函数后隐式默认构造不再生成, 故显式提供默认构造与拷贝构造/赋值。
    // 默认构造显式零初始化全部成员, 语义与生产路径 calloc 清零一致; 原子成员经 load/store 拷贝,
    // 语义与 C 下位拷贝一致(创建期初值拷贝)
    Socket()
        : status(), sflag(), type(), bgErrno(), fd(), domain(), closeFlag(), reuseFlag(),
          localAddr(), localAddrLen(), remoteAddr(), remoteAddrLen(),
          closeType(), refCount(), isAsyncConnectFailed(false), lock(), quit(false), cnt(0), sntTimeout(), rcvTimeout()
    {
    }
    Socket(const Socket &other)
        : status(other.status), sflag(other.sflag), type(other.type), bgErrno(other.bgErrno), fd(other.fd),
          domain(other.domain), closeFlag(other.closeFlag), reuseFlag(other.reuseFlag),
          localAddr(other.localAddr), localAddrLen(other.localAddrLen),
          remoteAddr(other.remoteAddr), remoteAddrLen(other.remoteAddrLen),
          closeType(other.closeType), refCount(other.refCount), isAsyncConnectFailed(other.isAsyncConnectFailed.load()),
          lock(other.lock),
          quit(other.quit.load()), cnt(other.cnt.load()),
          sntTimeout(other.sntTimeout), rcvTimeout(other.rcvTimeout)
    {
    }
    Socket &operator=(const Socket &other)
    {
        if (this != &other) {
            status = other.status;
            sflag = other.sflag;
            type = other.type;
            bgErrno = other.bgErrno;
            fd = other.fd;
            domain = other.domain;
            closeFlag = other.closeFlag;
            reuseFlag = other.reuseFlag;
            sntTimeout = other.sntTimeout;
            rcvTimeout = other.rcvTimeout;
            localAddr = other.localAddr;
            localAddrLen = other.localAddrLen;
            remoteAddr = other.remoteAddr;
            remoteAddrLen = other.remoteAddrLen;
            closeType = other.closeType;
            refCount = other.refCount;
            isAsyncConnectFailed.store(other.isAsyncConnectFailed.load());
            lock = other.lock;
            quit.store(other.quit.load());
            cnt.store(other.cnt.load());
        }
        return *this;
    }
#endif
} Socket; // socket的父类

// 计算阻塞IO的超时截止时间(纳秒), 返回0表示未设置超时(无限阻塞)
static inline uint64_t SockTimeoutEndNs(const struct timeval *timeout)
{
    if (timeout == NULL || (timeout->tv_sec == 0 && timeout->tv_usec == 0)) {
        return 0;
    }
    return GetCurNanoSeconds() + (uint64_t)timeout->tv_sec * SEC_TO_NSEC +
        (uint64_t)timeout->tv_usec * USEC_TO_NSEC;
}
 
#endif // SOCKET_DEF_H_