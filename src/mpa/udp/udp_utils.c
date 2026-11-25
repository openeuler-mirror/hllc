/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 单播组播共用方法
* Created: 2025/09/20
*/
#include <stdint.h>
#include <stdatomic.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include "securec.h"
#include "hlc_config.h"
#include "common.h"
#include "socket_mgr.h"
#include "shm_def.h"
#include "ubr_trx.h"
#include "ip_utils.h"
#include "ubr_listener.h"
#include "timer_mgr.h"
#include "port_mgr.h"
#include "thread_lock.h"
#include "udp_ucast.h"
#include "udp_mcast.h"
#include "udp_utils.h"

static uint32_t *g_reuseports = NULL;
static pthread_mutex_t g_rePortLock = PTHREAD_MUTEX_INITIALIZER;

#define SOCKET_RECV_BUSY_WAIT_US 1000

RETURN_CODE InitUdpSocketRdList(UdpTrxRdlist *rdlist)
{
    if (rdlist == NULL) {
        HLC_LOG_ERROR("Input socket ptr is NULL.");
        return HLC_ERR;
    }
    rdlist->components = (UdpRdListComponent*)calloc(UDP_TRX_READLIST_CAP, sizeof(UdpRdListComponent));
    if (rdlist->components == NULL) {
        HLC_LOG_ERROR("Allocate udp socket readlist failed.");
        return HLC_ERR;
    }

    // init rdlist
    rdlist->size = 0;
    rdlist->statIdx = 0;
    return HLC_OK;
}

void DestroyUdpSocketRdlist(UdpTrxRdlist *rdlist)
{
    if (rdlist == NULL) {  return; } // 不需要清理

    rdlist->statIdx = 0;
    rdlist->size = 0;
    if (rdlist->components == NULL) {
        return;
    }

    UdpRdListComponent *components = rdlist->components;
    rdlist->components = NULL;
    FREE_PTR(components); // 直接清理，不需要关心trx*的释放
}

RETURN_CODE InitUdpSocketTrxTable(UdpTrxTable *trxTable)
{
    if (trxTable == NULL) {
        HLC_LOG_ERROR("Input udp trx table ptr is NULL.");
        return HLC_ERR;
    }

    // 获取port大小
    size_t portRangeSize = (size_t)g_hlcConfig->udpTotalPorts;
    size_t ipAddrRangeSize = (size_t)(g_hlcConfig->udpRemoteIpRangeSize + g_hlcConfig->udpMulticastIpRangeSize);
    // 初始化字段
    trxTable->portRangeSize = portRangeSize;
    trxTable->ipAddrRangeSize = ipAddrRangeSize;
    // 申请空间UdpTrxCompoent*[portRangeSize]
    trxTable->components = (UdpTrxComponent**)calloc(portRangeSize, sizeof(UdpTrxComponent*));
    if (trxTable->components == NULL) {
        HLC_LOG_ERROR("Allocate udp socket trx table's components failed.");
        return HLC_ERR;
    }
    // 申请空间UdpTrxComponent[ipAddrRangeSize]s
    for (size_t i = 0; i < portRangeSize; i++) {
        trxTable->components[i] = (UdpTrxComponent*)calloc(ipAddrRangeSize, sizeof(UdpTrxComponent));
        if (trxTable->components[i] == NULL) {
            HLC_LOG_ERROR("Allocate UdpTrxComponents failed.");
            return HLC_ERR; // 资源由统一接口释放
        }
    }
    // 申请portAccessBitMap, 空间大小为round(portRangeSize / 8)
    size_t portBitmapSize = (portRangeSize + sizeof(uint8_t) - 1) / sizeof(uint8_t);
    trxTable->portAccessBitMap = (AtomicUintFast8 *)calloc(portBitmapSize, sizeof(AtomicUintFast8));
    if (trxTable->portAccessBitMap == NULL) {
        HLC_LOG_ERROR("Allocate udp socket trx table's port access bitmap failed.");
        return HLC_ERR;
    }

    trxTable->lastVersion = 0;
    ATOMIC_INIT(trxTable->version, 0);

    for (uint32_t i = 0; i < portBitmapSize; i++) {
        ATOMIC_INIT(trxTable->portAccessBitMap[i], 0);
    }

    return HLC_OK;
}

static void CloseUdpTrxTableList(UbrTrx **trxList, size_t size)
{
    if (trxList == NULL) {
        return;
    }

    for (size_t i = 0; i < size; i++) {
        if (trxList[i] == NULL) {
            continue;
        }
        UbrTrxClose(trxList[i]);
        trxList[i] = NULL;
    }
}

static void DestroyUdpTrxComponentsInner(UdpTrxComponent **components, size_t portRangeSize, size_t ipAddrRangeSize)
{
    if (components == NULL) {
        return;
    }

    for (size_t i = 0; i < portRangeSize; i++) {
        if (components[i] == NULL) {
            continue;  // 未申请的则跳过
        }
        for (size_t j = 0; j < ipAddrRangeSize; j++) {
            // clear single component
            UdpTrxComponent *component = &components[i][j];
            size_t size = component->type == UDP_TRX_TYPE_MULTICAST ? MAX_NODE_NUM : 1;
            UbrTrx **trxList = component->trxlist;
            component->trxlist = NULL;

            // clear single component's trxList
            CloseUdpTrxTableList(trxList, size);
            FREE_PTR(trxList);
        }
        FREE_PTR(components[i]);  // free and setnull for components[i]
    }                             // components 在外部释放
}

void DestroyUdpSocketTrxTable(UdpTrxTable *trxTable)
{
    if (trxTable == NULL) {
        return;
    }
    // save data pointer
    size_t portRangeSize = trxTable->portRangeSize;
    size_t ipAddrRangeSize = trxTable->ipAddrRangeSize;
    UdpTrxComponent **components = trxTable->components;
    AtomicUintFast8 *portAccessBitmap = trxTable->portAccessBitMap;
    // clear outter access point
    trxTable->portRangeSize = 0;
    trxTable->ipAddrRangeSize = 0;
    trxTable->components = NULL;
    trxTable->portAccessBitMap = NULL;

    // 释放portAccessBitmap
    FREE_PTR(portAccessBitmap);
    // 释放UdpTrxComponents
    DestroyUdpTrxComponentsInner(components, portRangeSize, ipAddrRangeSize);
    FREE_PTR(components);
}

RETURN_CODE UdpAutoBind(UdpSocket *sock)
{
    if (sock->sock.status >= SOCKET_STATUS_BIND) {
        return HLC_OK;
    }
    struct sockaddr_in addrIn = *(struct sockaddr_in *)&sock->sock.localAddr;
    addrIn.sin_port = htons(0);
    int ret = BindAddrToSocket(&sock->sock, *(struct sockaddr *)&addrIn);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to bind addr to socket, ret =%d, fd=%d.", ret, sock->sock.fd);
        return HLC_ERR;
    }
    sock->sock.status = SOCKET_STATUS_BIND;
    return HLC_OK;
}

const struct sockaddr *GetValidAddress(UdpSocket *const udpSock, const struct sockaddr *destAddr)
{
    if (UNLIKELY(destAddr == NULL && udpSock->connectedAddrSet == 0)) {
        /* 没有有效地址 */
        errno = EDESTADDRREQ; /* Destination address required */
        HLC_LOG_ERROR("Destination required. fd=%d", udpSock->sock.fd);
        return NULL;
    }
    if (destAddr == NULL) {
        return &udpSock->sock.remoteAddr;
    }

    uint16_t port = ntohs(((const struct sockaddr_in *)destAddr)->sin_port);
    if (IsPortIntercepted(port, SOCKET_TYPE_UDP)) {
        return destAddr;
    }

    errno = EINVAL;
    return NULL;
}

UdpTrxComponent *GetTrxComponent(const UdpSocket *sock, const struct sockaddr *addr)
{
    if (UNLIKELY(sock == NULL || addr == NULL || sock->trxTable.components == NULL || g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Invalid input param, sock/addr/trxTable/config is NULL.");
        return NULL;
    }
    const struct sockaddr_in *addrIn = (const struct sockaddr_in *)addr;
    if (UNLIKELY(addrIn->sin_family != AF_INET)) {
        HLC_LOG_ERROR("Unsupported address family. family=%u.", addrIn->sin_family);
        return NULL;
    }
    /* 端口可能来自对端共享内存（伪造的连接请求），需先确认端口范围与映射有效性，
     * 再以映射结果作为 components 下标，避免 uint16 下溢或越界读。 */
    uint32_t realPort = ntohs(addrIn->sin_port);
    if (UNLIKELY(realPort < MIN_PORT || realPort > MAX_PORT || g_hlcConfig->udpPortMapping == NULL ||
                 g_hlcConfig->udpPortMapping[realPort] >= sock->trxTable.portRangeSize)) {
        HLC_LOG_ERROR("Port %u is out of udp intercept range.", realPort);
        return NULL;
    }
    uint32_t portOffset = g_hlcConfig->udpPortMapping[realPort];
    uint32_t ipOffset = 0;
    if (IsMulticastAddr(addr)) {
        ipOffset = (uint32_t)IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, addrIn->sin_addr.s_addr);
        if (ipOffset >= (uint32_t)g_hlcConfig->udpMulticastIpRangeSize) {
            HLC_LOG_ERROR("Multicast IP out of range.");
            return NULL;
        }
        ipOffset += (uint32_t)g_hlcConfig->udpRemoteIpRangeSize;
    } else {
        ipOffset = (uint32_t)IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr, addrIn->sin_addr.s_addr);
        if (ipOffset >= (uint32_t)g_hlcConfig->udpRemoteIpRangeSize) {
            HLC_LOG_ERROR("Remote IP out of range.");
            return NULL;
        }
    }
    if (portOffset >= sock->trxTable.portRangeSize) {
        HLC_LOG_ERROR("Port offset %u exceeds trx table size.", (uint32_t)portOffset);
        return NULL;
    }
    if (ipOffset >= sock->trxTable.ipAddrRangeSize) {
        HLC_LOG_ERROR("IP offset exceeds trx table size.");
        return NULL;
    }
    return &sock->trxTable.components[portOffset][ipOffset];
}

RETURN_CODE Index2Ip(uint32_t ipIndex, uint32_t portIndex, struct sockaddr *addr)
{
    int64_t normalRange = IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr, g_hlcConfig->maxRemoteIp.addr.s_addr);
    struct sockaddr_in *addrIn = (struct sockaddr_in *)addr;
    /* 地址族必须显式赋值：rdlist 的 remoteAddr 会作为接收元信息交给 dump 合成五元组，
     * 未赋值时 sin_family 为 0，dump 会判定为非 IPv4 而写出全 0 地址。 */
    addrIn->sin_family = AF_INET;
    if (ipIndex > normalRange) {
        /* index 在组播的范围 */
        if (inet_pton(AF_INET, g_hlcConfig->minMulticastIp.ip, &addrIn->sin_addr) != 1) {
            HLC_LOG_ERROR("Failed to convert ip str to sockaddr. ip str:%s", g_hlcConfig->minMulticastIp.ip);
            return HLC_ERR;
        }

        addrIn->sin_addr.s_addr += htonl(ipIndex);
        addrIn->sin_port = htons(GetRealPortFromIndex(portIndex));
        return HLC_OK;
    }
    if (inet_pton(AF_INET, g_hlcConfig->minRemoteIp.ip, &addrIn->sin_addr) != 1) {
        HLC_LOG_ERROR("Failed to convert ip str to sockaddr. ip str:%s", g_hlcConfig->minMulticastIp.ip);
        return HLC_ERR;
    }
    addrIn->sin_addr.s_addr += htonl(ipIndex);
    addrIn->sin_port = htons(GetRealPortFromIndex(portIndex));
    return HLC_OK;
}

/* 组播域地址换算：ipIndex 为 trxTable 内的下标（含单播区间基址），需先减去基址，
 * 再以组播区间起始地址为基准偏移，得到本端加入的组播域地址。 */
static RETURN_CODE MulticastIndex2Ip(uint32_t ipIndex, uint32_t portIndex, struct sockaddr *addr)
{
    if (UNLIKELY(addr == NULL || g_hlcConfig == NULL)) {
        return HLC_ERR;
    }
    if (UNLIKELY(ipIndex < (uint32_t)g_hlcConfig->udpRemoteIpRangeSize)) {
        HLC_LOG_ERROR("Multicast ip index %u is less than unicast range %u.", ipIndex,
                      (uint32_t)g_hlcConfig->udpRemoteIpRangeSize);
        return HLC_ERR;
    }
    uint32_t multiIndex = ipIndex - (uint32_t)g_hlcConfig->udpRemoteIpRangeSize;
    struct sockaddr_in *addrIn = (struct sockaddr_in *)addr;
    if (UNLIKELY(memset_s(addrIn, sizeof(*addrIn), 0, sizeof(*addrIn)) != EOK)) {
        HLC_LOG_ERROR("Failed to clear multicast sockaddr.");
        return HLC_ERR;
    }
    addrIn->sin_family = AF_INET;
    if (inet_pton(AF_INET, g_hlcConfig->minMulticastIp.ip, &addrIn->sin_addr) != 1) {
        HLC_LOG_ERROR("Failed to convert multicast ip str to sockaddr. ip str:%s", g_hlcConfig->minMulticastIp.ip);
        return HLC_ERR;
    }
    addrIn->sin_addr.s_addr += htonl(multiIndex);
    addrIn->sin_port = htons(GetRealPortFromIndex(portIndex));
    return HLC_OK;
}

/* 填充单条组播 rdlist 表项：remoteAddr 取发端地址，multicastAddr 取本端加入的组播域地址。
 * 组播在 trxTable 中的 ipIndex 含单播区间基址，由 MulticastIndex2Ip 负责换算。 */
static RETURN_CODE FillRdListMulticastItem(uint32_t ipIndex, uint32_t portIndex, const UdpSocket *sock,
                                           UdpTrxRdlist *rdList, UbrTrx *trx)
{
    UdpRdListComponent *item = &rdList->components[rdList->size];
    RETURN_CODE ret =
        GetRemoteAddrFromMemName(trx->remoteShm.name, &sock->sock.localAddr, &item->remoteAddr, UDP_TRX_TYPE_MULTICAST);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Failed to get sender addr from mem name. ret=%d, fd=%d.", ret, sock->sock.fd);
        return HLC_ERR;
    }
    ret = MulticastIndex2Ip(ipIndex, portIndex, &item->multicastAddr);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Failed to constuct multicast addr from indexes. ret=%d, fd=%d.", ret, sock->sock.fd);
        return HLC_ERR;
    }
    item->isMulticast = 1;
    item->trx = trx;
    rdList->size++;
    return HLC_OK;
}

/* 已加入组播域时，把所有 node 对应的 trx 加入 rdlist */
static RETURN_CODE FillRdListMulticast(uint32_t ipIndex, uint32_t portIndex, const UdpSocket *sock,
                                       UdpTrxRdlist *rdList, UdpTrxComponent *component)
{
    for (uint8_t trxIndex = 0; trxIndex < MAX_NODE_NUM; trxIndex++) {
        if (component->trxlist[trxIndex] == NULL) {
            continue;
        }
        if (UNLIKELY(rdList->size >= UDP_TRX_READLIST_CAP)) {
            HLC_LOG_ERROR("Reaches the maxium of rdlist, fd=%d.", sock->sock.fd);
            return MPA_UDP_RDLIST_FULL;
        }
        RETURN_CODE ret = FillRdListMulticastItem(ipIndex, portIndex, sock, rdList, component->trxlist[trxIndex]);
        if (UNLIKELY(ret != HLC_OK)) {
            return ret;
        }
    }
    return HLC_OK;
}

RETURN_CODE FillRdList(uint32_t ipIndex, uint32_t portIndex, const UdpSocket *sock, UdpTrxRdlist *rdList)
{
    if (rdList->size >= UDP_TRX_READLIST_CAP) {
        HLC_LOG_ERROR("Reaches the maxium of rdlist, fd=%d.", sock->sock.fd);
        return MPA_UDP_RDLIST_FULL;
    }
    UdpTrxComponent *component = &sock->trxTable.components[portIndex][ipIndex];
    RETURN_CODE ret = HLC_ERR;
    if (component->trxlist == NULL) {
        return HLC_OK;
    }
    if (component->type == UDP_TRX_TYPE_MULTICAST && component->isMulticastJoined == 0) {
        /* 如果该socket没有加入该组播域，用作组播的trx则不用作收 */
        return HLC_OK;
    }
    if (component->type == UDP_TRX_TYPE_MULTICAST) {
        return FillRdListMulticast(ipIndex, portIndex, sock, rdList, component);
    }
    ret = Index2Ip(ipIndex, portIndex, &rdList->components[rdList->size].remoteAddr);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to constuct sockaddr from indexes. ret=%d, fd=%d.", ret, sock->sock.fd);
        return HLC_ERR;
    }
    rdList->components[rdList->size].isMulticast = 0;
    rdList->components[rdList->size++].trx = component->trxlist[0];
    return HLC_OK;
}

RETURN_CODE ConstructRdList(UdpSocket *sock, RdListType type)
{
    HLC_LOG_INFO("UbrTrx table change, fd=%d, type=%d", sock->sock.fd, type);
    UdpTrxRdlist *rdlist = type == RD_NORMAL ? &sock->rdlist : &sock->epollRdList;
    FREE_PTR(rdlist->components);
    rdlist->size = 0;
    rdlist->statIdx = 0;

    rdlist->components = (UdpRdListComponent *)calloc(UDP_TRX_READLIST_CAP, sizeof(UdpRdListComponent));
    if (rdlist->components == NULL) {
        HLC_LOG_ERROR("Failed to calloc ubr trx array for rdlist. errno=%d, fd=%d.", errno, sock->sock.fd);
        return HLC_ERR;
    }
    RETURN_CODE ret = HLC_ERR;

    uint32_t baseIndex = 0;
    if (sock->connectedAddrSet) { // 若socket已被connected, 则更新rdlist时单播仅尝试加入connect地址，组播不受影响
        baseIndex = (uint32_t)g_hlcConfig->udpRemoteIpRangeSize;
        ret = FillRemoteIpToRdlist(sock, rdlist);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to fill rdList. ret=%d, fd=%d.", ret, sock->sock.fd);
        }
    }

    for (uint32_t portIndex = 0; portIndex < sock->trxTable.portRangeSize; portIndex++) {
        for (uint32_t ipIndex = baseIndex; ipIndex < sock->trxTable.ipAddrRangeSize; ipIndex++) {
            ret = FillRdList(ipIndex, portIndex, sock, rdlist);
            if (ret == MPA_UDP_RDLIST_FULL) {
                break;
            }
            if (ret != HLC_OK) {
                HLC_LOG_ERROR("Failed to fill rdList. ret=%d, fd=%d.", ret, sock->sock.fd);
                return HLC_ERR;
            }
        }
    }
    return HLC_OK;
}

RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr,
    UbrTrx * const trx, UDP_MULTICAST_PARAM multicastFlag)
{
    if (UNLIKELY(sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_ERROR("Add trx fail, the Socket is already closing or closed. fd=%d, errno=%d",
            sock == NULL ? -1 : sock->sock.fd, errno);
        return HLC_ERR;
    }
    trx->callbackArgs = &sock->sock;
    UdpTrxComponent *component = GetTrxComponent(sock, addr);
    if (UNLIKELY(component == NULL)) {
        HLC_LOG_ERROR("Failed to get component. fd=%d.", sock->sock.fd);
        return HLC_ERR;
    }
    RETURN_CODE ret = HLC_ERR;
    if (multicastFlag == MP_IS_NOT_MULTICAST_TRX) {
        ret = AddTrxNormal(component, trx, addr);
    } else {
        ret = AddTrxMulticast(component, trx, multicastFlag);
    }
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Add trx failed. shmName=%s, fd=%d", trx->localShm.name, sock->sock.fd);
        return ret;
    }
    DSB();
    ATOMIC_ADD(sock->trxTable.version, 1);
    HLC_LOG_INFO("Add trx success. shmName=%s, fd=%d", trx->localShm.name, sock->sock.fd);
    return HLC_OK;
}

RETURN_CODE UdpTrxConnect(UdpSocket * const udpSock, const char *remoteIpHex, const char *memName,
    UbrTrx **sockTrx, uint32_t shmNameFlag)
{
    RETURN_CODE ret = HLC_ERR;
    uint32_t isLocal = ((shmNameFlag & UDP_SHM_LOCAL_CONNECT) == 0) ? 0 : 1;
    uint32_t shmFlag = ((shmNameFlag & UDP_SHM_REMOTE_LOCAL) == 0) ? 0 : 1;
    uint32_t localReuse = ((shmNameFlag & UDP_SHM_LOCAL_REUSE) == 0) ? 0 : 1;
    uint32_t remoteReuse = ((shmNameFlag & UDP_SHM_REMOTE_REUSE) == 0) ? 0 : 1;
    UbrTrxType type = ((shmNameFlag & UDP_SHM_MULTICAST) == 0) ? UDP_TRX : UDP_QUICK_TRX; // 组播场景首次建链需快速响应
    uint32_t reuseTimes = remoteReuse == 0 ? 0 : g_hlcConfig->reuseTimes;

    for (uint32_t idx = 0; idx <= reuseTimes; idx++) {
        char connectShmName[SHM_MAX_NAME_BUFF_LEN];
        char listenerName[SHM_MAX_NAME_BUFF_LEN];
        int res = -1;
        if (localReuse || remoteReuse) {
            res = snprintf_s(connectShmName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%u_%u",
                memName, shmFlag == 0 ? udpSock->reuseIndex : idx, shmFlag == 0 ? idx : udpSock->reuseIndex);
        } else {
            res = snprintf_s(connectShmName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", memName);
        }

        if (UNLIKELY(res < 0)) {
            HLC_LOG_ERROR("Copy client localTrx shared memory name failed, localName=%s, ret=%d, fd=%d.",
                connectShmName, res, udpSock->sock.fd);
            continue;
        }

        if (idx == 0) {
            res = snprintf_s(listenerName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", remoteIpHex);
        } else {
            res = snprintf_s(listenerName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%u", remoteIpHex, idx);
        }

        if (UNLIKELY(res < 0)) {
            HLC_LOG_ERROR("Copy listener shared memory name failed, name=%s, ret=%d, fd=%d.",
                listenerName, res, udpSock->sock.fd);
            continue;
        }

        ret = UbrTrxConnect(listenerName, connectShmName, (uint32_t)udpSock->sock.fd, sockTrx, type, isLocal);
        if (ret != HLC_OK) {
            continue;
        }
        return HLC_OK;
    }
    return ret;
}

static int FillUdpSrcSockAddr(struct sockaddr *srcAddr, socklen_t *addrLen, const UdpRdListComponent *curComponent)
{
    size_t addrSize = sizeof(struct sockaddr);
    size_t destCap = (addrLen != NULL) ? *addrLen : addrSize;
    size_t copySize = (destCap < addrSize) ? destCap : addrSize;
    if (copySize > 0 && memcpy_s(srcAddr, destCap, &curComponent->remoteAddr, copySize) != EOK) {
        HLC_LOG_ERROR("Failed to fill src sockaddr.");
        return -1;
    }
    if (copySize >= sizeof(sa_family_t)) {
        ((struct sockaddr_in *)srcAddr)->sin_family = AF_INET;
    }
    if (addrLen != NULL) {
        *addrLen = (socklen_t)addrSize;
    }
    return 0;
}

/* 填充接收报文的地址元信息：单播时 srcAddr 为对端地址；组播时 srcAddr 为发端地址，
 * groupAddr 为本端加入的组播域地址（dump 需要用它作为目的地址）。 */
static void FillUdpRecvMeta(UdpRecvMeta *meta, const UdpRdListComponent *curComponent)
{
    if (meta == NULL || curComponent == NULL) {
        return;
    }
    if (UNLIKELY(memset_s(meta, sizeof(*meta), 0, sizeof(*meta)) != EOK)) {
        HLC_LOG_ERROR("Failed to clear udp recv meta.");
        return;
    }
    meta->srcAddr = curComponent->remoteAddr;
    meta->isMulticast = curComponent->isMulticast;
    if (curComponent->isMulticast != 0) {
        meta->groupAddr = curComponent->multicastAddr;
    }
}

ssize_t FairRecvmsg(UdpSocket * const udpSocket, const struct iovec *iov, int iovcnt,
    struct sockaddr *srcAddr, socklen_t *addrLen, UdpRecvMeta *meta, int flag, uint64_t endNs)
{
    /* 如果socket没有被connected则尝试用公平轮转去接收消息 */
    size_t curIndex = udpSocket->rdlist.statIdx;
    ssize_t recvSize = 0;
    uint32_t cnt = 0;
    for (; recvSize <= 0; curIndex = udpSocket->rdlist.size == 0 ? 0 : (curIndex + 1) % udpSocket->rdlist.size) {
        if (UNLIKELY(udpSocket->trxTable.version != udpSocket->trxTable.lastVersion)) {
            return MPA_UDP_OLD_RDLIST;
        }
        if (UNLIKELY(SockIsTimeoutExpired(endNs))) {
            errno = EAGAIN;
            return -1;
        }

        if (udpSocket->rdlist.size == 0) {
            if (IsSocketNonBlock(flag, (int)udpSocket->sock.sflag)) {
                errno = EAGAIN;
                /* 如果非阻塞则返回负1 */
                return -1;
            }
            /* 阻塞直到有值，退避避免忙等空转 */
            usleep(SOCKET_RECV_BUSY_WAIT_US);
            continue;
        }

        UdpRdListComponent *curComponent = udpSocket->rdlist.components + curIndex;
        UbrTrx *trx = curComponent->trx;
        if (trx == NULL) {
            /* 规避 */
            continue;
        }

        ++cnt;
        recvSize = UbrTrxRecvmsg(trx, iov, iovcnt);
        if (UNLIKELY(recvSize < 0 && recvSize != HLC_RETRY)) {
            HLC_LOG_ERROR("Failed to recv from trx ret:%ld, fd=%d.", recvSize, udpSocket->sock.fd);
            return -1;
        }
        if (recvSize > 0 && srcAddr != NULL && FillUdpSrcSockAddr(srcAddr, addrLen, curComponent) != 0) {
            return -1;
        }
        if (recvSize > 0 && meta != NULL) {
            FillUdpRecvMeta(meta, curComponent);
        }
        if (UNLIKELY(recvSize < 0 && cnt >= udpSocket->rdlist.size &&
                     IsSocketNonBlock(flag, (int)udpSocket->sock.sflag))) {
            /* 存在trx，但是所有trx都没数据，非阻塞模式返回 */
            errno = EAGAIN;
            return -1;
        }
    }

    udpSocket->rdlist.statIdx = (udpSocket->rdlist.statIdx + 1) % udpSocket->rdlist.size;
    return recvSize;
}

ssize_t FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen, UdpRecvMeta *meta, int flag, uint64_t endNs)
{
    /* 如果socket没有被connected则尝试用公平轮转去接收消息 */
    size_t curIndex = udpSocket->rdlist.statIdx;
    ssize_t recvSize = 0;
    uint32_t cnt = 0;
    for (; recvSize <= 0; curIndex = udpSocket->rdlist.size == 0 ? 0 : (curIndex + 1) % udpSocket->rdlist.size) {
        if (UNLIKELY(udpSocket->sock.status >= SOCKET_STATUS_CLOSING)) {
            errno = EBADF;
            HLC_LOG_ERROR("Failed to recv from trx, udp socket fd=%d, errno=%d", udpSocket->sock.fd, errno);
            return HLC_ERR;
        }
        if (UNLIKELY(udpSocket->trxTable.version != udpSocket->trxTable.lastVersion)) {
            return MPA_UDP_OLD_RDLIST;
        }
        if (UNLIKELY(SockIsTimeoutExpired(endNs))) {
            errno = EAGAIN;
            return -1;
        }
        if (udpSocket->rdlist.size == 0) {
            if (IsSocketNonBlock(flag, (int)udpSocket->sock.sflag)) {
                errno = EAGAIN;
                /* 如果非阻塞则返回负1 */
                return -1;
            }
            /* 阻塞直到有值，退避避免忙等空转 */
            usleep(SOCKET_RECV_BUSY_WAIT_US);
            continue;
        }

        UdpRdListComponent *curComponent = udpSocket->rdlist.components + curIndex;
        UbrTrx *trx = curComponent->trx;

        ++cnt;
        recvSize = UbrTrxRecv(trx, buf, (uint32_t)size);
        if (UNLIKELY(recvSize < 0 && recvSize != HLC_RETRY)) {
            HLC_LOG_ERROR("Failed to recv from trx ret:%d, fd=%d.", recvSize, udpSocket->sock.fd);
            return -1;
        }
        if (recvSize > 0 && srcAddr != NULL && FillUdpSrcSockAddr(srcAddr, addrLen, curComponent) != 0) {
            return -1;
        }
        if (recvSize > 0 && meta != NULL) {
            FillUdpRecvMeta(meta, curComponent);
        }
        if (UNLIKELY(recvSize <= 0 && (cnt == udpSocket->rdlist.size) &&
            IsSocketNonBlock(flag, (int)udpSocket->sock.sflag))) {
            /* 存在trx，但是所有trx都没数据，非阻塞模式返回 */
            errno = EAGAIN;
            return -1;
        }
    }
    udpSocket->rdlist.statIdx = (udpSocket->rdlist.statIdx + 1) % udpSocket->rdlist.size;
    return recvSize;
}

RETURN_CODE GetRemoteAddrFromMemName(const char *name, const struct sockaddr *localAddr,
    struct sockaddr *addr, UDP_TRX_TYPE type)
{
    if (UNLIKELY(name == NULL || localAddr == NULL || addr == NULL)) {
        HLC_LOG_ERROR("Invalid param.");
        return HLC_ERR;
    }
    char *copy = strdup(name);
    if (UNLIKELY(!copy)) {
        HLC_LOG_ERROR("Failed to duplicate the string. errno=%d.", errno);
        return HLC_ERR;
    }

    RETURN_CODE ret = HLC_ERR;
    char *secondIpStart;
    char *delimiter = strchr(copy, '_');
    if (UNLIKELY(delimiter == NULL)) {
        HLC_LOG_ERROR("Invalid shm name, missing '_' delimiter. name:%s.", name);
        goto cleanup;
    }
    *delimiter = '\0';
    secondIpStart = strchr(delimiter + 1, '_');
    if (UNLIKELY(secondIpStart == NULL)) {
        HLC_LOG_ERROR("Invalid shm name, missing second '_' delimiter. name:%s.", name);
        goto cleanup;
    }
    if (type == UDP_TRX_TYPE_MULTICAST) {
        secondIpStart = strchr(secondIpStart + 1, '_');
        if (UNLIKELY(secondIpStart == NULL)) {
            HLC_LOG_ERROR("Invalid shm name, missing third '_' delimiter. name:%s.", name);
            goto cleanup;
        }
    }
    *secondIpStart = '\0';

    struct sockaddr firstAddr, secondAddr;
    if (UNLIKELY((ret = IpHexStr2SockAddr(delimiter + 1, &firstAddr)) != HLC_OK)) {
        HLC_LOG_ERROR("Failed to conver first ip str to addr. str:%s.", delimiter + 1);
        goto cleanup;
    }
    if (UNLIKELY((ret = IpHexStr2SockAddr(secondIpStart + 1, &secondAddr)) != HLC_OK)) {
        HLC_LOG_ERROR("Failed to conver second ip str to addr. str:%s.", secondIpStart + 1);
        goto cleanup;
    }
    *addr = (type != UDP_TRX_TYPE_MULTICAST && SockAddrCmp(&firstAddr, localAddr) == 1)
        ? secondAddr : firstAddr;

cleanup:
    FREE_PTR(copy);
    return ret;
}

#define SHM_NAME_ALLOWED_CHARS "HLCS_0123456789ABCDEFabcdef:_"  // 前缀HLC_/S/C后缀 + IP hex(C0A80101:1F90) + 下划线
#define SHM_NAME_MAX_SEPARATOR_CNT 10                        // 名称段字段数量上限，防极端长度输入

RETURN_CODE CheckMemNameFormat(const char *name, UDP_TRX_TYPE type)
{
    if (UNLIKELY(name == NULL)) {
        HLC_LOG_ERROR("Invalid param.");
        return HLC_ERR;
    }
    size_t nameLen = strlen(name);
    if (UNLIKELY(nameLen == 0 || nameLen > (size_t)SHM_MAX_NAME_LEN)) {
        HLC_LOG_ERROR("Invalid shm name length=%zu, which is not between 1 and %d. name:%s.",
            nameLen, SHM_MAX_NAME_LEN, name);
        return HLC_ERR;
    }
    uint32_t separatorCnt = 0;
    for (const char *p = name; *p != '\0'; p++) {
        if (*p == '_') {
            separatorCnt++;
            continue;
        }
        if (UNLIKELY(strchr(SHM_NAME_ALLOWED_CHARS, *p) == NULL)) {
            HLC_LOG_ERROR("Invalid char '%c' in shm name. name:%s.", *p, name);
            return HLC_ERR;
        }
    }
    uint32_t minSeparatorCnt = (type == UDP_TRX_TYPE_MULTICAST) ? 3 : 2;
    if (UNLIKELY(separatorCnt < minSeparatorCnt || separatorCnt > SHM_NAME_MAX_SEPARATOR_CNT)) {
        HLC_LOG_ERROR("Invalid shm name format, separator count=%u, range=[%u, %u]. name:%s.",
            separatorCnt, minSeparatorCnt, SHM_NAME_MAX_SEPARATOR_CNT, name);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE HandleAcceptTrx(UdpSocket * const udpSock, UbrTrx *ubrTrx, uint32_t multicastFlag)
{
    UDP_TRX_TYPE trxType = (multicastFlag == MP_IS_NOT_MULTICAST_TRX) ?
        UDP_TRX_TYPE_NORMAL : UDP_TRX_TYPE_MULTICAST;
    RETURN_CODE ret = CheckMemNameFormat(ubrTrx->remoteShm.name, trxType);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Invalid shm name format. name=%s, fd=%d.", ubrTrx->remoteShm.name, udpSock->sock.fd);
        UbrTrxClose(ubrTrx);
        return HLC_ERR;
    }

    struct sockaddr remoteAddr = {0};
    if (multicastFlag == MP_IS_NOT_MULTICAST_TRX) {
        ret = GetRemoteAddrFromMemName(ubrTrx->remoteShm.name, &udpSock->sock.localAddr, &remoteAddr,
            UDP_TRX_TYPE_NORMAL);
    } else {
        ret = GetMulticastIpFromMemName(ubrTrx->remoteShm.name, &remoteAddr);
    }
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to get addr from memory name. ret=%d, fd=%d.", ret, udpSock->sock.fd);
        UbrTrxClose(ubrTrx);
        return HLC_ERR;
    }
    /* 接收侧源认证：拒绝黑名单源或白名单外的源，与 connect 侧黑白名单语义一致（CWE-862） */
    if (multicastFlag == MP_IS_NOT_MULTICAST_TRX &&
        (IsInList(&remoteAddr, LIST_TYPE_BLACK) || !IsInList(&remoteAddr, LIST_TYPE_WHITE))) {
        HLC_LOG_WARN("Accept a connection from unauthorized source, drop it.");
        UbrTrxClose(ubrTrx);
        return HLC_RETRY;
    }
    ret = AddTrx(udpSock, &remoteAddr, ubrTrx, multicastFlag);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to add trx to recv socket fd=%d.", udpSock->sock.fd);
        UbrTrxClose(ubrTrx);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE TryAccept(UbrListener *listener, UdpSocket * const udpSock,
    uint32_t maxTry, uint32_t multicastFlag)
{
    UbrTrx *ubrTrx = NULL;
    uint32_t retry = 0;

    while (retry++ < maxTry) {
        if (UNLIKELY(udpSock == NULL || udpSock->sock.status >= SOCKET_STATUS_CLOSING)) {
            HLC_LOG_ERROR("Sock is null or closing, try accept fail, fd=%d.", udpSock == NULL ? -1 : udpSock->sock.fd);
            return HLC_ERR;
        }
        RETURN_CODE ret = UbrListenerAccept(listener, (uint32_t)udpSock->sock.fd, &ubrTrx, UDP_TRX);
        if (ret != HLC_OK) {
            HLC_LOG_WARN_LIMIT("Failed to accept a connection.");
            continue;
        }
        RETURN_CODE handleRet = HandleAcceptTrx(udpSock, ubrTrx, multicastFlag);
        if (handleRet == HLC_RETRY) {
            continue;
        }
        if (handleRet != HLC_OK) {
            return handleRet;
        }
        break;
    }
    if (retry > ACCEPT_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to accept a connection after %d retries. listener: %s.",
            retry, listener->listenerShm.name);
        return HLC_RETRY;
    }
    HLC_LOG_INFO("Accept a connection. listener: %s.", listener->listenerShm.name);
    return HLC_OK;
}

bool IsPortReuse(UdpSocket * const sock, const struct sockaddr_in *addr, bool isLocal)
{
    if (g_reuseports == NULL || sock == NULL || addr == NULL) {
        return false;
    }
    bool reuseFlag = true; // 对于远端port，均视为开启reuse
    if (isLocal) {
        reuseFlag = sock->sock.reuseFlag;
    }
    uint32_t portIndex = GetPortOffset(ntohs(addr->sin_port));
    return (g_reuseports[portIndex] == 1) && reuseFlag;
}

RETURN_CODE InitReusePorts(size_t portRangeSize)
{
    LOCK_GUARD(g_rePortLock);
    if (g_reuseports != NULL) {
        return HLC_OK;
    }
    g_reuseports = (uint32_t*)calloc(portRangeSize, sizeof(uint32_t));
    if (g_reuseports == NULL) {
        HLC_LOG_ERROR("Allocate udp reuse ports table failed.");
        return HLC_ERR;
    }
    for (uint32_t i = 0; i < g_hlcConfig->reusePorts.arraySize; i++) {
        uint32_t port = g_hlcConfig->reusePorts.arrayList.intArray[i];
        uint32_t portIndex = GetPortOffset((uint16_t)port);
        if (portIndex < portRangeSize) {
            g_reuseports[portIndex] = 1;
        }
    }
    return HLC_OK;
}

void DestroyReusePorts(void)
{
    FREE_PTR(g_reuseports);
}

void UdpUtilsResetLockAfterFork(void)
{
    (void)pthread_mutex_init(&g_rePortLock, NULL);
}
