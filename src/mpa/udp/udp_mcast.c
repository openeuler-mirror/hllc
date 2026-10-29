/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 组播
* Created: 2025/08/16
*/
#include <stdint.h>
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

size_t GetMulticastStatusTableShmSize(void)
{
    size_t requiredMemory = (g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1) * MAX_NODE_NUM *
        (size_t)g_hlcConfig->udpMulticastIpRangeSize * (sizeof(MulticastStatus));
    size_t requiredBlock = (requiredMemory + SHM_ALLOC_UNIT_SIZE - 1) / SHM_ALLOC_UNIT_SIZE;
    return requiredBlock * SHM_ALLOC_UNIT_SIZE;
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
    // 上层确保sock, addr非空
    uint16_t realPort = ntohs(addr->sin_port);
    uint32_t portIndex = realPort - g_hlcConfig->hlcMinPort;
    uint32_t ipRangeIndex = (uint32_t)IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, addr->sin_addr.s_addr);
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
    size_t size = (size_t)g_hlcConfig->udpMulticastIpRangeSize *
        (size_t)(g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1) * MAX_NODE_NUM;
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
    size_t size = (size_t)g_hlcConfig->udpMulticastIpRangeSize *
        (size_t)(g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1) * MAX_NODE_NUM;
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
            component->trxlist[remoteNodeLocation - 1 + 4] = trx;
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
        HLC_LOG_ERROR("Failed to construct mem names for connection, ret=%d.", retCode);
        return HLC_ERR;
    }

    uint32_t shmNameFlag = UDP_SHM_MULTICAST;
    shmNameFlag |= (nodeIndex == (g_hlcConfig->nodeLocation - 1)) ? UDP_SHM_LOCAL_CONNECT : 0;
    shmNameFlag |= IsPortReuse(sock, (const struct sockaddr_in*)&sock->sock.localAddr, 1) ? UDP_SHM_LOCAL_REUSE : 0;
    shmNameFlag |= IsPortReuse(sock, (const struct sockaddr_in*)multicastAddr, 0) ? UDP_SHM_REMOTE_REUSE : 0;

    UbrTrx *ubrTrx = NULL;
    retCode = UdpTrxConnect(sock, remoteName, memName, &ubrTrx, shmNameFlag);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to connect with node %d, retcode=%d", nodeIndex + 1, retCode);
        if (retCode == HLC_ERR_TIMEOUT) { // 超时返回时，为不影响其他正常节点通信，在后台持续尝试建链
            sock->multitConnect[offset].connectedStatus = UDP_MULTI_CONNECTING;
            UdpSocketConnectTimer(sock, multicastAddr, nodeIndex, offset, shmNameFlag);
        }
        return retCode;
    }

    retCode = AddTrx(sock, multicastAddr, ubrTrx, MP_NOT_JOINED);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to add trx to container. rc=%d.", retCode);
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
        HLC_LOG_ERROR("Failed to construct mem names for connection, ret=%d.", ret);
        return NULL;
    }

    UbrTrx *ubrTrx = NULL;
    ret = UdpTrxConnect(sock, remoteName, memName, &ubrTrx, shmNameFlag);
    if (ret != HLC_OK) { return NULL; }

    ret = AddTrx(sock, multicastAddr, ubrTrx, MP_NOT_JOINED);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to add trx to container. rc=%d.", ret);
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

static RETURN_CODE CheckMulticastSendParams(const UdpSocket *sock, const struct sockaddr *destAddr,
    uint32_t *portIndex, size_t *ipRangeIndex, uint32_t *offset)
{
    struct sockaddr_in addrIn;
    if (UNLIKELY(memcpy_s(&addrIn, sizeof(addrIn), destAddr, sizeof(addrIn)) != EOK)) {
        errno = EINVAL;
        HLC_LOG_ERROR("Invalid multicast dest addr.");
        return HLC_ERR;
    }
    uint32_t realPort = ntohs(addrIn.sin_port);
    if (UNLIKELY(realPort < g_hlcConfig->hlcMinPort || realPort > g_hlcConfig->hlcMaxPort)) {
        errno = EINVAL;
        HLC_LOG_ERROR("Multicast port %u out of range [%u, %u].", realPort, g_hlcConfig->hlcMinPort,
            g_hlcConfig->hlcMaxPort);
        return HLC_ERR;
    }
    uint32_t portIdx = realPort - g_hlcConfig->hlcMinPort;
    if (UNLIKELY((size_t)portIdx >= sock->trxTable.portRangeSize)) {
        errno = EINVAL;
        HLC_LOG_ERROR("Multicast port index %u exceeds port range size %zu.", portIdx, sock->trxTable.portRangeSize);
        return HLC_ERR;
    }
    int64_t ipIdx = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, addrIn.sin_addr.s_addr);
    if (ipIdx < 0 || ipIdx >= g_hlcConfig->udpMulticastIpRangeSize) {
        errno = EINVAL;
        HLC_LOG_ERROR("Multicast ip need to be in range of min_remote_multicast_ip '%s' "
            "and max_remote_multicast_ip '%s'.", g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip);
        return HLC_ERR;
    }
    *portIndex = portIdx;
    *ipRangeIndex = (size_t)ipIdx;
    *offset = ((uint32_t)ipIdx * (uint32_t)sock->trxTable.portRangeSize * MAX_NODE_NUM) + portIdx * MAX_NODE_NUM;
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
    uint32_t portIndex = 0;
    size_t ipRangeIndex = 0;
    uint32_t offset = 0;
    if (UNLIKELY(CheckMulticastSendParams(sock, destAddr, &portIndex, &ipRangeIndex, &offset) != HLC_OK)) {
        return HLC_ERR;
    }
    const size_t rangeIndex = (size_t)g_hlcConfig->udpRemoteIpRangeSize + ipRangeIndex;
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
            HLC_LOG_ERROR_LIMIT("Failed to send message. Dataq is probably full. ret=%d, errno=%d", sendSize, errno);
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
    uint32_t portIndex = 0;
    size_t ipRangeIndex = 0;
    uint32_t offset = 0;
    if (UNLIKELY(CheckMulticastSendParams(sock, destAddr, &portIndex, &ipRangeIndex, &offset) != HLC_OK)) {
        return HLC_ERR;
    }
    const size_t rangeIndex = (size_t)g_hlcConfig->udpRemoteIpRangeSize + ipRangeIndex;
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
            HLC_LOG_ERROR("Failed to send. ubrId=%lu ret=%ld.", trx->ubrId, sendSize);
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
        HLC_LOG_ERROR("Failed to construct multicast listener name.");
        return HLC_ERR;
    }

    UbrListener *listener = NULL;
    if (IsPortReuse(sock, addrIn, 1)) {
        for (uint32_t idx = 1; idx <= g_hlcConfig->reuseTimes; idx++) {
            ret = sprintf_s(listenerName, SHM_MAX_NAME_LEN, "%s_%u_%u", multiIpStr, g_hlcConfig->nodeLocation, idx);
            if (ret < 0) {
                HLC_LOG_ERROR("Failed to construct multicast listener name.");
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
        HLC_LOG_ERROR("Failed to create multicast listener.");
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

static RETURN_CODE BuildMulticastAddrIn(const struct ip_mreq *mreq, const UdpSocket *sock, const char *action,
    struct sockaddr_in **addrIn, int64_t *ipRangeIndex)
{
    *addrIn = (struct sockaddr_in *)calloc(1, sizeof(struct sockaddr_in));
    if (*addrIn == NULL) {
        HLC_LOG_ERROR("Failed to allocate memory for sockaddr_in.");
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

static RETURN_CODE CheckMulticastLeavePort(const UdpSocket *sock, const struct sockaddr_in *addrIn,
    uint32_t *portIndex)
{
    uint32_t realPort = ntohs(addrIn->sin_port);
    if (UNLIKELY(realPort < g_hlcConfig->hlcMinPort || realPort > g_hlcConfig->hlcMaxPort)) {
        HLC_LOG_ERROR("Multicast port %u out of range [%u, %u], reject leave.", realPort,
            g_hlcConfig->hlcMinPort, g_hlcConfig->hlcMaxPort);
        return HLC_ERR;
    }
    uint32_t portIdx = realPort - g_hlcConfig->hlcMinPort;
    if (UNLIKELY((size_t)portIdx >= sock->trxTable.portRangeSize)) {
        HLC_LOG_ERROR("Multicast port index %u exceeds port range size %zu, reject leave.", portIdx,
            sock->trxTable.portRangeSize);
        return HLC_ERR;
    }
    *portIndex = portIdx;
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
        HLC_LOG_WARN("Already joined a multicast group.");
        FREE_PTR(addrIn);
        return HLC_OK;
    }

    if (UdpMultiListenerCreate(sock, addrIn, ipRangeIndex) != HLC_OK) {
        FREE_PTR(addrIn);
        return HLC_ERR;
    }

    if (StartMulticastAcceptTimer(sock, (uint32_t)ipRangeIndex) != HLC_OK) {
        UbrListenerDestroy(sock->multicastListener[ipRangeIndex].listener);
        sock->multicastListener[ipRangeIndex].listener = NULL;
        FREE_PTR(addrIn);
        return HLC_ERR;
    }

    if (StartMulticastNotifyTimer(sock, (uint32_t)ipRangeIndex, addrIn) != HLC_OK) {
        DeleteTimerSafe(sock->multicastListener[ipRangeIndex].timerFd);
        UbrListenerDestroy(sock->multicastListener[ipRangeIndex].listener);
        sock->multicastListener[ipRangeIndex].listener = NULL;
        FREE_PTR(addrIn);
        return HLC_ERR;
    }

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
    uint32_t portIndex = 0;
    if (UNLIKELY(CheckMulticastLeavePort(sock, addrIn, &portIndex) != HLC_OK)) {
        FREE_PTR(addrIn);
        return HLC_ERR;
    }
    char multicastIpStr[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr((struct sockaddr *)addrIn, multicastIpStr, MAX_IP_PORT_STR_LEN);
    FREE_PTR(addrIn);
    if (UNLIKELY(sock->multicastListener == NULL || sock->multicastListener[ipRangeIndex].listener == NULL)) {
        HLC_LOG_ERROR("Not joined the multicast group. ip = %s", multicastIpStr);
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
    RETURN_CODE ret = TryAccept(udpSock->multicastListener[ipIndex].listener, udpSock, ACCEPT_RETRY, MP_JOINED);
    if (ret == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to accept a connection after %d tries.", ACCEPT_RETRY);
    } else if (ret == HLC_ERR) {
        HLC_LOG_ERROR("Internal error when accept a new connection");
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
        HLC_LOG_ERROR("Failed to start accept timer. errno=%d", errno);
        FREE_PTR(accept);
        return HLC_ERR;
    }
    sock->multicastListener[ipIndex].timerFd = (uint32_t)timerFd;
    return HLC_OK;
}

static RETURN_CODE StartMulticastNotifyTimer(UdpSocket *sock, uint32_t ipIndex, struct sockaddr_in *addrIn)
{
    struct itimerspec time = {.it_interval = {.tv_sec = 0, .tv_nsec = MULTICAST_NOTIFY_FREQ},
                              .it_value = {.tv_sec = 0, .tv_nsec = MULTICAST_NOTIFY_FREQ}};

    struct sockaddr_in localAddr;
    if (UNLIKELY(memcpy_s(&localAddr, sizeof(localAddr), &sock->sock.localAddr, sizeof(localAddr)) != EOK)) {
        errno = EINVAL;
        HLC_LOG_ERROR("Invalid socket local addr.");
        return HLC_ERR;
    }
    uint16_t realPort = ntohs(localAddr.sin_port);
    if (realPort < g_hlcConfig->hlcMinPort ||
        (size_t)(realPort - g_hlcConfig->hlcMinPort) >= sock->trxTable.portRangeSize ||
        ipIndex >= g_hlcConfig->udpMulticastIpRangeSize || g_hlcConfig->nodeLocation < 1 ||
        g_hlcConfig->nodeLocation > MAX_NODE_NUM) {
        HLC_LOG_ERROR("Invalid multicast index.");
        return HLC_ERR;
    }

    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        HLC_LOG_ERROR("Multicast status table is not initialized.");
        return HLC_ERR;
    }
    size_t portIndex = (size_t)(realPort - g_hlcConfig->hlcMinPort);
    size_t offset =
        ((size_t)ipIndex * sock->trxTable.portRangeSize + portIndex) * MAX_NODE_NUM + g_hlcConfig->nodeLocation - 1;
    if (UNLIKELY(offset >= MULTICAST_STATUS_CAP)) {
        HLC_LOG_ERROR("Join status offset out of range. offset:%zu, cap:%u.", offset, MULTICAST_STATUS_CAP);
        return HLC_ERR;
    }

    int32_t notifierFd = TimerStart(&time, MulticastNotifyProc, addrIn, ParamFreeProc);
    if (notifierFd < 0) {
        HLC_LOG_ERROR("Failed to create notifier timer. ret=%d, errno=%d.", notifierFd, errno);
        return HLC_ERR;
    }
    // 定时器创建成功后才提交 joinedStatus 置位，失败不残留“假 join”
    MulticastStatus *status = g_statusTable->statusTableAddr;
    __atomic_store_n(&status->joinedStatus[offset], 1, __ATOMIC_RELAXED);
    sock->multicastListener[ipIndex].notifierFd = (uint32_t)notifierFd;
    return HLC_OK;
}

void *MulticastNotifyProc(void *args)
{
    struct sockaddr_in *targetAddr = args;
    if (UNLIKELY(targetAddr == NULL)) {
        HLC_LOG_ERROR("Multicast notify proc target addr is NULL.");
        return NULL;
    }
    uint16_t realPort = ntohs(targetAddr->sin_port);
    // 端口来自 join 时写入的地址，防御性校验避免减法下溢成极大索引越界
    if (UNLIKELY(realPort < g_hlcConfig->hlcMinPort || realPort > g_hlcConfig->hlcMaxPort)) {
        HLC_LOG_ERROR("Multicast notify port %u out of range [%u, %u].", realPort, g_hlcConfig->hlcMinPort,
            g_hlcConfig->hlcMaxPort);
        return NULL;
    }
    uint32_t portIndex = (uint32_t)realPort - g_hlcConfig->hlcMinPort;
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
    uint64_t offset = ((uint64_t)mulRangeIndex * (uint64_t)(g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1) +
        portIndex) * MAX_NODE_NUM + g_hlcConfig->nodeLocation - 1;
    if (UNLIKELY(offset >= MULTICAST_STATUS_CAP)) {
        HLC_LOG_ERROR("Notify joined status offset out of range. offset:%llu, cap:%u.",
            (unsigned long long)offset, MULTICAST_STATUS_CAP);
        return HLC_ERR;
    }
    __atomic_store_n(&mem->joinedStatus[offset], 1, __ATOMIC_RELAXED);

    return HLC_OK;
}

STATIC INLINE RETURN_CODE CheckJoinedStatus(const UdpSocket *sock, uint32_t nodeIndex, uint32_t offset)
{
    UNREFERENCE_PARAM(sock);
    UNREFERENCE_PARAM(nodeIndex);
    if (UNLIKELY(g_statusTable == NULL || g_statusTable->statusTableAddr == NULL)) {
        HLC_LOG_ERROR("Multicast status table is not initialized.");
        return HLC_ERR;
    }
    if (UNLIKELY(offset >= MULTICAST_STATUS_CAP)) {
        HLC_LOG_ERROR("Check joined status offset out of range. offset:%u, cap:%u.", offset, MULTICAST_STATUS_CAP);
        return HLC_ERR;
    }
    MulticastStatus *status = g_statusTable->statusTableAddr;
    return status->joinedStatus[offset] == 0 ? MPA_UDP_STATUS_NOT_JOINED : HLC_OK;
}
static void *MulticastMapProc(void *args)
{
    UNREFERENCE_PARAM(args);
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
