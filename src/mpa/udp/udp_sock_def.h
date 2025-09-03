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
#define MULTICAST_FIRST_BYTE_MIN 224
#define MULTICAST_FIRST_BYTE_MAX 239
typedef struct UbrTrxLinkNode {
    struct sockaddr remoteAddr;
    uint32_t isMulticast;
    UbrTrx *ubr;
    struct UbrTrxLinkNode *next;
} UbrTrxLinkNode;

typedef struct {
    Socket sock;
    UbrListener *listener;
    UbrListener *multicastListener;
    UbrTrxLinkNode *trxList;
    UbrTrxLinkNode *tail;
    UbrTrxLinkNode *firstQueryNode;
    UbrTrx **multicastTrxTable;  // port number as the index to a list of trx
    uint64_t listSize;
    uint32_t connectedAddrSet; // whether connected addr is set
    uint32_t connectStatus[MAX_NODE_NUM];
} UdpSocket;

#endif // UDP_SOCK_DEF_H_