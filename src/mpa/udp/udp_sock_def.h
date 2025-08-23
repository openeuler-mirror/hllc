/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 结构体定义头文件
* Created: 2025/08/16
 */

#ifndef UDP_SOCK_DEF_H_
#define UDP_SOCK_DEF_H_
#include "uthash.h"
#include "socket_def.h"
#include "ubr_trx.h"
#include "ubr_listener.h"
typedef struct UbrTrxLinkNode {
    struct sockaddr remoteAddr;
    UbrTrx *ubr;
    struct UbrTrxLinkNode *next;
} UbrTrxLinkNode;

typedef struct {
    Socket sock;
    UbrListener *listener;
    UbrTrxLinkNode *trxList;
    UbrTrxLinkNode *tail;
    UbrTrxLinkNode *firstQueryNode;
    uint64_t listSize;
    uint32_t connectedAddrSet; // whether connected addr is set
    // other fields
} UdpSocket;

#endif // UDP_SOCK_DEF_H_