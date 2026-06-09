/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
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
} TcpComSocket;
// assert sock != NULL
#define GET_TCP_SOCKET(sockPtr) (TcpSocket *)((uint8_t *)(sockPtr) - __builtin_offsetof(TcpSocket, sock))
// assert sock != NULL
#define GET_TCP_COM_SOCKET(sockPtr) \
    (TcpComSocket *)((uint8_t *)GET_TCP_SOCKET(sockPtr) - __builtin_offsetof(TcpComSocket, sock))
#define GET_TCP_LISTEN_SOCKET(sockPtr) \
    (TcpListenSocket *)((uint8_t *)GET_TCP_SOCKET(sockPtr) - __builtin_offsetof(TcpListenSocket, sock))
#endif // TCP_SOCKET_DEF_H_