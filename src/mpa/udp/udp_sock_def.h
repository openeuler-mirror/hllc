/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 结构体定义头文件
* Created: 2025/08/16
 */

#ifndef UDP_SOCK_DEF_H_
#define UDP_SOCK_DEF_H_
#include <pthread.h>
#include "socket_def.h"
#include "ubr_trx.h"
#include "ubr_listener.h"
#include "common.h"
typedef struct UbrTrxLinkNode {
    struct sockaddr remoteAddr;
    uint32_t multicastFlag;
    UbrTrx *ubr;
    struct UbrTrxLinkNode *next;
} UbrTrxLinkNode;

/* 组播加入状态按需存储：固定容量开放寻址哈希表，大小与配置的组播范围/端口数无关。
 * entries[i] == 0 表示空槽；否则 entries[i] = ((offset + 1) << 1) | joined，
 * offset 为 (组播IP下标, 端口下标, 节点下标) 组合键，用单个 64 位原子量发布键与状态。 */
#define MULTICAST_STATUS_HASH_CAP (256 * 1024)

typedef struct {
    uint32_t nodeStatus;
    uint32_t reserved;
    uint64_t entries[MULTICAST_STATUS_HASH_CAP];
} MulticastStatus;

#define MAX_MULTICAST_STATUS_TABLE_SIZE sizeof(MulticastStatus)

typedef struct {
    MulticastStatus *statusTableAddr;   // shm addr
    size_t len; // sizeof(MulticastStatus) 向上对齐后的 shm 长度
} MulticastStatusTable;

#define UDP_TRX_READLIST_CAP 1024 // 依据连接数，超过暂时drop

typedef struct {
    struct sockaddr remoteAddr;
    struct sockaddr multicastAddr; // 组播域地址，仅 isMulticast=1 时有效
    uint8_t isMulticast;
    UbrTrx *trx;
} UdpRdListComponent;

/* 接收报文的地址元信息：发端地址与组播域地址，供 dump 合成五元组使用。
 * 单播报文 isMulticast=0，groupAddr 无效；组播报文 srcAddr 为发端地址、groupAddr 为组播域地址。 */
typedef struct {
    struct sockaddr srcAddr;
    struct sockaddr groupAddr;
    uint8_t isMulticast;
} UdpRecvMeta;

typedef struct {
    UdpRdListComponent *components;
    size_t statIdx;
    size_t size;
} UdpTrxRdlist;

typedef enum {
    UDP_TRX_TYPE_NORMAL = 0,
    UDP_TRX_TYPE_MULTICAST,
} UDP_TRX_TYPE;

typedef enum {
    RD_NORMAL,
    RD_EPOLL
} RdListType;

typedef enum {
    MP_IS_NOT_MULTICAST_TRX = 0,
    MP_NOT_JOINED,
    MP_JOINED
} UDP_MULTICAST_PARAM;

typedef enum {
    UDP_MULTI_NOT_CONNECTED = 0,
    UDP_MULTI_CONNECTING,
    UDP_MULTI_CONNECTED
} UDP_MULTICAST_CONNECT;

typedef enum {
    UDP_SHM_LOCAL_REMOTE = 0,
    UDP_SHM_REMOTE_LOCAL = 1,
    UDP_SHM_LOCAL_REUSE = 1 << 1,
    UDP_SHM_REMOTE_REUSE = 1 << 2,
    UDP_SHM_MULTICAST = 1 << 3,
    UDP_SHM_LOCAL_CONNECT = 1 << 4,
} UDP_SHM_FLAG;

typedef struct {
    UDP_TRX_TYPE type;
    uint8_t isMulticastJoined;
    UbrTrx **trxlist; // type为UDP_TRX_TYPE_NORMAL, size为1否则为8
} UdpTrxComponent;

/* 已使用（trxlist 非空）的 component 哈希节点，键为 (portIndex, ipIndex)。
 * 采用链地址哈希，避免线性数组在连接数增长时 O(N) 去重/扩容，遍历仍为 O(连接数)。 */
typedef struct UdpActiveTrxComponent {
    UdpTrxComponent *component;
    uint32_t portIndex;
    uint32_t ipIndex;
    struct UdpActiveTrxComponent *next;
} UdpActiveTrxComponent;

typedef struct {
    UdpTrxComponent **components;
    size_t portRangeSize;
    size_t ipAddrRangeSize;
    AtomicUintFast64 version; // 最新的版本号
    uint64_t lastVersion; // 上次同步的版本号
    uint64_t epollLastVersion; // 上次同步epollrdlist 时的版本
    AtomicUintFast8 *portAccessBitMap; // 依据port范围确定，range/8
    UdpActiveTrxComponent **activeBuckets; // 已使用 component 的哈希桶（按需分配）
    size_t activeBucketCount; // 桶数量，始终为 2 的幂
    size_t activeNum; // 已登记 component 数
    uint8_t activeLockInited;
    pthread_mutex_t activeLock; // 保护 activeBuckets；AddTrx 与 ConstructRdList 互斥
} UdpTrxTable;

typedef struct {
    uint8_t connectedStatus;
    uint32_t timerFd;
} MultitConnect;

/* 组播建链状态按需分配：以 offset 为键的哈希表，仅为实际使用到的
 * (组播IP, 端口, 节点) 组合创建条目，避免按配置范围预分配整表。 */
typedef struct MultitConnectNode {
    uint64_t offset;
    MultitConnect conn;
    struct MultitConnectNode *next;
} MultitConnectNode;

typedef struct {
    MultitConnectNode **buckets;
    size_t bucketNum;
    size_t nodeNum;
    pthread_mutex_t lock;
} MultitConnectTable;

typedef struct {
    UbrListener *listener;
    uint32_t reuseIndex;
    uint32_t timerFd;
    uint32_t notifierFd;
} MultiListener;

typedef struct {
    Socket sock;
    UbrListener *listener;
    uint32_t reuseIndex;
    MultiListener *multicastListener;
    MultitConnectTable multitConnect;
    uint32_t listenerTimerFd;
    UdpTrxRdlist rdlist;
    UdpTrxRdlist epollRdList;
    UdpTrxTable trxTable;
    uint8_t connectedAddrSet;
    uint8_t multicastLoop; // IP_MULTICAST_LOOP, 1: 开启组播回环, 0: 关闭组播回环
} UdpSocket;

typedef struct {
    UdpSocket *sock;
    struct sockaddr *multicastAddr;
    uint64_t offset;
    uint32_t nodeIndex;
    uint32_t shmNameFlag;
} UdpConnect;

typedef struct {
    UdpSocket *sock;
    uint32_t ipIndex;
} MultitAccept;

#define GET_UDP_SOCKET(sockPtr) \
    (UdpSocket *)((uint8_t *)(sockPtr) - __builtin_offsetof(UdpSocket, sock))

#endif // UDP_SOCK_DEF_H_