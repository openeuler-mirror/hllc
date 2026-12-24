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

#ifndef TCP_SOCKET_DEF_H_
#define TCP_SOCKET_DEF_H_

#include "socket_def.h"

typedef struct {
    Socket sock;
} TcpSocket;

typedef struct {
    TcpSocket sock;
    UbrListener *listener;
} TcpListenSocket;

typedef struct {
    TcpSocket sock;
    UbrTrx *trx;
    AtomicInt closingCnt;       // 记录当前正在清理资源的行为
    AtomicInt connThreadCnt;    // 记录正在使用本 socket 的异步建链线程数
    AtomicInt ioInFlightCnt;    // 记录正在执行 send/recv 的线程数，close 需等待其归零
} TcpComSocket;
// assert sock != NULL
#define GET_TCP_SOCKET(sockPtr) (TcpSocket *)((uint8_t *)(sockPtr) - __builtin_offsetof(TcpSocket, sock))
// assert sock != NULL
#define GET_TCP_COM_SOCKET(sockPtr) \
    (TcpComSocket *)((uint8_t *)GET_TCP_SOCKET(sockPtr) - __builtin_offsetof(TcpComSocket, sock))
#define GET_TCP_LISTEN_SOCKET(sockPtr) \
    (TcpListenSocket *)((uint8_t *)GET_TCP_SOCKET(sockPtr) - __builtin_offsetof(TcpListenSocket, sock))
#endif // TCP_SOCKET_DEF_H_