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
typedef struct {
    char name[SHM_MAX_NAME_BUFF_LEN];   /* key */
    UbrTrx *ubr;
    UT_hash_handle hh;
} UbrTrxHashNode;

typedef struct {
    Socket sock;
    UbrListener *listeners;
    UbrTrxHashNode *trxHashTable;
    UbrTrx *recvQueue;
    uint32_t qHead;
    uint32_t qTail;
    uint32_t isOneToOne;
    // other fields
} UdpSocket;

#endif // UDP_SOCK_DEF_H_