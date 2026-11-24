/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 组播
* Created: 2025/08/16
*/
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <semaphore.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include "securec.h"
#include "hlc_config.h"
#include "common.h"
#include "shm_def.h"
#include "shm_mgr.h"
#include "shm_ubs.h"
#include "ubr_trx.h"
#include "ip_utils.h"
#include "ubs_mem_def.h"
#include "ubs_mem.h"
#include "ubr_listener.h"
#include "timer_mgr.h"
#include "port_mgr.h"
#include "thread_lock.h"
#include "udp_utils.h"
#include "udp_mcast.h"

static MulticastStatusTable *g_statusTable = NULL;
static SHM g_multicastShms[MAX_NODE_NUM];
static uint32_t g_nodeStatus = UINT32_MAX;
static int g_mapTimerFd = -1;

static pthread_mutex_t g_mapLock = PTHREAD_MUTEX_INITIALIZER;

static RETURN_CODE ConstructNamesForConnect(const struct sockaddr *remoteAddr, const struct sockaddr *localAddr,
    char *remoteName, char *memName, uint32_t node);
static void UdpSocketConnectTimer(UdpSocket * const sock, const struct sockaddr *multicastAddr,
    uint32_t nodeIndex, uint32_t offset, uint32_t shmNameFlag);
static RETURN_CODE StartMulticastAcceptTimer(UdpSocket *sock, uint32_t ipIndex);
static RETURN_CODE StartMulticastNotifyTimer(UdpSocket *sock, uint32_t ipIndex, struct sockaddr_in *addrIn);
static RETURN_CODE MulticastNotifyNode(uint32_t nodeLocation, uint32_t mulRangeIndex, uint32_t portIndex);
STATIC INLINE RETURN_CODE CheckJoinedStatus(const UdpSocket *sock, uint32_t nodeIndex, uint32_t offset);
STATIC RETURN_CODE MulticastUbrConnect(UdpSocket * const sock, const struct sockaddr *multicastAddr,
    uint32_t nodeIndex, uint32_t offset);

/* 组播状态表 joinedStatus 的合法下标上界（不含）。与 GetMulticastStatusTableShmSize 使用同一公式，
 * 供写入路径校验 offset，避免 nodeLocation 越界时写到表外或串到相邻槽位。 */
static inline size_t GetMulticastStatusCount(void)
{
    return (size_t)g_hlcConfig->udpTotalPorts * MAX_NODE_NUM * (size_t)g_hlcConfig->udpMulticastIpRangeSize;
}

size_t GetMulticastStatusTableShmSize(void)
{
    size_t statusCount = GetMulticastStatusCount();
    if (statusCount > (size_t)MULTICAST_STATUS_CAP) {
        HLC_LOG_ERROR("Multicast status count=%zu exceeds cap=%zu.", statusCount, (size_t)MULTICAST_STATUS_CAP);
        return 0;
    }

    size_t requiredMemory = sizeof(MulticastStatus) + statusCount * sizeof(uint8_t);
    return ((requiredMemory + SHM_ALLOC_UNIT_SIZE - 1) / SHM_ALLOC_UNIT_SIZE) * SHM_ALLOC_UNIT_SIZE;
}

UDP_TRX_TYPE ShmType(const char *name)
{
    /*
    Unicast:
    HLC_IP:PORT_IP:PORT_S/C                          total 3'_', 2'_' before second':'
    HLC_IP:PORT_IP:PORT_IDX_IDX_S/C                  total 5'_', 2'_' before second':'
    Multicast：
    HLC_IP:PORT_NODE_IP:PORT_NODE_S/C                total 5'_', 3'_' before second':'
    HLC_IP:PORT_NODE_IP:PORT_NODE_IDX_IDX_S/C        total 7'_', 3'_' before second':'
    */
    int count = 0;
    int colonCount = 0;
    while (*name != '\0' && colonCount <= 1) {
        if (*name == ':') {
            colonCount++;
        }
        if (*name == '_') {
            count++;
        }
        name++;
    }

    if (count > 2) { // 大于2则为组播共享内存
        return UDP_TRX_TYPE_MULTICAST;
    }

    return UDP_TRX_TYPE_NORMAL;
}

uint64_t GetMulticastAddrOffset(const UdpSocket *sock, const struct sockaddr_in *addr, uint32_t nodeIndex)
{
    // 上层确保sock, addr非空；port/ip越界时返回UINT64_MAX，由调用方兜底
    uint16_t realPort = ntohs(addr->sin_port);
    if (UNLIKELY(g_hlcConfig == NULL || g_hlcConfig->udpPortMapping == NULL ||
        g_hlcConfig->udpPortMapping[realPort] >= sock->trxTable.portRangeSize)) {
        HLC_LOG_ERROR("Multicast port %u is out of range.", (uint32_t)realPort);
        return UINT64_MAX;
    }
    int64_t ipRangeOffset = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, addr->sin_addr.s_addr);
    if (UNLIKELY(ipRangeOffset < 0 || ipRangeOffset >= g_hlcConfig->udpMulticastIpRangeSize)) {
        HLC_LOG_ERROR("Multicast ip is out of range.");
        return UINT64_MAX;
    }
    uint32_t portIndex = g_hlcConfig->udpPortMapping[realPort];
    uint32_t ipRangeIndex = (uint32_t)ipRangeOffset;
    return (ipRangeIndex * sock->trxTable.portRangeSize * MAX_NODE_NUM) + portIndex * MAX_NODE_NUM + nodeIndex;
}

RETURN_CODE UdpMultiListenerDestroy(MultiListener *multicastListener)
{
    RETURN_CODE ret = HLC_OK;

    if (multicastListener == NULL || multicastListener->listener == NULL) {
        return ret;
    }

    DeleteTimerSafe(multicastListener->notifierFd);
    DeleteTimerSafe(multicastListener->timerFd);
    /* 尝试删除socket中的listener */
    ret = UbrListenerDestroy(multicastListener->listener);
    while (ret == SHM_ERR_RESOURCE_ATTACHED) {
        HLC_LOG_WARN_LIMIT("Attempt to destroy listener. Some resources are still attached.");
        ret = UbrListenerDestroy(multicastListener->listener);
        usleep(LISTENER_DESTROY_RETRY_INTERVAL);
    }

    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to destroy listener. ret=%d.", ret);
    }
    multicastListener->listener = NULL;
    return ret;
}

RETURN_CODE CloseUdpMultiListener(UdpSocket * const udpSocket)
{
    if (udpSocket->multicastListener == NULL) {
        return HLC_OK;
    }
    
    RETURN_CODE ret = HLC_OK;
    for (uint32_t index = 0;index < g_hlcConfig->udpMulticastIpRangeSize; index++) {
        (void)UdpMultiListenerDestroy(&udpSocket->multicastListener[index]);
    }
    udpSocket->multicastListener = NULL;
    return ret;
}

RETURN_CODE InitUdpSocketConnectStatusTable(MultitConnect **multicastConnectStatusTable)
{
    size_t size = (size_t)g_hlcConfig->udpMulticastIpRangeSize * (size_t)g_hlcConfig->udpTotalPorts * MAX_NODE_NUM;
    *multicastConnectStatusTable = (MultitConnect *)calloc(size, sizeof(MultitConnect));
    if (*multicastConnectStatusTable == NULL) {
        HLC_LOG_ERROR("Failed to calloc the table, errno=%d.", errno);
        return HLC_ERR;
    }
    return HLC_OK;
}

void DestroyUdpSocketMultitConnect(MultitConnect *multitConnect)
{
    if (multitConnect == NULL) { return; }
    // 当前配置规格可确保size不溢出
    size_t size = (size_t)g_hlcConfig->udpMulticastIpRangeSize * (size_t)g_hlcConfig->udpTotalPorts * MAX_NODE_NUM;
    for (size_t idx = 0;idx < size; idx++) {
        if (multitConnect[idx].timerFd == 0) {
            continue;
        }
        DeleteTimerSafe(multitConnect[idx].timerFd);
    }
    FREE_PTR(multitConnect);
}

RETURN_CODE AddTrxMulticast(UdpTrxComponent *component, UbrTrx *trx, UDP_MULTICAST_PARAM multicastFlag)
{
    if (UNLIKELY(component->trxlist == NULL)) {
        component->trxlist = (UbrTrx **)calloc(MAX_NODE_NUM, sizeof(UbrTrx *));
        if (component->trxlist == NULL) {
            HLC_LOG_ERROR("Failed to allocate space for multicast trx list. errno=%d.", errno);
            return HLC_ERR;
        }
    }
    uint16_t remoteNodeLocation = 0;
    int retNum = 0;
    if (multicastFlag == MP_NOT_JOINED) {
        /* 通常来自于connect获得到的trx, 所以需要获取对端的nodelocation */
        retNum = sscanf_s(trx->localShm.name, "%*[^_]_%*[^_]_%*[^_]_%*[^_]_%hu", &remoteNodeLocation);
    } else {
        /* 通常来自于组播listener的accept，需要获取对端的nodelocation */
        retNum = sscanf_s(trx->localShm.name, "%*[^_]_%*[^_]_%hu", &remoteNodeLocation);
    }
    if (retNum != 1 || remoteNodeLocation <= 0 || remoteNodeLocation > MAX_NODE_NUM) {   // 1 <= eid <= MAX_NOEE_NUM
        HLC_LOG_ERROR("Failed to extract remote node num.");
        return HLC_ERR;
    }
    component->type = UDP_TRX_TYPE_MULTICAST;
    component->isMulticastJoined = multicastFlag == MP_NOT_JOINED ? 0 : 1;
    if (component->trxlist[remoteNodeLocation - 1] != NULL) {
        HLC_LOG_WARN("Node conflict. Cannot accept a trx from same node and having same ip addr.");
        trx->isLocal = (remoteNodeLocation == g_hlcConfig->nodeLocation) ? 1 : 0;
        if (remoteNodeLocation <= 4) { // 支持组播2:1, 当前客户场景组网 <= 4节点
            uint32_t trxIdx = (uint32_t)remoteNodeLocation - 1U + 4U;
            if (component->trxlist[trxIdx] != NULL){
                HLC_LOG_WARN("Node conflict. Cannot accept a trx from same node and having same ip addr.");
                return HLC_ERR;
            }
            component->trxlist[trxIdx] = trx;
        }
        return HLC_OK;
    }
    trx->isLocal = (remoteNodeLocation == g_hlcConfig->nodeLocation) ? 1 : 0;
    component->trxlist[remoteNodeLocation - 1] = trx;
    return HLC_OK;
}

STATIC RETURN_CODE MulticastUbrConnect(UdpSocket * const sock, const struct sockaddr *multicastAddr,
    uint32_t nodeIndex, uint32_t offset)
{
    RETURN_CODE retCode = HLC_OK;
    char remoteName[SHM_MAX_NAME_LEN];
    char memName[SHM_MAX_NAME_LEN];

    if (UNLIKELY(sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING)) {
        HLC_LOG_ERROR("Socket is closing, can not connect with node %d.", nodeIndex + 1);
        errno = EBADF;
        HLC_LOG_ERROR("Multicast connect fail, the Socket is already closing or closed, can not connect with node %d,"
            "fd=%d, errno=%d", nodeIndex + 1, sock == NULL ? -1 : sock->sock.fd, errno);
        return HLC_ERR;
    }
    if (CheckJoinedStatus(sock, nodeIndex, offset) != HLC_OK) { return HLC_ERR; }

    if (sock->multitConnect[offset].connectedStatus != UDP_MULTI_NOT_CONNECTED) {
        return sock->multitConnect[offset].connectedStatus == UDP_MULTI_CONNECTED ? HLC_OK : HLC_ERR;
    }

    retCode = ConstructNamesForConnect(multicastAddr, &sock->sock.localAddr, remoteName, memName, nodeIndex + 1);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to construct mem names for connection, ret=%d, fd=%d, node=%d.",
            retCode, sock->sock.fd, nodeIndex + 1);
        return HLC_ERR;
    }

    uint32_t shmNameFlag = UDP_SHM_MULTICAST;
    shmNameFlag |= (nodeIndex == (g_hlcConfig->nodeLocation - 1)) ? UDP_SHM_LOCAL_CONNECT : 0;
    shmNameFlag |= IsPortReuse(sock, (const struct sockaddr_in*)&sock->sock.localAddr, 1) ? UDP_SHM_LOCAL_REUSE : 0;
    shmNameFlag |= IsPortReuse(sock, (const struct sockaddr_in*)multicastAddr, 0) ? UDP_SHM_REMOTE_REUSE : 0;

    UbrTrx *ubrTrx = NULL;
    retCode = UdpTrxConnect(sock, remoteName, memName, &ubrTrx, shmNameFlag);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to connect with node %d, retcode=%d, fd=%d.", nodeIndex + 1, retCode, sock->sock.fd);
        sock->multitConnect[offset].connectedStatus = UDP_MULTI_CONNECTING;
        UdpSocketConnectTimer(sock, multicastAddr, nodeIndex, offset, shmNameFlag);
        return retCode;
    }

    retCode = AddTrx(sock, multicastAddr, ubrTrx, MP_NOT_JOINED);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to add trx to container. rc=%d, fd=%d, node=%d.", retCode, sock->sock.fd, nodeIndex + 1);
        UbrTrxClose(ubrTrx);
        sock->multitConnect[offset].connectedStatus = UDP_MULTI_CONNECTING;
        UdpSocketConnectTimer(sock, multicastAddr, nodeIndex, offset, shmNameFlag);
        return retCode;
    }
    sock->multitConnect[offset].connectedStatus = UDP_MULTI_CONNECTED;
    UdpSocketConnectTimer(sock, multicastAddr, nodeIndex, offset, shmNameFlag); // 首次建链成功仍需创建定时器，在断链时尝试重连
    return HLC_OK;
}

static void UdpSocketConnectTimer(UdpSocket * const sock, const struct sockaddr *multicastAddr,
    uint32_t nodeIndex, uint32_t offset, uint32_t shmNameFlag)
{
    if (UNLIKELY(sock->multitConnect[offset].timerFd != 0)) {
        HLC_LOG_ERROR("Connect timer has exists.(fd = %d)", sock->sock.fd);
        return;
    }
    
    struct sockaddr *addr = (struct sockaddr *)calloc(1, sizeof(struct sockaddr));
    if (addr == NULL) {
        errno = ENOMEM;
        HLC_LOG_ERROR("Failed to allocate sockaddr for connect.(fd=%d, errno=%d %s)",
            sock->sock.fd, errno, strerror(errno));
        return;
    }

    if (memcpy_s(addr, sizeof(struct sockaddr), multicastAddr, sizeof(struct sockaddr)) != EOK) {
        HLC_LOG_ERROR("Memcpy addr fail.(fd=%d, errno=%d %s)", errno, strerror(errno));
        FREE_PTR(addr);
        return;
    }

    UdpConnect *connect = (UdpConnect *)calloc(1, sizeof(UdpConnect));
    if (connect == NULL) {
        errno = ENOMEM;
        HLC_LOG_ERROR("Failed to allocate memory for connect.(fd=%d, errno=%d %s)",
            sock->sock.fd, errno, strerror(errno));
        FREE_PTR(addr);
        return;
    }

    connect->sock = sock;
    connect->multicastAddr = addr;
    connect->nodeIndex = nodeIndex;
    connect->offset = offset;
    connect->shmNameFlag = shmNameFlag & ~(uint32_t)UDP_SHM_MULTICAST; // 后台不需要快速建链

    struct itimerspec time = {
        .it_interval = {.tv_sec = 1, .tv_nsec = 0},
        .it_value = {.tv_sec = 1, .tv_nsec = 0}
    };
    int32_t timerFd = TimerStart(&time, MulticastConnect, (void*)connect, MulticastConnectFree);
    if (timerFd < 0) {
        HLC_LOG_ERROR("Failed to create connect timer.(fd=%d, errno=%d %s).", sock->sock.fd, errno, strerror(errno));
        sock->multitConnect[offset].connectedStatus = UDP_MULTI_NOT_CONNECTED;
        FREE_PTR(connect->multicastAddr);
        FREE_PTR(connect);
        return;
    }
    sock->multitConnect[offset].timerFd = (uint32_t)timerFd;
}

void *MulticastConnect(void *args)
{
    if (UNLIKELY(args == NULL)) {
        HLC_LOG_ERROR("Args is null.");
        return NULL;
    }
    UdpConnect *connect = (UdpConnect *)args;
    UdpSocket *sock = connect->sock;
    struct sockaddr *multicastAddr = connect->multicastAddr;
    uint32_t nodeIndex = connect->nodeIndex;
    uint32_t offset = connect->offset;
    uint32_t shmNameFlag = connect->shmNameFlag;

    if (UNLIKELY(sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING)) {
        HLC_LOG_ERROR("Sock is null or closing, no need to connect, fd=%d.", sock == NULL ? -1 : sock->sock.fd);
        return NULL;
    }

    if (sock->multitConnect[offset].connectedStatus == UDP_MULTI_CONNECTED) { return NULL; }

    char remoteName[SHM_MAX_NAME_LEN];
    char memName[SHM_MAX_NAME_LEN];
    RETURN_CODE ret = ConstructNamesForConnect(connect->multicastAddr,
        &sock->sock.localAddr, remoteName, memName, nodeIndex + 1);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to construct mem names for connection, ret=%d, fd=%d.", ret, sock->sock.fd);
        return NULL;
    }

    UbrTrx *ubrTrx = NULL;
    ret = UdpTrxConnect(sock, remoteName, memName, &ubrTrx, shmNameFlag);
    if (ret != HLC_OK) { return NULL; }

    ret = AddTrx(sock, multicastAddr, ubrTrx, MP_NOT_JOINED);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to add trx to container. rc=%d, fd=%d.", ret, sock->sock.fd);
        UbrTrxClose(ubrTrx);
        return NULL;
    }

    sock->multitConnect[offset].connectedStatus = UDP_MULTI_CONNECTED;
    return NULL;
}

void MulticastConnectFree(void *args)
{
    UdpConnect *connect = (UdpConnect *)args;
    FREE_PTR(connect->multicastAddr);
    FREE_PTR(connect);
}

static RETURN_CODE ConstructNamesForConnect(const struct sockaddr *remoteAddr, const struct sockaddr *localAddr,
    char *remoteName, char *memName, uint32_t node)
{
    char remoteIp[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr(remoteAddr, remoteIp, MAX_IP_PORT_STR_LEN);
    char localIp[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr(localAddr, localIp, MAX_IP_PORT_STR_LEN);

    int ret = sprintf_s(remoteName, SHM_MAX_NAME_LEN, "%s_%u", remoteIp, node);
    if (ret <= 0) {
        HLC_LOG_ERROR("Failed concate remoteName. err=%d", ret);
        return HLC_ERR;
    }

    ret = sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%u_%s", localIp, g_hlcConfig->nodeLocation, remoteName);
    if (ret <= 0) {
        HLC_LOG_ERROR("Failed concate localname. err=%d", ret);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE CheckMulticastSockStatus(const UdpSocket *sock)
{
    if (UNLIKELY(sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_ERROR("Failed to connect. sock is null or sock status is closing, fd=%d, errno=%d.",
            sock == NULL ? -1 : sock->sock.fd, errno);
        return HLC_ERR;
    }
    return HLC_OK;
}

ssize_t MulticastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen)
{
    UNREFERENCE_PARAM(flags);
    UNREFERENCE_PARAM(addrLen);
    if (UNLIKELY(sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_ERROR("Failed to send. sock is null or sock status is closing. fd=%d, errno=%d",
            sock == NULL ? -1 : sock->sock.fd, errno);
        return HLC_ERR;
    }
    int successFlag = 0;
    int successSendSize = 0;
    uint16_t realPort = ntohs(((const struct sockaddr_in *)destAddr)->sin_port);
    uint32_t portIndex = GetPortOffset(realPort);

    const int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr,
        ((const struct sockaddr_in *)destAddr)->sin_addr.s_addr);
    if (ipRangeIndex < 0 || ipRangeIndex >= g_hlcConfig->udpMulticastIpRangeSize) {
        errno = EINVAL;
        HLC_LOG_ERROR("Multicast ip need to be in range of min_remote_multicast_ip '%s' "
            "and max_remote_multicast_ip '%s', fd=%d.",
            g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip, sock->sock.fd);
        return HLC_ERR;
    }
    const size_t rangeIndex = (size_t)g_hlcConfig->udpRemoteIpRangeSize + (size_t)ipRangeIndex;
    uint32_t offset = ((uint32_t)ipRangeIndex * (uint32_t)sock->trxTable.portRangeSize * MAX_NODE_NUM) +
        portIndex * MAX_NODE_NUM;
    for (uint32_t nodeIndex = 0; nodeIndex < MAX_NODE_NUM; nodeIndex++) {
        if (UNLIKELY(CheckMulticastSockStatus(sock) != HLC_OK)) {
            return HLC_ERR;
        }
        if (MulticastUbrConnect(sock, destAddr, nodeIndex, offset + nodeIndex) != HLC_OK) {
            continue;
        }
        UbrTrx *trx = sock->trxTable.components[portIndex][rangeIndex].trxlist[nodeIndex];
        int sendSize = UbrTrxSend(trx, buf, (uint32_t)size);
        if (sendSize == HLC_RETRY) {
            errno = EAGAIN;
            HLC_LOG_ERROR_LIMIT("Failed to send message. Dataq is probably full. ret=%d, errno=%d, fd=%d.",
                sendSize, errno, sock->sock.fd);
            return HLC_ERR;
        }

        if (sendSize < 0) {
            HLC_LOG_ERROR("Failed to send. fd=%d, ret=%d.", sock->sock.fd, sendSize);
            continue;
        }
        successFlag = 1;
        successSendSize = sendSize;
    }
    return successFlag == 0 ? (ssize_t) size : successSendSize;
}

ssize_t MulticastSendmsg(UdpSocket *sock, const struct sockaddr *destAddr,
    const struct iovec *iov, int iovcnt)
{
    int successFlag = 0;
    ssize_t  successSendSize = 0;
    uint16_t realPort = ntohs(((const struct sockaddr_in *)destAddr)->sin_port);
    uint32_t portIndex = GetPortOffset(realPort);

    int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr,
        ((const struct sockaddr_in *)destAddr)->sin_addr.s_addr);
    if (ipRangeIndex < 0 || ipRangeIndex >= g_hlcConfig->udpMulticastIpRangeSize) {
        errno = EINVAL;
        HLC_LOG_ERROR("Multicast ip need to be in range of min_remote_multicast_ip '%s' "
            "and max_remote_multicast_ip '%s', fd=%d.",
            g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip, sock->sock.fd);
        return HLC_ERR;
    }
    const size_t rangeIndex = (size_t)g_hlcConfig->udpRemoteIpRangeSize + (size_t)ipRangeIndex;
    uint32_t offset = ((uint32_t)ipRangeIndex * (uint32_t)sock->trxTable.portRangeSize * MAX_NODE_NUM) +
        portIndex * MAX_NODE_NUM;
    for (uint32_t nodeIndex = 0; nodeIndex < MAX_NODE_NUM; nodeIndex++) {
        if (UNLIKELY(CheckMulticastSockStatus(sock) != HLC_OK)) {
            return HLC_ERR;
        }
        if (MulticastUbrConnect(sock, destAddr, nodeIndex, offset + nodeIndex) != HLC_OK) {
            continue;
        }
        if (sock->trxTable.components[portIndex][rangeIndex].trxlist == NULL) {
            size_t sendSize = 0;
            for (int i = 0; i < iovcnt; i++) {
                sendSize += iov[i].iov_len;
            }
            HLC_LOG_ERROR("Dropped the package. fd=%d.", sock->sock.fd);
            return (ssize_t) sendSize;
        }
        UbrTrx *trx = sock->trxTable.components[portIndex][rangeIndex].trxlist[nodeIndex];
        ssize_t sendSize = UbrTrxSendmsg(trx, iov, iovcnt);
        if (sendSize < 0) {
            HLC_LOG_ERROR("Failed to send. ubrId=%lu ret=%ld, fd=%d.", trx->ubrId, sendSize, sock->sock.fd);
            continue;
        }
        successFlag = 1;
        successSendSize = sendSize;
    }
    return successFlag == 0 ? -1 : successSendSize;
}

static RETURN_CODE UdpMultiListenerCreate(UdpSocket * const sock, struct sockaddr_in *addrIn, int64_t ipRangeIndex)
{
    sock->multicastListener[ipRangeIndex].reuseIndex = 0;
    char multiIpStr[MAX_IP_PORT_STR_LEN];
    char listenerName[SHM_MAX_NAME_LEN];
    SockAddr2IpHexStr((struct sockaddr *)addrIn, multiIpStr, MAX_IP_PORT_STR_LEN);
    int ret = sprintf_s(listenerName, SHM_MAX_NAME_LEN, "%s_%u", multiIpStr, g_hlcConfig->nodeLocation);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to construct multicast listener name, fd=%d.", sock->sock.fd);
        return HLC_ERR;
    }

    UbrListener *listener = NULL;
    if (IsPortReuse(sock, addrIn, 1)) {
        for (uint32_t idx = 1; idx <= g_hlcConfig->reuseTimes; idx++) {
            ret = sprintf_s(listenerName, SHM_MAX_NAME_LEN, "%s_%u_%u", multiIpStr, g_hlcConfig->nodeLocation, idx);
            if (ret < 0) {
                HLC_LOG_ERROR("Failed to construct multicast listener name, fd=%d, idx=%u.", sock->sock.fd, idx);
                return HLC_ERR;
            }
            listener = UbrListenerCreate(listenerName, (uint32_t)sock->sock.fd);
            if (listener == NULL) { continue; }
            sock->multicastListener[ipRangeIndex].reuseIndex = idx;
            break;
        }
    } else {
        listener = UbrListenerCreate(listenerName, (uint32_t)sock->sock.fd);
    }

    if (listener == NULL) {
        HLC_LOG_ERROR("Failed to create multicast listener, fd=%d.", sock->sock.fd);
        return HLC_ERR;
    }

    sock->multicastListener[ipRangeIndex].listener = listener;
    return HLC_OK;
}

static RETURN_CODE CheckMulticastMreq(const struct ip_mreq *mreq)
{
    if (UNLIKELY(mreq == NULL || !IsValidUdpRemoteMulticastSAddr(mreq->imr_multiaddr.s_addr))) {
        return HLC_ERR;
    }
    return HLC_OK;
}

// 依次启动组播accept与notify定时器, 失败时回滚已创建的定时器与listener
RETURN_CODE StartMulticastTimers(UdpSocket *sock, uint32_t ipRangeIndex, struct sockaddr_in *addrIn)
{
    if (StartMulticastAcceptTimer(sock, ipRangeIndex) != HLC_OK) {
        UbrListenerDestroy(sock->multicastListener[ipRangeIndex].listener);
        sock->multicastListener[ipRangeIndex].listener = NULL;
        return HLC_ERR;
    }

    if (StartMulticastNotifyTimer(sock, ipRangeIndex, addrIn) != HLC_OK) {
        DeleteTimerSafe(sock->multicastListener[ipRangeIndex].timerFd);
        UbrListenerDestroy(sock->multicastListener[ipRangeIndex].listener);
        sock->multicastListener[ipRangeIndex].listener = NULL;
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE BuildMulticastAddrIn(const struct ip_mreq *mreq, const UdpSocket *sock, const char *action,
    struct sockaddr_in **addrIn, int64_t *ipRangeIndex)
{
    *addrIn = (struct sockaddr_in *)calloc(1, sizeof(struct sockaddr_in));
    if (*addrIn == NULL) {
        HLC_LOG_ERROR("Failed to allocate memory for sockaddr_in, fd=%d.", sock->sock.fd);
        return HLC_ERR;
    }
    (*addrIn)->sin_family = AF_INET;
    (*addrIn)->sin_addr.s_addr = mreq->imr_multiaddr.s_addr;
    struct sockaddr_in localAddr;
    if (UNLIKELY(memcpy_s(&localAddr, sizeof(localAddr), &sock->sock.localAddr, sizeof(localAddr)) != EOK)) {
        FREE_PTR(*addrIn);
        return HLC_ERR;
    }
    (*addrIn)->sin_port = localAddr.sin_port;
    *ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, (*addrIn)->sin_addr.s_addr);
    if (UNLIKELY(*ipRangeIndex < 0 || *ipRangeIndex >= g_hlcConfig->udpMulticastIpRangeSize)) {
        HLC_LOG_ERROR("Multicast ip index %ld out of range [0, %ld), reject %s. addr=0x%X.", *ipRangeIndex,
            (long)g_hlcConfig->udpMulticastIpRangeSize, action, (*addrIn)->sin_addr.s_addr);
        FREE_PTR(*addrIn);
        return HLC_ERR;
    }
    return HLC_OK;
}

static void ClearMulticastJoinedStatus(const UdpSocket *sock, int64_t ipRangeIndex, uint32_t portIndex)
{
    uint64_t joinedOffset = ((uint64_t)(size_t)ipRangeIndex * sock->trxTable.portRangeSize + (uint64_t)portIndex) *
        MAX_NODE_NUM + g_hlcConfig->nodeLocation - 1;
    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        HLC_LOG_ERROR("Multicast status table is not initialized.");
    } else if (UNLIKELY(joinedOffset >= MULTICAST_STATUS_CAP)) {
        HLC_LOG_ERROR("Clear joined status offset out of range. offset:%llu, cap:%u.",
            (unsigned long long)joinedOffset, MULTICAST_STATUS_CAP);
    } else {
        MulticastStatus *status = g_statusTable->statusTableAddr;
        __atomic_store_n(&status->joinedStatus[joinedOffset], 0, __ATOMIC_RELAXED);
    }
}

static void CloseMulticastTrxlist(UdpTrxComponent *component)
{
    if (component == NULL || component->trxlist == NULL) {
        return;
    }

    for (uint8_t trxIndex = 0; trxIndex < MAX_NODE_NUM; trxIndex++) {
        if (component->trxlist[trxIndex] == NULL) {
            continue;
        }
        UbrTrxClose(component->trxlist[trxIndex]);
        component->trxlist[trxIndex] = NULL;
    }
}

RETURN_CODE JoinMulticastGroup(UdpSocket * const sock, const struct ip_mreq * mreq)
{
    if (UNLIKELY(CheckMulticastMreq(mreq) != HLC_OK)) {
        return HLC_ERR;
    }
    
    if (UNLIKELY(sock->multicastListener == NULL)) {
        sock->multicastListener =
            (MultiListener *)calloc((uint32_t)g_hlcConfig->udpMulticastIpRangeSize, sizeof(MultiListener));
        if (sock->multicastListener == NULL) {
            HLC_LOG_ERROR("Allocate udp socket multicastListener failed. fd=%d", sock->sock.fd);
            return HLC_ERR;
        }
    }

    struct sockaddr_in *addrIn = NULL;
    int64_t ipRangeIndex = 0;
    if (UNLIKELY(BuildMulticastAddrIn(mreq, sock, "join", &addrIn, &ipRangeIndex) != HLC_OK)) {
        return HLC_ERR;
    }
    if (UNLIKELY(sock->sock.status < SOCKET_STATUS_BIND)) {
        HLC_LOG_ERROR("Sock fd %d is not bind", sock->sock.fd);
        FREE_PTR(addrIn);
        return HLC_ERR;
    }
    if (UNLIKELY(sock->multicastListener[ipRangeIndex].listener != NULL)) {
        HLC_LOG_WARN("Already joined a multicast group. fd=%d", sock->sock.fd);
        FREE_PTR(addrIn);
        return HLC_OK;
    }

    if (UdpMultiListenerCreate(sock, addrIn, ipRangeIndex) != HLC_OK) {
        FREE_PTR(addrIn);
        return HLC_ERR;
    }

    if (UNLIKELY(StartMulticastTimers(sock, (uint32_t)ipRangeIndex, addrIn) != HLC_OK)) {
        FREE_PTR(addrIn);
        return HLC_ERR;
    }

    HLC_LOG_INFO("JoinMulticastGroup success, fd=%d, shmName=%s",
                 sock->sock.fd, sock->multicastListener[ipRangeIndex].listener->listenerShm.name);
    return HLC_OK;
}

RETURN_CODE LeaveMulticastGroup(UdpSocket * const sock, const struct ip_mreq * mreq)
{
    if (UNLIKELY(CheckMulticastMreq(mreq) != HLC_OK)) {
        return HLC_ERR;
    }

    struct sockaddr_in *addrIn = NULL;
    int64_t ipRangeIndex = 0;
    if (UNLIKELY(BuildMulticastAddrIn(mreq, sock, "leave", &addrIn, &ipRangeIndex) != HLC_OK)) {
        return HLC_ERR;
    }
    addrIn->sin_family = AF_INET;
    addrIn->sin_addr.s_addr = mreq->imr_multiaddr.s_addr;
    addrIn->sin_port = ((struct sockaddr_in *)&sock->sock.localAddr)->sin_port;
    uint16_t realPort = ntohs(addrIn->sin_port);
    uint32_t portIndex = GetPortOffset(realPort);
    char multicastIpStr[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr((struct sockaddr *)addrIn, multicastIpStr, MAX_IP_PORT_STR_LEN);
    FREE_PTR(addrIn);
    if (UNLIKELY(sock->multicastListener == NULL || sock->multicastListener[ipRangeIndex].listener == NULL)) {
        HLC_LOG_ERROR("Not joined the multicast group. ip = %s, fd=%d.", multicastIpStr, sock->sock.fd);
        errno = ENOENT;
        return HLC_ERR;
    }

    RETURN_CODE ret = UdpMultiListenerDestroy(&sock->multicastListener[ipRangeIndex]);
    if (ret != HLC_OK) {
        return ret;
    }

    // 清理状态表中本节点在 joinedStatus 中的置位，避免 leave 后残留“假 join”导致收/发路径行为错乱
    ClearMulticastJoinedStatus(sock, ipRangeIndex, portIndex);
    CloseMulticastTrxlist(&sock->trxTable.components[portIndex][ipRangeIndex]);

    return HLC_OK;
}

static void *MulticastAcceptNewConnection(void *args)
{
    MultitAccept *accept = (MultitAccept *)args;
    UdpSocket *udpSock = accept->sock;
    uint32_t ipIndex = accept->ipIndex;
    if (udpSock->multicastListener == NULL) {
        HLC_LOG_ERROR("Multicast listener is NULL, fd=%d", udpSock->sock.fd);
        return NULL;
    }
    RETURN_CODE ret = TryAccept(udpSock->multicastListener[ipIndex].listener, udpSock, ACCEPT_RETRY, MP_JOINED);
    if (ret == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to accept a connection after %d tries.", ACCEPT_RETRY);
    } else if (ret == HLC_ERR) {
        HLC_LOG_ERROR("Internal error when accept a new connection, fd=%d.", udpSock->sock.fd);
        return NULL;
    }

    return NULL;
}

static RETURN_CODE StartMulticastAcceptTimer(UdpSocket *sock, uint32_t ipIndex)
{
    struct itimerspec time = {
        .it_interval = {.tv_sec = 0, .tv_nsec = ACCEPT_INTERVAL_NS},
        .it_value = {.tv_sec = 0, .tv_nsec = ACCEPT_INTERVAL_NS}
    };

    MultitAccept *accept = (MultitAccept *)calloc(1, sizeof(MultitAccept));
    if (accept == NULL) {
        errno = ENOMEM;
        HLC_LOG_ERROR("Failed to allocate memory for accept.(fd=%d, errno=%d %s)",
            sock->sock.fd, errno, strerror(errno));
        return HLC_ERR;
    }

    accept->sock = sock;
    accept->ipIndex = ipIndex;
    int32_t timerFd = TimerStart(&time, MulticastAcceptNewConnection, (void *)accept, ParamFreeProc);
    if (timerFd < 0) {
        HLC_LOG_ERROR("Failed to start accept timer. errno=%d, fd=%d.", errno, sock->sock.fd);
        FREE_PTR(accept);
        return HLC_ERR;
    }
    sock->multicastListener[ipIndex].timerFd = (uint32_t)timerFd;
    return HLC_OK;
}

static RETURN_CODE StartMulticastNotifyTimer(UdpSocket *sock, uint32_t ipIndex, struct sockaddr_in *addrIn)
{
    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        /* fork 后本端状态表 remap 失败/未建立：无法写 joined 标记，按失败返回，避免解引用悬挂地址 */
        HLC_LOG_WARN("Start multicast notify timer skipped, multicast status table not ready.");
        return HLC_ERR;
    }
    struct itimerspec time = {.it_interval = {.tv_sec = 0, .tv_nsec = MULTICAST_NOTIFY_FREQ},
                              .it_value = {.tv_sec = 0, .tv_nsec = MULTICAST_NOTIFY_FREQ}};

    uint16_t realPort = ntohs(((const struct sockaddr_in *)&sock->sock.localAddr)->sin_port);
    uint32_t portIndex = GetPortOffset(realPort);
    uint32_t offset = ((uint32_t)ipIndex * (uint32_t)sock->trxTable.portRangeSize * MAX_NODE_NUM) +
        portIndex * MAX_NODE_NUM + g_hlcConfig->nodeLocation - 1;
    // nodeLocation 为 0 时上式会下溢为 UINT32_MAX，越界写共享内存，必须先校验再写
    if (UNLIKELY((size_t)offset >= GetMulticastStatusCount())) {
        HLC_LOG_ERROR("Joined status offset out of range. offset=%u, count=%zu, fd=%d.",
            offset, GetMulticastStatusCount(), sock->sock.fd);
        return HLC_ERR;
    }
    // 定时器创建成功后才提交 joinedStatus 置位，失败不残留“假 join”
    MulticastStatus *status = g_statusTable->statusTableAddr;
    __atomic_store_n(&status->joinedStatus[offset], 1, __ATOMIC_RELAXED);

    int32_t notifierFd = TimerStart(&time, MulticastNotifyProc, addrIn, ParamFreeProc);
    if (notifierFd < 0) {
        HLC_LOG_ERROR("Failed to create notifier timer. ret=%d, errno=%d, fd=%d.", notifierFd, errno, sock->sock.fd);
        return HLC_ERR;
    }

    sock->multicastListener[ipIndex].notifierFd = (uint32_t)notifierFd;
    return HLC_OK;
}

void *MulticastNotifyProc(void *args)
{
    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        /* fork 后本端状态表未建立/未就绪（如 non-keep 子进程继承的悬挂表已被 UdpResetMulticastInheritedState
         * 清理、待 CreateMulticastStatusTable 重建）：无法完成跨节点通知，跳过本轮，避免经
         * MulticastNotifyNode 解引用悬挂的远程状态表 。 */
        return NULL;
    }
    struct sockaddr_in *targetAddr = args;
    uint32_t portIndex = GetPortOffset(ntohs(targetAddr->sin_port));
    for (uint32_t nodeLocation = 1; nodeLocation <= MAX_NODE_NUM; nodeLocation++) {
        if (nodeLocation == g_hlcConfig->nodeLocation || g_multicastShms[nodeLocation - 1].addr == NULL) {
            continue;
        }
        int64_t rangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, targetAddr->sin_addr.s_addr);
        RETURN_CODE retCode = MulticastNotifyNode(nodeLocation, (uint32_t)rangeIndex, portIndex);
        if (retCode != HLC_OK && retCode != HLC_RETRY) {
            HLC_LOG_ERROR("Failed to notify node: %d due to internal error.", nodeLocation);
            continue;
        }
    }
    return NULL;
}

static RETURN_CODE MulticastNotifyNode(uint32_t nodeLocation, uint32_t mulRangeIndex, uint32_t portIndex)
{
    if (UNLIKELY(nodeLocation < 1 || nodeLocation > MAX_NODE_NUM) || g_multicastShms[nodeLocation - 1].addr == NULL) {
        return HLC_ERR;
    }

    MulticastStatus *mem = (MulticastStatus *)g_multicastShms[nodeLocation - 1].addr;
    uint64_t offset = ((uint64_t)mulRangeIndex * g_hlcConfig->udpTotalPorts * MAX_NODE_NUM) +
        (uint64_t)portIndex * MAX_NODE_NUM + g_hlcConfig->nodeLocation - 1;
    /* 与 StartMulticastNotifyTimer 同理：nodeLocation 越界或参数异常会让 offset 落到表外，
     * 这里写的是远端节点的状态表，越界会破坏他人共享内存，必须先校验再写。 */
    if (UNLIKELY(offset >= (uint64_t)GetMulticastStatusCount())) {
        HLC_LOG_ERROR("Notify node joined status offset out of range. offset=%llu, count=%zu, node=%u.",
            (unsigned long long)offset, GetMulticastStatusCount(), nodeLocation);
        return HLC_ERR;
    }
    mem->joinedStatus[offset] = 1;

    return HLC_OK;
}

STATIC INLINE RETURN_CODE CheckJoinedStatus(const UdpSocket *sock, uint32_t nodeIndex, uint32_t offset)
{
    UNREFERENCE_PARAM(sock);
    UNREFERENCE_PARAM(nodeIndex);
    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        /* fork 后本端状态表 remap 失败/未建立：无法判定 joined，按未加入处理，避免解引用悬挂地址 */
        return MPA_UDP_STATUS_NOT_JOINED;
    }
    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        HLC_LOG_ERROR("Multicast status table is not initialized.");
        return HLC_ERR;
    }
    if (UNLIKELY(offset >= MULTICAST_STATUS_CAP)) {
        HLC_LOG_ERROR("Check joined status offset out of range. offset:%u, cap:%u.", offset, MULTICAST_STATUS_CAP);
        return HLC_ERR;
    }
    MulticastStatus *status = g_statusTable->statusTableAddr;
    if (sock->multicastLoop == 0 && nodeIndex == (g_hlcConfig->nodeLocation - 1)) {
        return MPA_UDP_STATUS_NOT_JOINED;
    }
    return status->joinedStatus[offset] == 0 ? MPA_UDP_STATUS_NOT_JOINED : HLC_OK;
}
static void *MulticastMapProc(void *args)
{
    UNREFERENCE_PARAM(args);
    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        /* fork 后本端状态表 remap 失败/未建立：暂不广播，等状态表重建/重映射后再继续 */
        return NULL;
    }
    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        HLC_LOG_ERROR("Multicast status table is not initialized.");
        return NULL;
    }
    MulticastStatus *status = (MulticastStatus *)g_statusTable->statusTableAddr;
    uint32_t curNodeStatus = __atomic_load_n(&status->nodeStatus, __ATOMIC_ACQUIRE);
    if (g_nodeStatus == curNodeStatus) { // 启用HLC_UDP的节点未发生变化
        return NULL;
    }

    g_nodeStatus = curNodeStatus;
    for (uint32_t nodeLocation = 1; nodeLocation <= MAX_NODE_NUM; nodeLocation++) { // 对集群内所有节点进行一次广播
        if (nodeLocation == g_hlcConfig->nodeLocation) {
            continue;
        }
        if (g_multicastShms[nodeLocation - 1].addr == NULL) {
            SHM shm = {NULL, GetMulticastStatusTableShmSize(), 0, "", 0};
            int ret = sprintf_s(shm.name, SHM_MAX_NAME_LEN, "%s_%s_%u", SHM_NAME_PREFIX,
                MULTICAST_STATUS_TABLE_NAME, nodeLocation);
            if (ret < 0) {
                HLC_LOG_ERROR("Failed to construct the remote status table's shm name. ret = %d", ret);
                continue;
            }
            RETURN_CODE retCode = ShmRemoteMalloc(&shm);
            if (retCode != HLC_OK) {
                HLC_LOG_WARN_LIMIT("Failed to map remote status table for node %u. ret=%d", nodeLocation, retCode);
                continue;
            }
            g_multicastShms[nodeLocation - 1] = shm;
        }

        // 原子 RMW 提交本节点启用位，避免与其它通知/映射回调并发时读到半更新状态
        MulticastStatus *mem = (MulticastStatus *)g_multicastShms[nodeLocation - 1].addr;
        (void)__atomic_fetch_or(&mem->nodeStatus, (1U << (g_hlcConfig->nodeLocation - 1)), __ATOMIC_RELAXED);
    }
    return NULL;
}

RETURN_CODE StartMulticastMapTimer(void)
{
    LOCK_GUARD(g_mapLock);
    if (g_mapTimerFd > 0) { return HLC_OK; }
    
    struct itimerspec mapTime = {
        .it_interval = {.tv_sec = 0, .tv_nsec = MULTICAST_MAP_FREQ},
        .it_value = {.tv_sec = 0, .tv_nsec = MULTICAST_MAP_FREQ}
    };
    int32_t mapTimerFd = TimerStart(&mapTime, MulticastMapProc, NULL, NULL);
    if (mapTimerFd < 0) { return HLC_ERR; }
    g_mapTimerFd = mapTimerFd;
    return HLC_OK;
}

/* fork 后 timer 模块在子进程中懒重建，旧 g_mapTimerFd 指向的 timer fd 已被回收，
   需要清零以便后续 StartMulticastMapTimer 重新创建组播 map 定时器。
   注意：不能在此函数内加 g_mapLock，否则当懒重建由 StartMulticastMapTimer 路径
   （其已持有 g_mapLock）触发时会递归死锁。 */
void ResetMulticastMapTimerState(void)
{
    g_mapTimerFd = -1;
}

void UdpMcastResetLockAfterFork(void)
{
    (void)pthread_mutex_init(&g_mapLock, NULL);
}

void ParamFreeProc(void *args)
{
    FREE_PTR(args);
}

// UBS模式下在拼接表名前先确保UBS已就绪，nodeLocation会被ubsmem_local_nid_query覆盖为正确的本地nid
static RETURN_CODE EnsureUbsReadyBeforeStatusTable(void)
{
    if (g_hlcConfig->shmType != (uint32_t)SHM_TYPE_UBS) {
        return HLC_OK;
    }
    if (UbsShmReadyGuard() != true) {
        HLC_LOG_ERROR("Failed to ensure ubs shm ready before creating multicast status table.");
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE InitMulticastStatusTableShm(SHM *shm)
{
    if (EnsureUbsReadyBeforeStatusTable() != HLC_OK) {
        return HLC_ERR;
    }
    shm->len = GetMulticastStatusTableShmSize();
    if (shm->len == 0) {
        return HLC_ERR;
    }
    int ret = sprintf_s(shm->name, SHM_MAX_NAME_LEN, "%s_%s_%u",
        SHM_NAME_PREFIX, MULTICAST_STATUS_TABLE_NAME, g_hlcConfig->nodeLocation);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to construct status table's shm name. ret=%d", ret);
        return HLC_ERR;
    }

    RETURN_CODE retCode = ShmLocalCalloc(shm);
    if (retCode == SHM_ERR_EXIST) {
        HLC_LOG_WARN_LIMIT("The memory status table is already exists.");
        retCode = ShmLocalMmap(shm, PROT_READ | PROT_WRITE);
        if (retCode != HLC_OK) {
            HLC_LOG_ERROR("Failed to mmap local shm. ret=%d", retCode);
        }
        return retCode;
    }
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to calloc local shm. ret=%d", retCode);
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE CreateMulticastStatusTable(void)
{
    int lockFd = -1;
    if (UNLIKELY(AcquireFileLock(UDP_SOCKET_LOCK_NAME, &lockFd, LOCK_FILE_MODE) != HLC_OK)) {
        HLC_LOG_ERROR("Create multicast status table acquire file lock failed");
        return HLC_ERR;
    }
    if (g_statusTable != NULL) {
        HLC_LOG_INFO("The multicast status table should only be inited once.");
        ReleaseFileLock(lockFd);
        return HLC_OK;
    }

    g_statusTable = (MulticastStatusTable *)calloc(1, sizeof(MulticastStatusTable));
    if (g_statusTable == NULL) {
        HLC_LOG_ERROR("Failed to alloc status table's local mem. errno=%d", errno);
        ReleaseFileLock(lockFd);
        return HLC_ERR;
    }

    SHM shm = {NULL, 0, 0, "", 0};
    RETURN_CODE retCode = InitMulticastStatusTableShm(&shm);
    if (retCode != HLC_OK) {
        FREE_PTR(g_statusTable);
        ReleaseFileLock(lockFd);
        return retCode;
    }
    g_statusTable->statusTableAddr = (MulticastStatus *)shm.addr;
    g_statusTable->len = shm.len;
    ReleaseFileLock(lockFd);
    return HLC_OK;
}

void DestroyMulticastStatusTable(void)
{
    DestroyReusePorts();
    DeleteTimerSafe((uint32_t)g_mapTimerFd);

    for (int i = 0; i < MAX_NODE_NUM; i++) {
        if (g_multicastShms[i].addr != NULL) {
            RETURN_CODE retCode = ShmLocalFree(g_multicastShms + i);
            if (retCode != HLC_OK) {
                HLC_LOG_ERROR("Failed to free g_multicastShms shm at index %d. ret=%d", i, retCode);
            }
        }
    }
    
    if (g_statusTable == NULL) {
        HLC_LOG_WARN("The multicast status table is not inited yet");
        return;
    }

    SHM shm = {(uint8_t *)g_statusTable->statusTableAddr, g_statusTable->len, 0, "", 0};
    FREE_PTR(g_statusTable);

    int ret = sprintf_s(shm.name, SHM_MAX_NAME_LEN, "%s_%s_%u",
        SHM_NAME_PREFIX, MULTICAST_STATUS_TABLE_NAME, g_hlcConfig->nodeLocation);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to construct status table's shm name. ret = %d", ret);
        return;
    }

    RETURN_CODE retCode = ShmLocalFree(&shm);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to free local shm. ret=%d", retCode);
    }
}

/* 将shm追加到动态数组末尾（按name去重，name/len/addr均非空才加入），数组按需扩容无上限。 */
static void UdpAppendUniqueInheritedShm(SHM **shms, uint32_t *shmNum, uint32_t *cap, const SHM *shm)
{
    if (shm == NULL || shm->name[0] == '\0' || shm->len == 0 || shm->addr == NULL) {
        return;
    }
    for (uint32_t i = 0; i < *shmNum; i++) {
        if (strncmp((*shms)[i].name, shm->name, SHM_MAX_NAME_LEN) == 0) {
            return;
        }
    }
    if (*shmNum >= *cap) {
        uint32_t newCap = (*cap == 0) ? 8 : (*cap * 2);
        SHM *tmp = (SHM *)calloc(newCap, sizeof(SHM));
        if (tmp == NULL) {
            HLC_LOG_ERROR("Collect inherited multicast shm alloc failed, cap=%u.", *cap);
            return;
        }
        if (*shms != NULL && *shmNum != 0 &&
            memcpy_s(tmp, newCap * sizeof(SHM), *shms, *shmNum * sizeof(SHM)) != EOK) {
            HLC_LOG_ERROR("Collect inherited multicast shm copy failed, num=%u.", *shmNum);
            free(tmp);
            return;
        }
        FREE_PTR(*shms);
        *shms = tmp;
        *cap = newCap;
    }
    (*shms)[*shmNum] = *shm;
    ++(*shmNum);
}

uint32_t UdpCollectMulticastInheritedShm(SHM **shms)
{
    if (shms == NULL) {
        return 0;
    }
    *shms = NULL;
    uint32_t shmNum = 0;
    uint32_t cap = 0;
    for (uint32_t i = 0; i < MAX_NODE_NUM; i++) {
        if (g_multicastShms[i].addr != NULL) {
            UdpAppendUniqueInheritedShm(shms, &shmNum, &cap, &g_multicastShms[i]);
        }
    }
    if (g_statusTable != NULL && g_statusTable->statusTableAddr != NULL) {
        SHM localShm = {NULL, g_statusTable->len, 0, "", 0};
        int ret = sprintf_s(localShm.name, SHM_MAX_NAME_LEN, "%s_%s_%u",
            SHM_NAME_PREFIX, MULTICAST_STATUS_TABLE_NAME, g_hlcConfig->nodeLocation);
        if (ret < 0) {
            HLC_LOG_ERROR("Failed to construct multicast status table's shm name. ret=%d", ret);
            return shmNum;
        }
        localShm.addr = (uint8_t *)g_statusTable->statusTableAddr;
        UdpAppendUniqueInheritedShm(shms, &shmNum, &cap, &localShm);
    }
    return shmNum;
}

/* 子进程 keep-mode 重映射继承的组播状态 shm 后，把实际重映射地址写回组播缓存：远程节点状态表
 * （g_multicastShms[]，名 HLC_MULTICAST_STATUS_TABLE_<node>）与本端状态表（g_statusTable）。
 * fork_child 已把这些映射卸载，缓存若继续持有 fork 前的旧地址，组播 timer（MulticastMapProc/
 * MulticastNotifyProc）与发送路径（CheckJoinedStatus/StartMulticastNotifyTimer）解引用即为悬挂地址
 * （SDK 重映射返回地址可能变化，见 docs/fork-support-design.md §4.6.5）。best-effort：无法识别的条目仅
 * 告警跳过；重映射失败（UbsRemapInheritedShm 已置 addr=NULL）的条目同步置空缓存，由后续 MulticastMapProc
 * 防御性重建。子进程为单线程副本，不加锁。 */
void UdpReinitMulticastInheritedShm(const SHM *shms, uint32_t shmNum)
{
    if (shms == NULL || shmNum == 0) {
        return;
    }
    for (uint32_t i = 0; i < shmNum; i++) {
        const SHM *shm = &shms[i];
        if (shm->name[0] == '\0' || strstr(shm->name, MULTICAST_STATUS_TABLE_NAME) == NULL) {
            continue;
        }
        const char *nodeStr = strrchr(shm->name, '_');
        if (nodeStr == NULL) {
            continue;
        }
        char *nodeEnd = NULL;
        long nodeVal = strtol(nodeStr + 1, &nodeEnd, 10);
        if (nodeEnd == nodeStr + 1 || *nodeEnd != '\0' || nodeVal < 1 || nodeVal > MAX_NODE_NUM) {
            HLC_LOG_WARN("Udp reinit invalid multicast status table node, name=\"%s\".", shm->name);
            continue;
        }
        uint32_t node = (uint32_t)nodeVal;
        if (node == g_hlcConfig->nodeLocation) {
            if (g_statusTable == NULL) {
                HLC_LOG_WARN("Udp reinit multicast status table skipped, g_statusTable==NULL, name=\"%s\".",
                    shm->name);
                continue;
            }
            HLC_LOG_INFO("Udp reinit multicast status table: address changed, write back (len=%zu).",
                shm->len);
            g_statusTable->statusTableAddr = (MulticastStatus *)shm->addr;
            g_statusTable->len = shm->len;
            continue;
        }
        HLC_LOG_INFO("Udp reinit multicast remote table node=%u: address changed, write back (len=%zu).",
            node, shm->len);
        g_multicastShms[node - 1] = *shm;
    }
}

RETURN_CODE GetNodeFromMemName(const char *name, uint32_t *connectNode, uint32_t *acceptNode)
{
    if (name == NULL || connectNode == NULL || acceptNode == NULL) {
        HLC_LOG_ERROR("Invalid param.");
        return HLC_ERR;
    }

    int retNum = 0;
    errno = 0;
    retNum = sscanf_s(name, "%*[^_]_%*[^_]_%u", connectNode);
    if (retNum != 1) {
        HLC_LOG_ERROR("Failed to extract node num. errno=%d.", errno);
        return HLC_ERR;
    }
    errno = 0;
    retNum = sscanf_s(name, "%*[^_]_%*[^_]_%*[^_]_%*[^_]_%u", acceptNode);
    if (retNum != 1) {
        HLC_LOG_ERROR("Failed to extract node num. errno=%d.", errno);
        return HLC_ERR;
    }

    if (*connectNode < 1 || *acceptNode < 1 || *connectNode > MAX_NODE_NUM || *acceptNode > MAX_NODE_NUM) {
        HLC_LOG_ERROR("Invalid node num. connectNode=%u, acceptNode=%u.", *connectNode, *acceptNode);
        return HLC_ERR;
    }
    
    (*connectNode)--;
    (*acceptNode)--;
    return HLC_OK;
}

RETURN_CODE GetMulticastIpFromMemName(const char *name, struct sockaddr *addr)
{
    char hexIpStr[MAX_HEX_IP_STR_LEN] = {0};
    RETURN_CODE ret = HLC_ERR;
    if ((ret = sscanf_s(name, "%*[^_]_%*[^_]_%*[^_]_%13[^_]", hexIpStr, sizeof(hexIpStr))) != 1) {
        HLC_LOG_ERROR("Failed to extract hex ipstr. name=%s, ret=%d.", name, ret);
        return HLC_ERR;
    }
    ret = IpHexStr2SockAddr(hexIpStr, addr);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to convert hex str to sockaddr. str:%s, ret=%d.", hexIpStr, ret);
        return HLC_ERR;
    }
    return HLC_OK;
}
