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
#include "common.h"

typedef struct UbrTrxLinkNode {
    struct sockaddr remoteAddr;
    uint32_t isMulticast;
    UbrTrx *ubr;
    struct UbrTrxLinkNode *next;
} UbrTrxLinkNode;

typedef struct {
    uint8_t joinedStatus;
    uint8_t connectedStatus;
} MulticastStatus;

#define MULTICAST_STATUS_CAP (8 * 1024 * 256 * 2)
#define MAX_MULTICAST_STATUS_TABLE_SIZE (sizeof(MulticastStatus) * MULTICAST_STATUS_CAP)

typedef struct {
    MulticastStatus *statusTableAddr;   // shm addr
    size_t len; // MULTICAST_STATUS_CAP
} MulticastStatusTable;

#define UDP_TRX_READLIST_CAP 1024 // 依据连接数，超过暂时drop

typedef struct {
    struct sockaddr remoteAddr;
    UbrTrx *trx;
} UdpRdListComponent;

typedef struct {
    UdpRdListComponent *components;
    size_t statIdx;
    size_t size;
} UdpTrxRdlist;

typedef enum {
    UDP_TRX_TYPE_NORMAL = 0,
    UDP_TRX_TYPE_MULTICAST,
} UDP_TRX_TYPE;

typedef struct {
    UDP_TRX_TYPE type;
    bool isMulticastJoined;
    UbrTrx **trxlist; // type为UDP_TRX_TYPE_NORMAL, size为1否则为8
} UdpTrxComponent;

typedef struct {
    UdpTrxComponent **components;
    size_t portRangeSize;
    size_t ipAddrRangeSize;
    AtomicUintFast64 version; // 最新的版本号
    uint64_t lastVersion; // 上次同步的版本号
    AtomicUintFast8 *portAccessBitMap; // 依据port范围确定，range/8
} UdpTrxTable;

typedef struct {
    Socket sock;
    UbrListener *listener; // 针对组播recvfrom接口，创建并启动后台任务进行accept
    UbrListener *multicastListener; // 针对组播recvfrom接口，创建并启动后台任务进行accept
    UdpTrxRdlist rdlist; // udprecv使用的稠密表, 是否设置上限？
    UdpTrxTable trxTable;
} UdpSocket;

#define GET_UDP_SOCKET(sockPtr) \
    (UdpSocket *)((uint8_t *)(sockPtr) - __builtin_offsetof(UdpSocket, sock))

#endif // UDP_SOCK_DEF_H_