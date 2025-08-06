/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SOCKET_DEF_H_
#define SOCKET_DEF_H_

#include <stdint.h>
#include <stddef.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "ubr_listener.h"
#include "ubr_trx.h"

typedef enum {
    SOCKET_TYPE_DEFAULT = 0,
    SOCKET_TYPE_TCP_LISTEN,
    SOCKET_TYPE_TCP_SERVER,
    SOCKET_TYPE_TCP_CLIENT,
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
    SOCKET_STATUS status;
    uint32_t sflag; // socket's flag
    SOCKET_TYPE type; // socket's type
    int bgErrno;
    int fd; // socket's fd
    int domain; // AF_INET, AF_INET6
    struct timeval sntTimeout;
    struct timeval rcvTimeout;
    struct sockaddr localAddr;
    struct sockaddr remoteAddr;
} Socket; // socket的父类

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
} TcpComSocket;

typedef struct {
    TcpComSocket socket;
} TcpServerSocket; // unused

typedef struct {
    TcpComSocket socket;
} TcpClientSocket; // unused

typedef struct {
    Socket sock;
    // other fields
} UdpSocket;

#endif // SOCKET_DEF_H_