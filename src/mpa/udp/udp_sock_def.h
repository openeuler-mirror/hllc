/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 结构体定义头文件
* Created: 2025/08/16
 */

#ifndef UDP_SOCK_DEF_H_
#define UDP_SOCK_DEF_H_
#include <pthread.h>
#include "uthash.h"
#include "socket_def.h"
#include "shm_def.h"
#include "ubr_trx.h"
#include "ubr_listener.h"

typedef struct UbrTrxLinkNode {
    struct sockaddr remoteAddr;
    uint32_t isMulticast;
    UbrTrx *ubr;
    struct UbrTrxLinkNode *next;
} UbrTrxLinkNode;

typedef enum {
    /* Use as uint8_t */
    NOT_JOINED = 0,
    JOINED,
    CONNECTED = 2,
} MulticastSlotStatus;

typedef struct {
    Socket sock;
    UbrListener *listener;
    UbrListener *multicastListener;
    UbrTrxLinkNode *trxList;
    UbrTrxLinkNode *tail;
    UbrTrxLinkNode *firstQueryNode;
    pthread_rwlock_t trxListRWLock;
    uint32_t listenerTimerFd;
    UbrTrx **multicastTrxTable;  // port number as the index to a list of trx
    uint64_t listSize;
    uint32_t connectedAddrSet; // whether connected addr is set
} UdpSocket;

typedef struct {
    uint8_t *statusTableAddr;   // shm addr
    size_t len;
} MulticastStatusTable;

#define GET_UDP_SOCKET(sockPtr) \
    (UdpSocket *)((uint8_t *)(sockPtr) - __builtin_offsetof(UdpSocket, sock))

#endif // UDP_SOCK_DEF_H_