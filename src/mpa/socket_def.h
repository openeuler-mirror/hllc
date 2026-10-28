/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SOCKET_DEF_H_
#define SOCKET_DEF_H_

#include <stdint.h>
#include <stddef.h>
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

typedef struct {
    volatile SOCKET_STATUS status;
    uint32_t sflag; // socket's flag
    SOCKET_TYPE type; // socket's type
    int bgErrno;
    int fd; // socket's fd
    int domain; // AF_INET, AF_INET6
    int closeFlag;    // et模式下是否已经上报读事件, 0: 未上报, 1: 已上报; select多路复用下是否进行了日志打印
    int reuseFlag;    // 是否开启端口复用
    struct timeval sntTimeout;
    struct timeval rcvTimeout;
    struct sockaddr localAddr;
    socklen_t localAddrLen;
    struct sockaddr remoteAddr;
    socklen_t remoteAddrLen;
    UbrCloseType closeType;     // 标识断链是主动发起的，还是由对端发起的; ep只在对端发起断链才触发本端的读事件
    int32_t refCount;
    pthread_mutex_t lock;
    AtomicBool quit;    // true = 要求所有持有引用的读者退出
    AtomicUint cnt;     // 生命周期引用计数: 记录在途读者数量, 关闭侧等待归零后再free, 防UAF
} Socket; // socket的父类
#endif // SOCKET_DEF_H_