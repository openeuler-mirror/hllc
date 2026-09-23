/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp mgr实现类
* Created: 2025/08/16
*/
#include <stdint.h>
#include <stdatomic.h>
#include <errno.h>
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
#include "udp_utils.h"
#include "udp_mcast.h"
#include "port_mgr.h"
#include "udp_mgr.h"

MulticastStatusTable *g_statusTable = NULL;
uint32_t *g_reuseports = NULL;
SHM g_multicastShms[MAX_NODE_NUM];
uint32_t g_nodeStatus = UINT32_MAX;
int g_mapTimerFd = -1;

static pthread_mutex_t g_mapLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_rePortLock = PTHREAD_MUTEX_INITIALIZER;
STATIC RETURN_CODE InitUdpSocketRdList(UdpTrxRdlist *rdlist)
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

STATIC void DestroyUdpSocketRdlist(UdpTrxRdlist *rdlist)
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

STATIC RETURN_CODE InitUdpSocketTrxTable(UdpTrxTable *trxTable)
{
    if (trxTable == NULL) {
        HLC_LOG_ERROR("Input udp trx table ptr is NULL.");
        return HLC_ERR;
    }

    // 获取port大小
    size_t portRangeSize = (size_t)(g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1);
    size_t ipAddrRangeSize = (size_t)(g_hlcConfig->udpRemoteIpRangeSize + g_hlcConfig->udpMulticastIpRangeSize);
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
    trxTable->portAccessBitMap = (AtomicUintFast8*)calloc(portBitmapSize, sizeof(AtomicUintFast8));
    if (trxTable->portAccessBitMap == NULL) {
        HLC_LOG_ERROR("Allocate udp socket trx table's port access bitmap failed.");
        return HLC_ERR;
    }

    // 初始化字段
    trxTable->portRangeSize = portRangeSize;
    trxTable->ipAddrRangeSize = ipAddrRangeSize;
    trxTable->lastVersion = 0;
    ATOMIC_INIT(trxTable->version, 0);

    for (uint32_t i = 0; i < portBitmapSize; i++) {
        ATOMIC_INIT(trxTable->portAccessBitMap[i], 0);
    }

    return HLC_OK;
}

static void CloseUdpTrxTableList(UbrTrx **trxList, size_t size)
{
    if (trxList == NULL) { return; }

    for (size_t i = 0; i < size; i++) {
        if (trxList[i] == NULL) { continue; }
        UbrTrxClose(trxList[i]);
        trxList[i] = NULL;
    }
}

static void DestroyUdpTrxComponentsInner(UdpTrxComponent **components, size_t portRangeSize, size_t ipAddrRangeSize)
{
    if (components == NULL) { return; }

    for (size_t i = 0; i < portRangeSize; i++) {
        if (components[i] == NULL) {
            continue; // 未申请的则跳过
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
        FREE_PTR(components[i]); // free and setnull for components[i]
    } // components 在外部释放
}

static void DestroyUdpSocketTrxTable(UdpTrxTable *trxTable)
{
    if (trxTable == NULL) { return; }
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

static void DestroyUdpSocketMultitConnect(MultitConnect *multitConnect)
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

static RETURN_CODE UdpAutoBind(UdpSocket *sock)
{
    if (sock->sock.status >= SOCKET_STATUS_BIND) { return HLC_OK; }
    struct sockaddr_in addrIn = *(struct sockaddr_in *)&sock->sock.localAddr;
    addrIn.sin_port = htons(0);
    int ret = BindAddrToSocket(&sock->sock, *(struct sockaddr *)&addrIn);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to bind addr to socket, ret =%d.", ret);
        return HLC_ERR;
    }
    sock->sock.status = SOCKET_STATUS_BIND;
    return HLC_OK;
}

// 初始化UdpSocket内部数据结构
static RETURN_CODE InitUdpSocket(UdpSocket *sock, int fd, int domain, int sflag)
{
    if (sock == NULL) {
        HLC_LOG_ERROR("Udp socket ptr is NULL.");
        return HLC_ERR;
    }

    /* 通用socket字段赋值 */
    sock->sock.status = SOCKET_STATUS_CREATED;
    sock->sock.sflag = (uint32_t)sflag;
    sock->sock.type = SOCKET_TYPE_UDP;
    sock->sock.fd = fd;
    sock->sock.domain = domain;
    sock->sock.remoteAddrLen = 0;
    sock->sock.reuseFlag = 0;
    sock->reuseIndex = 0;
    ((struct sockaddr_in *)&sock->sock.localAddr)->sin_family = AF_INET;
    (void)inet_pton(AF_INET, g_hlcConfig->ip, &((struct sockaddr_in *)&sock->sock.localAddr)->sin_addr);
    ((struct sockaddr_in *)&sock->sock.localAddr)->sin_port = 0;

    RETURN_CODE ret;
    /* UDP Socket字段赋值 */
    if ((ret = InitUdpSocketRdList(&sock->rdlist)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to Init udp socket rdlist.");
        return HLC_ERR;
    }

    if ((ret = InitUdpSocketRdList(&sock->epollRdList)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to Init udp socket epollRdList.");
        return HLC_ERR;
    }

    if ((ret = InitUdpSocketTrxTable(&sock->trxTable)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to Init udp socket trxTable.");
        return HLC_ERR;
    }
    if ((ret = InitUdpSocketConnectStatusTable(&sock->multitConnect)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to init udp multicast connect status table. ret=%d.", ret);
        return HLC_ERR;
    }
    if ((ret = CreateMulticastStatusTable()) != HLC_OK) {
        HLC_LOG_ERROR("Failed to create multicast status table. ret=%d", ret);
        return ret;
    }

    if ((ret = StartMulticastMapTimer()) != HLC_OK) {
        HLC_LOG_ERROR("Failed to create multicast map timer. ret=%d", ret);
        return ret;
    }

    LOCK_GUARD(g_rePortLock);
    if (g_reuseports == NULL) {
        g_reuseports = (uint32_t*)calloc(sock->trxTable.portRangeSize, sizeof(uint32_t));
        for (uint32_t i = 0; i < g_hlcConfig->reusePorts.arraySize; i++) {
            g_reuseports[g_hlcConfig->reusePorts.arrayList.intArray[i] - g_hlcConfig->hlcMinPort] = 1;
        }
    }

    return HLC_OK;
}
STATIC RETURN_CODE InitUdpSocketConnectStatusTable(MultitConnect **multicastConnectStatusTable)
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
// 释放UdpSocket内部数据结构
static void DestroyUdpSocket(UdpSocket *sock)
{
    if (sock == NULL) { return; }

    DestroyUdpSocketRdlist(&sock->rdlist);
    DestroyUdpSocketRdlist(&sock->epollRdList);

    // 释放TrxTable, trxTable为成员不需要释放
    DestroyUdpSocketTrxTable(&sock->trxTable);

    // 销毁组播建链定时器
    DestroyUdpSocketMultitConnect(sock->multitConnect);
}

void UdpSocketFree(UdpSocket *sock)
{
    if (sock == NULL) { return; }

    DestroyUdpSocket(sock);
    FREE_PTR(sock);
}

RETURN_CODE UdpSocketCreate(Socket **out, int fd, int domain, int sflag)
{
    if (out == NULL) {
        HLC_LOG_ERROR("Output socket ptr is NULL.");
        return HLC_ERR;
    }
    *out = NULL; /* 初始化输出指针 */
    UdpSocket *sock = (UdpSocket*)calloc(1, sizeof(UdpSocket));
    if (sock == NULL) {
        HLC_LOG_ERROR("Allocate udp socket failed, errno=%d.", errno);
        return HLC_ERR;
    }

    if (InitUdpSocket(sock, fd, domain, sflag) != HLC_OK) {
        HLC_LOG_ERROR("Init udp socket failed.");
        // Destroy
        DestroyUdpSocket(sock);
        FREE_PTR(sock); // 清理udp socket;
        *out = NULL;
        return HLC_ERR;
    }

    /* 设置返回值 */
    *out = &(sock->sock);
    return HLC_OK;
}

RETURN_CODE UdpSocketConnect(UdpSocket *udpSock, const struct sockaddr *addr, socklen_t addrLen)
{
    int64_t offset = IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr,
        ((const struct sockaddr_in *)addr)->sin_addr.s_addr);
    int64_t offsetM = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr,
        ((const struct sockaddr_in *)addr)->sin_addr.s_addr);
    if ((offset < 0 || offset >= g_hlcConfig->udpRemoteIpRangeSize) &&
        (offsetM < 0 || offsetM >= g_hlcConfig->udpMulticastIpRangeSize)) {
        errno = EINVAL;
        HLC_LOG_ERROR("Remote ip is out of range.");
        return HLC_ERR;
    }

    errno_t err = memcpy_s(&udpSock->sock.remoteAddr, sizeof(udpSock->sock.remoteAddr), addr, addrLen);
    if (UNLIKELY(err != EOK)) {
        HLC_LOG_ERROR("Failed to store addr to remote addr. errno=%d.", err);
        return HLC_ERR;
    }
    udpSock->sock.remoteAddrLen = addrLen;
    udpSock->connectedAddrSet = 1;
    return HLC_OK;
}

static const struct sockaddr* GetValidAddress(UdpSocket * const udpSock, const struct sockaddr *destAddr)
{
    if (UNLIKELY(destAddr == NULL && udpSock->connectedAddrSet == 0)) {
        /* 没有有效地址 */
        errno = EDESTADDRREQ; /* Destination address required */
        HLC_LOG_ERROR("Destination required. fd=%d", udpSock->sock.fd);
        return NULL;
    }
    if (destAddr == NULL) { return &udpSock->sock.remoteAddr; }

    uint16_t port = ntohs(((const struct sockaddr_in*)destAddr)->sin_port);
    if (port >= g_hlcConfig->hlcMinPort && port <= g_hlcConfig->hlcMaxPort) { return destAddr; }

    errno = EINVAL;
    return NULL;
}

/*
 * 首次发送需要同步完成建链
 */
ssize_t UdpSocketSend(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags)
{
    return UdpSocketSendTo(udpSock, buf, size, flags, NULL, 0);
}
ssize_t UdpSocketSendTo(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen)
{
    if (UNLIKELY(udpSock == NULL)) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }

    if (UNLIKELY(size > UDP_MAX_PACK_SIZE)) {
        errno = EMSGSIZE;
        HLC_LOG_ERROR("The package size is too large, size=%lu, limit=%u. fd=%d", size, UDP_MAX_PACK_SIZE);
        return -1;
    }

    RETURN_CODE ret = UdpAutoBind(udpSock);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to auto bind ip+port. ret=%d, fd=%d", ret, udpSock->sock.fd);
        return ret;
    }

    const struct sockaddr *queryKey = GetValidAddress(udpSock, destAddr);
    if (queryKey == NULL) { return -1; }
    if (IsMulticastAddr(queryKey)) {
        ssize_t retSize = MulticastSendto(udpSock, buf, size, flags, queryKey, addrLen);
        return retSize;
    }

    return UnicastSendto(udpSock, buf, size, flags, queryKey, addrLen);
}

ssize_t UdpSocketRecv(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag)
{
    UNREFERENCE_PARAM(flag);

    return UdpSocketRecvfrom(udpSocket, buf, size, flag, NULL, 0);
}

STATIC RETURN_CODE Index2Ip(uint32_t ipIndex, uint32_t portIndex, struct sockaddr *addr)
{
    int64_t normalRange = IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr, g_hlcConfig->maxRemoteIp.addr.s_addr);
    struct sockaddr_in *addrIn = (struct sockaddr_in *)addr;
    if (ipIndex > normalRange) {
        /* index 在组播的范围 */
        if (inet_pton(AF_INET, g_hlcConfig->minMulticastIp.ip, &addrIn->sin_addr) != 1) {
            HLC_LOG_ERROR("Failed to convert ip str to sockaddr. ip str:%s", g_hlcConfig->minMulticastIp.ip);
            return HLC_ERR;
        }

        addrIn->sin_addr.s_addr += htonl(ipIndex);
        addrIn->sin_port = htons((uint16_t)g_hlcConfig->hlcMinPort + (uint16_t)portIndex);
        return HLC_OK;
    }
    if (inet_pton(AF_INET, g_hlcConfig->minRemoteIp.ip, &addrIn->sin_addr) != 1) {
        HLC_LOG_ERROR("Failed to convert ip str to sockaddr. ip str:%s", g_hlcConfig->minMulticastIp.ip);
        return HLC_ERR;
    }
    addrIn->sin_addr.s_addr += htonl(ipIndex);
    addrIn->sin_port = htons((uint16_t)g_hlcConfig->hlcMinPort + (uint16_t)portIndex);
    return HLC_OK;
}

STATIC RETURN_CODE FillRdList(uint32_t ipIndex, uint32_t portIndex, const UdpSocket *sock, UdpTrxRdlist *rdList)
{
    if (rdList->size >= UDP_TRX_READLIST_CAP) {
        HLC_LOG_ERROR("Reaches the maxium of rdlist.");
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
    if (component->type == UDP_TRX_TYPE_NORMAL) {
        ret = Index2Ip(ipIndex, portIndex, &rdList->components[rdList->size].remoteAddr);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to constuct sockaddr from indexes. ret=%d.", ret);
            return HLC_ERR;
        }
        rdList->components[rdList->size++].trx = component->trxlist[0];
    } else if (component->type == UDP_TRX_TYPE_MULTICAST) {
        /* 如果已加入该组播域，需要把所有node对应port trx加入 rdlist中 */
        for (uint8_t trxIndex = 0; trxIndex < MAX_NODE_NUM; trxIndex++) {
            if (UNLIKELY(rdList->size >= UDP_TRX_READLIST_CAP)) {
                HLC_LOG_ERROR("Reaches the maxium of rdlist.");
                return MPA_UDP_RDLIST_FULL;
            }
            if (component->trxlist[trxIndex] != NULL) {
                ret = GetRemoteAddrFromMemName(component->trxlist[trxIndex]->remoteShm.name,
                    &sock->sock.localAddr, &rdList->components[rdList->size].remoteAddr, UDP_TRX_TYPE_MULTICAST);
                rdList->components[rdList->size++].trx = component->trxlist[trxIndex];
            }
        }
    }
    return HLC_OK;
}
static ssize_t MulticastSendmsg(UdpSocket *sock, const struct sockaddr *destAddr,
    const struct iovec *iov, int iovcnt)
{
    int successFlag = 0;
    ssize_t  successSendSize = 0;
    uint16_t realPort = ntohs(((const struct sockaddr_in *)destAddr)->sin_port);
    uint32_t portIndex = realPort - g_hlcConfig->hlcMinPort;

    int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr,
        ((const struct sockaddr_in *)destAddr)->sin_addr.s_addr);
    if (ipRangeIndex < 0 || ipRangeIndex >= g_hlcConfig->udpMulticastIpRangeSize) {
        errno = EINVAL;
        HLC_LOG_ERROR("Multicast ip need to be in range of min_remote_multicast_ip '%s' "
            "and max_remote_multicast_ip '%s'.", g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip);
        return HLC_ERR;
    }
    uint32_t offset = ((uint32_t)ipRangeIndex * (uint32_t)sock->trxTable.portRangeSize * MAX_NODE_NUM) +
        portIndex * MAX_NODE_NUM;
    for (uint32_t nodeIndex = 0; nodeIndex < MAX_NODE_NUM; nodeIndex++) {
        if (UNLIKELY(sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING)) {
            errno = EBADF;
            HLC_LOG_ERROR("Failed to connect. sock is null or closing. fd=%d, errno=%d",
                sock == NULL ? -1 : sock->sock.fd, errno);
            return HLC_ERR;
        }
        if (MulticastUbrConnect(sock, destAddr, nodeIndex, offset + nodeIndex) != HLC_OK) {
            continue;
        }
        if (sock->trxTable.components[portIndex][g_hlcConfig->udpRemoteIpRangeSize + (uint32_t)ipRangeIndex]
            .trxlist == NULL) {
            size_t sendSize = 0;
            for (int i = 0; i < iovcnt; i++) {
                sendSize += iov[i].iov_len;
            }
            HLC_LOG_ERROR("Dropped the package. fd=%d.", sock->sock.fd);
            return (ssize_t) sendSize;
        }
        UbrTrx *trx = sock->trxTable.components[portIndex][g_hlcConfig->udpRemoteIpRangeSize + (uint32_t)ipRangeIndex]
            .trxlist[nodeIndex];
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

static ssize_t UnicastSendmsg(UdpSocket *sock, const struct sockaddr *destAddr,
    const struct iovec *iov, int iovcnt, ssize_t totalSize)
{
    UbrTrx *sockTrx = NULL;
    RETURN_CODE ret = FindTrx(sock, destAddr, &sockTrx);
    if (UNLIKELY(ret == MPA_UDP_NO_TRX)) {
        HLC_LOG_WARN("Failed to find exist trx. Request a connection now.");
        ret = RequestNewConnection(sock, destAddr, &sockTrx);
        if (ret == MPA_UDP_UBR_CONNECT_FAIL) {
            HLC_LOG_WARN("Failed to add connection to udp socket. Package dropped. ret=%d.", ret);
            return totalSize;
        } else if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to request new connection due internal error. ret=%d.", ret);
            errno = EINVAL;
            return -1;
        }
    } else if (ret != HLC_OK) {
        HLC_LOG_ERROR("Error occured when finding trx");
        errno = EINVAL;
        return -1;
    }

    ssize_t sendSize = UbrTrxSendmsg(sockTrx, iov, iovcnt);
    if (sendSize == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to send the message. Dataq is probably full. Package dropped. ret=%ld", sendSize);
        return totalSize;
    }
    if (UNLIKELY(sendSize < 0)) {
        HLC_LOG_ERROR("Failed to send the message. ret=%ld", sendSize);
        return -1;
    }
    return sendSize;
}

ssize_t UdpSocketSendmsg(UdpSocket *udpSock, const struct msghdr *msg, int flags)
{
    UNREFERENCE_PARAM(flags);
    if (UNLIKELY(1 + msg->msg_iovlen > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("The iov len exceeds the max supported length. iovlen:%lu, MAX_SUPPORTED:%d",
            1 + msg->msg_iovlen, MAX_SUPPORTED_IOVEC_LEN);
        return HLC_ERR;
    }
    struct sockaddr *destAddr = msg->msg_name;

    struct iovec iov[MAX_SUPPORTED_IOVEC_LEN] = {0};
    size_t totalSize = 0;
    uint32_t iovIndex = 0;
    /* 目前该接口只适配了单一特殊场景，暂未考虑控制信息的存在
     * 后续需考虑iov[iovIndex].iov_base = msg->msg_control 的传输方式
     */
    for (; iovIndex < msg->msg_iovlen; iovIndex++) {
        iov[iovIndex].iov_base = msg->msg_iov[iovIndex].iov_base;
        iov[iovIndex].iov_len = msg->msg_iov[iovIndex].iov_len;
        totalSize += msg->msg_iov[iovIndex].iov_len;
    }

    if (udpSock == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }

    const struct sockaddr *queryKey = GetValidAddress(udpSock, destAddr);
    if (queryKey == NULL) { return -1; }
    if (IsMulticastAddr(queryKey)) {
        return MulticastSendmsg(udpSock, queryKey, iov, (int)msg->msg_iovlen);
    }

    return UnicastSendmsg(udpSock, queryKey, iov, (int)msg->msg_iovlen, (ssize_t)totalSize);
}

ssize_t UdpSocketRecvmsg(UdpSocket *udpSock, struct msghdr *message, int flags)
{
    UNREFERENCE_PARAM(flags);
    if (udpSock == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }

    if (UNLIKELY(1 + message->msg_iovlen > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("The iov len exceeds the max supported length. iovlen:%lu, MAX_SUPPORTED:%d",
            1 + message->msg_iovlen, MAX_SUPPORTED_IOVEC_LEN);
        return HLC_ERR;
    }

    RETURN_CODE ret = UdpAutoBind(udpSock);
    if (ret != HLC_OK) {
        return -1;
    }

    uint64_t curVersion = 0;
    struct iovec iov[MAX_SUPPORTED_IOVEC_LEN] = {0};
    for (uint32_t iovIndex = 0; iovIndex < message->msg_iovlen; iovIndex++) {
        iov[iovIndex].iov_len = message->msg_iov[iovIndex].iov_len;
        iov[iovIndex].iov_base = message->msg_iov[iovIndex].iov_base;
    }

    while (1) {
        curVersion = ATOMIC_LOAD(udpSock->trxTable.version);
        if (curVersion == 0) {
            /*  还未进行第一次建链，无法接收消息, 默认阻塞 */
            HLC_LOG_WARN_LIMIT("There is no connection in socket fd=%d.", udpSock->sock.fd);
            if (udpSock->sock.sflag & O_NONBLOCK) {
                errno = EAGAIN;
                /* 非阻塞模式 */
                return -1;
            }
            continue;
        }
        if (curVersion != udpSock->trxTable.lastVersion) {
            if ((ret = ConstructRdList(udpSock, RD_NORMAL)) != HLC_OK) {
                HLC_LOG_ERROR("Failed to re-scan rd list. ret=%d", ret);
                return -1;
            }
            udpSock->trxTable.lastVersion = curVersion;
        }
        /*
            遗留考虑
            1. 考虑connect后pre-specified addr 如何使用后
            2. 考虑control msg 如何传递 （msg_controllen， msg_control）
        */
        ssize_t recvSize = FairRecvmsg(udpSock, iov, (int)message->msg_iovlen,
            message->msg_name, &message->msg_namelen);
        if (recvSize == MPA_UDP_OLD_RDLIST) {
            continue;
        }
        return recvSize;
    }
}

int UdpSocketSendmmsg(UdpSocket *udpSock, struct mmsghdr *msgvec, unsigned int vlen, int flags)
{
    int cnt = 0;
    for (uint32_t i = 0; i < vlen; ++i) {
        ssize_t sendMsgLen = UdpSocketSendmsg(udpSock, (const struct msghdr *)&(msgvec[i].msg_hdr), flags);
        msgvec[i].msg_len = (uint32_t) sendMsgLen;
        if (sendMsgLen < 0) {
            HLC_LOG_ERROR_LIMIT("UdpSocketSendmmsg failed, ret=%ld, socket fd=%d, msg idx=%u",
                sendMsgLen, udpSock->sock.fd, i);
            continue;
        }
        ++cnt;
    }
    return cnt > 0 ? cnt : HLC_ERR;
}

int UdpSocketRecvmmsg(UdpSocket *udpSock, struct mmsghdr *msgvec, unsigned int vlen,
    int flags, struct timespec *timeout)
{
    uint64_t endTime = 0;
    if (timeout != NULL) {
        uint64_t timeoutStamp = (uint64_t)timeout->tv_sec * SEC_TO_NSEC + (uint64_t)timeout->tv_nsec;
        endTime = GetCurNanoSeconds() + timeoutStamp;
    }
    int cnt = 0;
    for (uint32_t i = 0; i < vlen; ++i) {
        if (timeout != NULL && GetCurNanoSeconds() > endTime) {
            break;
        }
        ssize_t recvMsgLen = UdpSocketRecvmsg(udpSock, &(msgvec[i].msg_hdr), flags);
        msgvec[i].msg_len = (uint32_t)recvMsgLen;
        if (recvMsgLen < 0) {
            HLC_LOG_ERROR_LIMIT("UdpSocketRecvmmsg failed, ret=%ld, socket fd=%d, msg idx=%u, errno=%d",
                recvMsgLen, udpSock->sock.fd, i, errno);
            break;
        }
        msgvec[i].msg_len = (unsigned int)recvMsgLen;
        if (msgvec[i].msg_len == 0) {
        }
        ++cnt;
    }
    return cnt > 0 ? cnt : -1;
}

static RETURN_CODE FillRemoteIpToRdlist(UdpSocket *sock, UdpTrxRdlist *rdlist)
{
    // remoteIp 和 port可以确保合法，无需校验
    uint16_t realPort = ntohs(((const struct sockaddr_in *)&sock->sock.remoteAddr)->sin_port);
    uint32_t portIndex = realPort - g_hlcConfig->hlcMinPort;
    uint32_t ipIndex = (uint32_t)IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr,
        ((const struct sockaddr_in *)&sock->sock.remoteAddr)->sin_addr.s_addr);
    return FillRdList(ipIndex, portIndex, sock, rdlist);
}

STATIC RETURN_CODE ConstructRdList(UdpSocket *sock, RdListType type)
{
    HLC_LOG_INFO("UbrTrx table change, fd=%d, type=%d", sock->sock.fd, type);
    UdpTrxRdlist *rdlist = type == RD_NORMAL ? &sock->rdlist : &sock->epollRdList;
    FREE_PTR(rdlist->components);
    rdlist->size = 0;
    rdlist->statIdx = 0;

    rdlist->components = (UdpRdListComponent *)calloc(UDP_TRX_READLIST_CAP, sizeof(UdpRdListComponent));
    if (rdlist->components == NULL) {
        HLC_LOG_ERROR("Failed to calloc ubr trx array for rdlist. errno=%d.", errno);
        return HLC_ERR;
    }
    RETURN_CODE ret = HLC_ERR;

    uint32_t baseIndex = 0;
    if (sock->connectedAddrSet) { // 若socket已被connected, 则更新rdlist时单播仅尝试加入connect地址，组播不受影响
        baseIndex = (uint32_t)g_hlcConfig->udpRemoteIpRangeSize;
        ret = FillRemoteIpToRdlist(sock, rdlist);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to fill rdList. ret=%d", ret);
        }
    }

    for (uint32_t portIndex = 0; portIndex < sock->trxTable.portRangeSize; portIndex++) {
        for (uint32_t ipIndex = baseIndex; ipIndex < sock->trxTable.ipAddrRangeSize; ipIndex++) {
            ret = FillRdList(ipIndex, portIndex, sock, rdlist);
            if (ret == MPA_UDP_RDLIST_FULL) {
                break;
            }
            if (ret != HLC_OK) {
                HLC_LOG_ERROR("Failed to fill rdList. ret=%d", ret);
                return HLC_ERR;
            }
        }
    }
    return HLC_OK;
}

RETURN_CODE HlcUdpListen(UdpSocket *udpSocket)
{
    RETURN_CODE ret = HLC_ERR;
    if (udpSocket->listener == NULL) {
        if ((ret = CreateListener(udpSocket)) != HLC_OK) {
            return -1;
        }
    }

    if (udpSocket->listenerTimerFd == 0) {
        ret = StartAcceptTimer(udpSocket);
        if (ret == HLC_ERR) {
            return -1;
        }
    }
    return HLC_OK;
}

ssize_t UdpSocketRecvfrom(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag,
    struct sockaddr *srcAddr, socklen_t *addrLen)
{
    UNREFERENCE_PARAM(flag);
    if (udpSocket == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }
    RETURN_CODE ret = UdpAutoBind(udpSocket);
    if (ret != HLC_OK) {
        return -1;
    }
    uint64_t curVersion = 0;
scann:
    while ((curVersion = udpSocket->trxTable.version) == 0) {
        if (UNLIKELY(udpSocket == NULL || udpSocket->sock.status >= SOCKET_STATUS_CLOSING)) {
            errno = EBADF;
            HLC_LOG_ERROR("Udp recvfrom fail, socket fd=%d is null or closing, errno=%d.", udpSocket->sock.fd,
                udpSocket == NULL ? -1 : udpSocket->sock.fd, errno);
            return -1;
        }
        /*  还未进行第一次建链，无法接收消息, 默认阻塞 */
        HLC_LOG_WARN_LIMIT("There is no connection is sockect fd=%d.", udpSocket->sock.fd);
    }

    if (curVersion != udpSocket->trxTable.lastVersion) {
        ret = ConstructRdList(udpSocket, RD_NORMAL);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to re-scan rd list. ret=%d", ret);
            return HLC_ERR;
        }
        udpSocket->trxTable.lastVersion = curVersion;
    }

    int recvSize = FairRecv(udpSocket, buf, size, srcAddr, addrLen);
    if (UNLIKELY(recvSize == MPA_UDP_OLD_RDLIST)) {
        goto scann;
    }
    if (recvSize < 0) {
        HLC_LOG_ERROR("UbrTrx failed to receive message. ret = %d, rdlist_version = %ld, errno = %d",
            recvSize, udpSocket->trxTable.version, errno);
        return -1;
    }
    return recvSize;
}

RETURN_CODE UdpSetSockOpt(UdpSocket * const udpSocket, int level, int optionName,
    const void *optionValue, socklen_t optionLen)
{
    UNREFERENCE_PARAM(optionLen);
    UNREFERENCE_PARAM(level);

    RETURN_CODE ret = HLC_OK;
    /* 目前只支持组播相关配置，加入组播域和退出组播域 */
    /* 上层需保证optioname的正确性 */
    if (optionName == IP_DROP_MEMBERSHIP) {
        ret = LeaveMulticastGroup(udpSocket, (const struct ip_mreq  *)optionValue);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to leave multicast group.");
            return ret;
        }
    } else if (optionName == IP_ADD_MEMBERSHIP) {
        ret = JoinMulticastGroup(udpSocket, (const struct ip_mreq  *)optionValue);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to join multicast group.");
            return ret;
        }
    } else if (optionName == SO_REUSEADDR) {
        int isReuseAddr = ((*(const int*)optionValue) == 1);
        udpSocket->sock.reuseFlag = isReuseAddr;
    }
    return HLC_OK;
}

void *UdpAsyncClearCallback(void *args)
{
    UdpSocket* udpSocket = (UdpSocket *)args;
    // 删除UdpSocket内部资源: rdlist, trxTable, MulticastTable
    DestroyUdpSocket(udpSocket);
    RETURN_CODE ret = CloseUdpSocketListener(udpSocket);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to cleanup udp socket listeners.");
    }

    ret = CloseUdpMultiListener(udpSocket);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to cleanup udp socket listeners.");
    }

    ATOMIC_SUB(g_ubrAsyncClearNum, 1);
    FREE_PTR(udpSocket);
    return NULL;
}

RETURN_CODE UdpAddClearTimer(UdpSocket *udpSocket)
{
    if (UNLIKELY(udpSocket == NULL)) {
        HLC_LOG_ERROR("Udp add close timer failed, Udp is null.");
        return HLC_ERR;
    }

    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = g_hlcConfig->flyingIoTimeOut, .tv_nsec = 0}
    };
    int timerFd = TimerStart(&timeSpec, UdpAsyncClearCallback, (void*)udpSocket, NULL);
    if (UNLIKELY(timerFd == -1)) {
        HLC_LOG_ERROR("Start udp close timer failed, udp socket fd=%d", udpSocket->sock.fd);
        return HLC_ERR;
    }
    ATOMIC_ADD(g_ubrAsyncClearNum, 1);
    return HLC_OK;
}

RETURN_CODE UdpClose(UdpSocket *udpSocket)
{
    uint64_t startT = LatencyStart();
    if (UNLIKELY(udpSocket == NULL || udpSocket->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_WARN("The Socket is already closing or closed. fd=%d, errno=%d",
            udpSocket == NULL ? -1 : udpSocket->sock.fd, errno);
        return HLC_OK;
    }

    udpSocket->sock.status = SOCKET_STATUS_CLOSING;
    udpSocket->sock.closeType = UBR_SEND_CLOSE;
    // 删除timer
    DeleteTimerSafe(udpSocket->listenerTimerFd);
    if (UdpAddClearTimer(udpSocket) != HLC_OK) {
        // 添加定时器失败（降级策略直接等待flying_io时间）
        sleep(g_hlcConfig->flyingIoTimeOut);
        HLC_LOG_ERROR("Udp add close timer failed, fd=%d.", udpSocket->sock.fd);
        DestroyUdpSocket(udpSocket);
        RETURN_CODE ret = CloseUdpSocketListener(udpSocket);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to cleanup udp socket listeners.");
        }

        ret = CloseUdpMultiListener(udpSocket);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to cleanup udp socket multicast listeners.");
        }
        udpSocket->sock.status = SOCKET_STATUS_CLOSED;
        FREE_PTR(udpSocket);
        return HLC_ERR;
    }

    udpSocket->sock.status = SOCKET_STATUS_CLOSED;
    LatencyEnd((uint32_t)udpSocket->sock.fd, UDP_CLOSE_LATENCY, startT);
    PrintfCloseDelay((uint32_t)udpSocket->sock.fd, UDP_CLOSE_LATENCY);
    return HLC_OK;
}

STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr)
{
    if (UNLIKELY(udpSock == NULL || udpSock->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_WARN("Find trx fail, the Socket is already closing or closed. fd=%d, errno=%d",
            udpSock == NULL ? -1 : udpSock->sock.fd, errno);
        return HLC_ERR;
    }
    UdpTrxComponent *component = NULL;
    GetTrxComponent(udpSock, addr, &component);
    if (component->trxlist == NULL) {
        HLC_LOG_WARN("Failed to find the trx");
        return MPA_UDP_NO_TRX;
    }
    *trxPtr = component->trxlist[0];
    return HLC_OK;
}

static inline void GetTrxComponent(const UdpSocket *sock, const struct sockaddr *addr, UdpTrxComponent **component)
{
    const struct sockaddr_in *addrIn = (const struct sockaddr_in *)addr;

    /* 上层需保证port合法以及配置文件中的min port合法 */
    uint16_t portOffset = ntohs(addrIn->sin_port) - (uint16_t)g_hlcConfig->hlcMinPort;
    uint32_t ipOffset = 0;
    if (IsMulticastAddr(addr)) {
        ipOffset = (uint32_t) g_hlcConfig->udpRemoteIpRangeSize +
            (uint32_t) IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, addrIn->sin_addr.s_addr);
    } else {
        ipOffset = (uint32_t) IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr, addrIn->sin_addr.s_addr);
    }
    *component = &sock->trxTable.components[portOffset][ipOffset];
}

static RETURN_CODE AddTrxNormal(UdpTrxComponent *component, UbrTrx *trx, const struct sockaddr *addr)
{
    if (component->trxlist != NULL) {
        HLC_LOG_WARN("Ip conflict. Cannot accept a trx with same ip addr.");
        return HLC_OK;
    }
    component->trxlist = (UbrTrx **)calloc(1, sizeof(UbrTrx *));
    if (component->trxlist == NULL) {
        HLC_LOG_ERROR("Failed to allocate space for normal trx list. errno=%d.", errno);
        return HLC_ERR;
    }
    component->type = UDP_TRX_TYPE_NORMAL;
    component->isMulticastJoined = 0;
    component->trxlist[0] = trx;
    if (memcmp(&((const struct sockaddr_in *)addr)->sin_addr,
        &((const struct sockaddr_in *)&((Socket *)trx->callbackArgs)->localAddr)->sin_addr,
        sizeof(((const struct sockaddr_in *)addr)->sin_addr)) == 0) {
        trx->isLocal = 1;
    }
    return HLC_OK;
}

static RETURN_CODE AddTrxMulticast(UdpTrxComponent *component, UbrTrx *trx, UDP_MULTICAST_PARAM multicastFlag)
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

STATIC RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr,
    UbrTrx * const trx, UDP_MULTICAST_PARAM multicastFlag)
{
    if (UNLIKELY(sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_ERROR("Add trx fail, the Socket is already closing or closed. fd=%d, errno=%d",
            sock == NULL ? -1 : sock->sock.fd, errno);
        return HLC_ERR;
    }
    trx->callbackArgs = &sock->sock;
    UdpTrxComponent *component = NULL;
    GetTrxComponent(sock, addr, &component);
    RETURN_CODE ret = HLC_ERR;
    if (multicastFlag == MP_IS_NOT_MULTICAST_TRX) {
        ret = AddTrxNormal(component, trx, addr);
    } else {
        ret = AddTrxMulticast(component, trx, multicastFlag);
    }
    if (ret != HLC_OK) {
        return ret;
    }
    DSB();
    ATOMIC_ADD(sock->trxTable.version, 1);
    return HLC_OK;
}

STATIC int UnicastConstructShmName(const struct sockaddr_in *localAddr, const struct sockaddr_in *remoteAddr,
    const char *remoteIpHex, const char *localIp, char *memName)
{
    /* 需要约定把内存名由小ip_大ip的形式构造，以防trx重复创建 */
    int err = -1;
    int shmNameFlag = 0;
    int64_t offset = IPV4Offset(localAddr->sin_addr.s_addr, remoteAddr->sin_addr.s_addr);
    uint16_t localPort = ntohs(localAddr->sin_port);
    uint16_t remotePort = ntohs(remoteAddr->sin_port);
    if (offset == 0) {
        shmNameFlag |= UDP_SHM_LOCAL_CONNECT;
        shmNameFlag |= (localPort < remotePort) ? UDP_SHM_LOCAL_REMOTE : UDP_SHM_REMOTE_LOCAL;
        err = ((shmNameFlag & UDP_SHM_REMOTE_LOCAL) == 0) ?
            sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%s", localIp, remoteIpHex) :
            sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%s", remoteIpHex, localIp);
    } else if (offset > 0) {
        err = sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%s", localIp, remoteIpHex);
    } else {
        shmNameFlag |= UDP_SHM_REMOTE_LOCAL;
        err = sprintf_s(memName, SHM_MAX_NAME_LEN, "%s_%s", remoteIpHex, localIp);
    }
    if (err <= 0) {
        HLC_LOG_ERROR("Failed concate localname. remoteIp = %s.", remoteIpHex);
        return -1;
    }
    return shmNameFlag;
}
 
STATIC RETURN_CODE UdpTrxConnect(UdpSocket * const udpSock, const char *remoteIpHex, const char *memName,
    UbrTrx **sockTrx, int shmNameFlag)
{
    RETURN_CODE ret = HLC_ERR;
    uint32_t isLocal = ((shmNameFlag & UDP_SHM_LOCAL_CONNECT) == 0) ? 0 : 1;
    uint32_t shmFlag = ((shmNameFlag & UDP_SHM_REMOTE_LOCAL) == 0) ? 0 : 1;
    uint32_t localReuse = ((shmNameFlag & UDP_SHM_LOCAL_REUSE) == 0) ? 0 : 1;
    uint32_t remoteReuse = ((shmNameFlag & UDP_SHM_REMOTE_REUSE) == 0) ? 0 : 1;
    UbrTrxType type = ((shmNameFlag & UDP_SHM_MULTICAST) == 0) ? UDP_TRX : UDP_QUICK_TRX; // 组播场景首次建链需快速响应
    uint32_t reuseTimes = g_hlcConfig->reuseTimes;
    if (remoteReuse == 0) {
        reuseTimes = 0;
    }
 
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
            HLC_LOG_ERROR("Copy client localTrx shared memory name failed, localName=%s, ret=%d.", connectShmName, res);
            continue;
        }
 
        if (idx == 0) {
            res = snprintf_s(listenerName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", remoteIpHex);
        } else {
            res = snprintf_s(listenerName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%u", remoteIpHex, idx);
        }
 
        if (UNLIKELY(res < 0)) {
            HLC_LOG_ERROR("Copy listener shared memory name failed, name=%s, ret=%d.", listenerName, res);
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

STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx)
{
    if (UNLIKELY(udpSock == NULL || udpSock->sock.status >= SOCKET_STATUS_CLOSING)) {
        errno = EBADF;
        HLC_LOG_ERROR("Request new connect fail, the Socket is already closing or closed. fd=%d, errno=%d",
            udpSock == NULL ? -1 : udpSock->sock.fd, errno);
        return HLC_ERR;
    }
    char remoteIpHex[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr(addr, remoteIpHex, MAX_IP_PORT_STR_LEN);

    /* 用于构造_c _s内存的共享内存名 */
    char memName[SHM_MAX_NAME_LEN] = {0};
    char localIp[MAX_IP_PORT_STR_LEN] = {0};
    SockAddr2IpHexStr(&udpSock->sock.localAddr, localIp, MAX_IP_PORT_STR_LEN);
    const struct sockaddr_in *localAddr = (const struct sockaddr_in *)&udpSock->sock.localAddr;
    const struct sockaddr_in *remoteAddr = (const struct sockaddr_in *)addr;
    int shmNameFlag = UnicastConstructShmName(localAddr, remoteAddr, remoteIpHex, localIp, memName);
    if (shmNameFlag < 0) {
        return HLC_ERR;
    }

    shmNameFlag |= IsPortReuse(udpSock, localAddr, 1) ? UDP_SHM_LOCAL_REUSE : 0;
    shmNameFlag |= IsPortReuse(udpSock, remoteAddr, 0) ? UDP_SHM_REMOTE_REUSE : 0;

    /* 当尝试connect 不存在的listener时，预期会返错而不是coredump */
    RETURN_CODE ret = UdpTrxConnect(udpSock, remoteIpHex, memName, sockTrx, shmNameFlag);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_WARN("Failed to connect server. ret=%d.", ret);
        return MPA_UDP_UBR_CONNECT_FAIL;
    }

    ret = AddTrx(udpSock, addr, *sockTrx, MP_IS_NOT_MULTICAST_TRX);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Failed to add the connection. fd=%d, ip=%s.", udpSock->sock.fd, remoteIpHex);
        UbrTrxClose(*sockTrx);
        return HLC_ERR;
    }

    return HLC_OK;
}

static RETURN_CODE CreateListener(UdpSocket * const sock)
{
    char ipStr[SHM_MAX_NAME_BUFF_LEN];
    char listenerName[SHM_MAX_NAME_BUFF_LEN];
    /* 将bind的地址转换为ip:port的字符串 */
    SockAddr2IpHexStr(&sock->sock.localAddr, ipStr, SHM_MAX_NAME_BUFF_LEN);
    UbrListener *listener = NULL;
    if (IsPortReuse(sock, ((const struct sockaddr_in*)&sock->sock.localAddr), 1)) {
        for (uint32_t i = 1; i <= g_hlcConfig->reuseTimes; i++) {
            int result = snprintf_s(listenerName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%u", ipStr, i);
            if (UNLIKELY(result < 0)) {
                HLC_LOG_ERROR("Copy listener shared memory name failed, ret=%d.", result);
                continue;
            }
            listener = UbrListenerCreate(listenerName, (const uint32_t)sock->sock.fd);
            if (listener == NULL) {
                continue;
            }
            sock->reuseIndex = i;
            break;
        }
    } else {
        listener = UbrListenerCreate(ipStr, (const uint32_t)sock->sock.fd);
    }

    if (listener == NULL) {
        HLC_LOG_ERROR("Failed to create listener for socket fd=%d.", sock->sock.fd);
        return HLC_ERR;
    }
    sock->listener = listener;

    return HLC_OK;
}

static RETURN_CODE StartAcceptTimer(UdpSocket *sock)
{
    struct itimerspec time = {
        .it_interval = {.tv_sec = 0, .tv_nsec = ACCEPT_INTERVAL_NS},
        .it_value = {.tv_sec = 0, .tv_nsec = ACCEPT_INTERVAL_NS}
    };

    int32_t timerFd = TimerStart(&time, AcceptNewConnection, (void *)sock, NULL);
    if (timerFd < 0) {
        HLC_LOG_ERROR("Failed to start accept timer. errno=%d", errno);
        return HLC_ERR;
    }
    sock->listenerTimerFd = (uint32_t)timerFd;
    return HLC_OK;
}

void *AcceptNewConnection(void *args)
{
    UdpSocket *udpSock = (UdpSocket *)args;
    RETURN_CODE ret = TryAccept(udpSock->listener, udpSock, ACCEPT_RETRY, MP_IS_NOT_MULTICAST_TRX);
    if (ret == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to accept a connection after %d tries.", ACCEPT_RETRY);
    } else if (ret == HLC_ERR) {
        HLC_LOG_ERROR("Internal error when accept a new connection");
        return NULL;
    }
    return NULL;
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
    struct itimerspec time = {
        .it_interval = {.tv_sec = 0, .tv_nsec = MULTICAST_NOTIFY_FREQ},
        .it_value = {.tv_sec = 0, .tv_nsec = MULTICAST_NOTIFY_FREQ}
    };

    uint16_t realPort = ntohs(((const struct sockaddr_in *)&sock->sock.localAddr)->sin_port);
    uint32_t portIndex = realPort - g_hlcConfig->hlcMinPort;
    uint32_t offset = ((uint32_t)ipIndex * (uint32_t)sock->trxTable.portRangeSize * MAX_NODE_NUM) +
        portIndex * MAX_NODE_NUM + g_hlcConfig->nodeLocation - 1;
    MulticastStatus *status = g_statusTable->statusTableAddr;
    status->joinedStatus[offset] = 1;

    int32_t notifierFd = TimerStart(&time, MulticastNotifyProc, addrIn, ParamFreeProc);
    if (notifierFd < 0) {
        HLC_LOG_ERROR("Failed to create notifier timer. ret=%d, errno=%d.", notifierFd, errno);
        return HLC_ERR;
    }
    sock->multicastListener[ipIndex].notifierFd = (uint32_t)notifierFd;
    return HLC_OK;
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

STATIC ssize_t FairRecvmsg(UdpSocket * const udpSocket, const struct iovec *iov, int iovcnt,
    struct sockaddr *srcAddr, socklen_t *addrLen)
{
    /* 如果socket没有被connected则尝试用公平轮转去接收消息 */
    size_t curIndex = udpSocket->rdlist.statIdx;
    ssize_t recvSize = 0;
    uint32_t cnt = 0;
    for (; recvSize <= 0; curIndex = udpSocket->rdlist.size == 0 ? 0 : (curIndex + 1) % udpSocket->rdlist.size) {
        if (UNLIKELY(udpSocket->trxTable.version != udpSocket->trxTable.lastVersion)) {
            return MPA_UDP_OLD_RDLIST;
        }

        if (udpSocket->rdlist.size == 0) {
            if (udpSocket->sock.sflag & O_NONBLOCK) {
                errno = EAGAIN;
                /* 如果非阻塞则返回负1 */
                return -1;
            }
            /* 阻塞直到有值 */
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
            HLC_LOG_ERROR("Failed to recv from trx ret:%ld", recvSize);
            return -1;
        }
        if (recvSize > 0 && srcAddr != NULL && FillUdpSrcSockAddr(srcAddr, addrLen, curComponent) != 0) {
            return -1;
        }
        if (UNLIKELY(recvSize < 0 && cnt >= udpSocket->rdlist.size && udpSocket->sock.sflag & O_NONBLOCK)) {
            /* 存在trx，但是所有trx都没数据，非阻塞模式返回 */
            errno = EAGAIN;
            return -1;
        }
    }

    udpSocket->rdlist.statIdx = (udpSocket->rdlist.statIdx + 1) % udpSocket->rdlist.size;
    return recvSize;
}

STATIC int FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen)
{
    /* 如果socket没有被connected则尝试用公平轮转去接收消息 */
    size_t curIndex = udpSocket->rdlist.statIdx;
    int recvSize = 0;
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
        if (udpSocket->rdlist.size == 0) {
            if (udpSocket->sock.sflag & O_NONBLOCK) {
                errno = EAGAIN;
                /* 如果非阻塞则返回负1 */
                return -1;
            }
            /* 阻塞直到有值 */
            continue;
        }

        UdpRdListComponent *curComponent = udpSocket->rdlist.components + curIndex;
        UbrTrx *trx = curComponent->trx;

        ++cnt;
        recvSize = UbrTrxRecv(trx, buf, (uint32_t)size);
        if (UNLIKELY(recvSize < 0 && recvSize != HLC_RETRY)) {
            HLC_LOG_ERROR("Failed to recv from trx ret:%d", recvSize);
            return -1;
        }
        if (recvSize > 0 && srcAddr != NULL && FillUdpSrcSockAddr(srcAddr, addrLen, curComponent) != 0) {
            return -1;
        }
        if (UNLIKELY(recvSize <= 0 && (cnt == udpSocket->rdlist.size) &&
            (udpSocket->sock.sflag & O_NONBLOCK))) {
            /* 存在trx，但是所有trx都没数据，非阻塞模式返回 */
            errno = EAGAIN;
            return -1;
        }
    }
    udpSocket->rdlist.statIdx = (udpSocket->rdlist.statIdx + 1) % udpSocket->rdlist.size;
    return recvSize;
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

void MulticastConnectFree(void *args)
{
    UdpConnect *connect = (UdpConnect *)args;
    FREE_PTR(connect->multicastAddr);
    FREE_PTR(connect);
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
    int shmNameFlag = connect->shmNameFlag;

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

static void UdpSocketConnectTimer(UdpSocket * const sock, const struct sockaddr *multicastAddr,
    uint32_t nodeIndex, uint32_t offset, int shmNameFlag)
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
    connect->shmNameFlag = shmNameFlag & ~UDP_SHM_MULTICAST;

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

static RETURN_CODE MulticastUbrConnect(UdpSocket * const sock, const struct sockaddr *multicastAddr,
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

    int shmNameFlag = UDP_SHM_MULTICAST;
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

static ssize_t MulticastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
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
    uint32_t portIndex = realPort - g_hlcConfig->hlcMinPort;

    const int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr,
        ((const struct sockaddr_in *)destAddr)->sin_addr.s_addr);
    if (ipRangeIndex < 0 || ipRangeIndex >= g_hlcConfig->udpMulticastIpRangeSize) {
        errno = EINVAL;
        HLC_LOG_ERROR("Multicast ip need to be in range of min_remote_multicast_ip '%s' "
            "and max_remote_multicast_ip '%s'.", g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip);
        return HLC_ERR;
    }
    uint32_t offset = ((uint32_t)ipRangeIndex * (uint32_t)sock->trxTable.portRangeSize * MAX_NODE_NUM) +
        portIndex * MAX_NODE_NUM;
    for (uint32_t nodeIndex = 0; nodeIndex < MAX_NODE_NUM; nodeIndex++) {
        if (UNLIKELY(sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING)) {
            errno = EBADF;
            HLC_LOG_ERROR("Failed to connect. sock is null or sock status is closing, fd=%d, errno=%d.",
                sock == NULL ? -1 : sock->sock.fd, errno);
            return HLC_ERR;
        }
        if (MulticastUbrConnect(sock, destAddr, nodeIndex, offset + nodeIndex) != HLC_OK) {
            continue;
        }
        UbrTrx *trx = sock->trxTable.components[portIndex][g_hlcConfig->udpRemoteIpRangeSize + (uint32_t)ipRangeIndex]
            .trxlist[nodeIndex];
        int sendSize = UbrTrxSend(trx, buf, (uint32_t)size);
        if (sendSize == HLC_RETRY) {
            errno = EAGAIN;
            HLC_LOG_ERROR_LIMIT("Failed to send message. Dataq is probably full. ret=%d, errno=%d", sendSize, errno);
            return -1;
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

void *MulticastNotifyProc(void *args)
{
    struct sockaddr_in *targetAddr = args;
    uint16_t portIndex = ntohs(targetAddr->sin_port) - (uint16_t)g_hlcConfig->hlcMinPort;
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

static void *MulticastMapProc(void *args)
{
    UNREFERENCE_PARAM(args);
    MulticastStatus *status = (MulticastStatus *)g_statusTable->statusTableAddr;
    if (g_nodeStatus == status->nodeStatus) { // 启用HLC_UDP的节点未发生变化
        return NULL;
    }

    g_nodeStatus = status->nodeStatus;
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

        MulticastStatus *mem = (MulticastStatus *)g_multicastShms[nodeLocation - 1].addr;
        mem->nodeStatus |= (1U << (g_hlcConfig->nodeLocation - 1));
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

static ssize_t UnicastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen)
{
    UNREFERENCE_PARAM(flags);
    UNREFERENCE_PARAM(addrLen);
    if (sock == NULL || sock->sock.status >= SOCKET_STATUS_CLOSING) {
        errno = EBADF;
        HLC_LOG_ERROR("Unicast send to fail ,socket is not open or is closing, fd=%d, errno=%d.",
            sock == NULL ? -1 : sock->sock.fd, errno);
        return HLC_ERR;
    }
    UbrTrx *sockTrx = NULL;

    int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minRemoteIp.addr.s_addr,
        ((const struct sockaddr_in *)destAddr)->sin_addr.s_addr);
    if (ipRangeIndex < 0 || ipRangeIndex >= g_hlcConfig->udpRemoteIpRangeSize) {
        errno = EINVAL;
        HLC_LOG_ERROR("Remote ip need to be in range of min_remote_ip '%s' and max_remote_ip '%s'.",
            g_hlcConfig->minRemoteIp.ip, g_hlcConfig->maxRemoteIp.ip);
        return -1;
    }

    RETURN_CODE ret = FindTrx(sock, destAddr, &sockTrx);
    if (UNLIKELY(ret == MPA_UDP_NO_TRX)) {
        HLC_LOG_WARN("Failed to find exist trx. Request a connection now.");
        ret = RequestNewConnection(sock, destAddr, &sockTrx);
        if (ret == MPA_UDP_UBR_CONNECT_FAIL) {
            HLC_LOG_WARN("Failed to add connection to udp socket. Package dropped. ret=%d.", ret);
            return (ssize_t)size;
        } else if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to request new connection due internal error. ret=%d.", ret);
            errno = EINVAL;
            return -1;
        }
    } else if (ret != HLC_OK) {
        HLC_LOG_ERROR("Error occured when finding trx");
        errno = EINVAL;
        return -1;
    }

    int sendSize = UbrTrxSend(sockTrx, buf, (uint32_t)size);
    if (sendSize == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to send the message. Dataq is probably full. Package dropped. ret=%d", sendSize);
        return (ssize_t) size;
    }
    if (UNLIKELY(sendSize < 0)) {
        HLC_LOG_ERROR("Failed to send the message. ret=%d", sendSize);
        return -1;
    }

    return sendSize;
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

static RETURN_CODE JoinMulticastGroup(UdpSocket * const sock, const struct ip_mreq * mreq)
{
    if (UNLIKELY(mreq == NULL || !IsValidUdpRemoteMulticastSAddr(mreq->imr_multiaddr.s_addr))) {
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

    struct sockaddr_in *addrIn = (struct sockaddr_in *)calloc(1, sizeof(struct sockaddr_in));
    if (addrIn == NULL) {
        HLC_LOG_ERROR("Failed to allocate memory for sockaddr_in.");
        return HLC_ERR;
    }
    addrIn->sin_family = AF_INET;
    addrIn->sin_addr.s_addr = mreq->imr_multiaddr.s_addr;
    addrIn->sin_port = ((struct sockaddr_in *)&sock->sock.localAddr)->sin_port;
    if (UNLIKELY(sock->sock.status < SOCKET_STATUS_BIND)) {
        HLC_LOG_ERROR("Sock fd %d is not bind", sock->sock.fd);
        FREE_PTR(addrIn);
        return HLC_ERR;
    }
    int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, addrIn->sin_addr.s_addr);
    if (UNLIKELY(sock->multicastListener[ipRangeIndex].listener != NULL)) {
        HLC_LOG_WARN("Already joined a multicast group.");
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

static RETURN_CODE LeaveMulticastGroup(UdpSocket * const sock, const struct ip_mreq * mreq)
{
    if (UNLIKELY(mreq == NULL || !IsValidUdpRemoteMulticastSAddr(mreq->imr_multiaddr.s_addr))) {
        return HLC_ERR;
    }

    struct sockaddr_in *addrIn = (struct sockaddr_in *)calloc(1, sizeof(struct sockaddr_in));
    if (addrIn == NULL) {
        HLC_LOG_ERROR("Failed to allocate memory for sockaddr_in.");
        return HLC_ERR;
    }
    addrIn->sin_family = AF_INET;
    addrIn->sin_addr.s_addr = mreq->imr_multiaddr.s_addr;
    addrIn->sin_port = ((struct sockaddr_in *)&sock->sock.localAddr)->sin_port;
    int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, addrIn->sin_addr.s_addr);
    uint16_t realPort = ntohs(addrIn->sin_port);
    uint32_t portIndex = realPort - g_hlcConfig->hlcMinPort;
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

    UdpTrxComponent *component = &sock->trxTable.components[portIndex][ipRangeIndex];
    if (component == NULL || component->trxlist == NULL) {
        return HLC_OK;
    }

    for (uint8_t trxIndex = 0; trxIndex < MAX_NODE_NUM; trxIndex++) {
        if (component->trxlist[trxIndex] == NULL) {
            continue;
        }
        UbrTrxClose(component->trxlist[trxIndex]);
        component->trxlist[trxIndex] = NULL;
    }

    return HLC_OK;
}

static RETURN_CODE GetRemoteAddrFromMemName(const char *name, const struct sockaddr *localAddr,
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

static RETURN_CODE CheckMemNameFormat(const char *name, UDP_TRX_TYPE type)
{
    if (UNLIKELY(name == NULL)) {
        HLC_LOG_ERROR("Invalid param.");
        return HLC_ERR;
    }
    uint32_t separatorCnt = 0;
    const char *p = name;
    for (; *p != '\0'; p++) {
        if (*p == '_') {
            separatorCnt++;
        }
    }
    uint32_t minSeparatorCnt = (type == UDP_TRX_TYPE_MULTICAST) ? 3 : 2;
    if (separatorCnt < minSeparatorCnt) {
        HLC_LOG_ERROR("Invalid shm name format, separator count=%u, min=%u. name:%s.",
            separatorCnt, minSeparatorCnt, name);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE GetNodeFromMemName(const char *name, uint32_t *connectNode, uint32_t *acceptNode)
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

    if (*connectNode < 1 || *acceptNode < 1 || *connectNode >= MAX_NODE_NUM || *acceptNode >= MAX_NODE_NUM) {
        HLC_LOG_ERROR("Invalid node num. connectNode=%u, acceptNode=%u.", *connectNode, *acceptNode);
        return HLC_ERR;
    }
    
    (*connectNode)--;
    (*acceptNode)--;
    return HLC_OK;
}

static RETURN_CODE GetMulticastIpFromMemName(const char *name, struct sockaddr *addr)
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

static RETURN_CODE TryAccept(UbrListener *listener, UdpSocket * const udpSock,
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

        UDP_TRX_TYPE trxType = (multicastFlag == MP_IS_NOT_MULTICAST_TRX) ?
            UDP_TRX_TYPE_NORMAL : UDP_TRX_TYPE_MULTICAST;
        ret = CheckMemNameFormat(ubrTrx->remoteShm.name, trxType);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Invalid shm name format. name=%s.", ubrTrx->remoteShm.name);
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
            HLC_LOG_ERROR("Failed to get addr from memory name. ret=%d.", ret);
            UbrTrxClose(ubrTrx);
            return HLC_ERR;
        }
        ret = AddTrx(udpSock, &remoteAddr, ubrTrx, multicastFlag);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to add trx to recv socket fd=%d.", udpSock->sock.fd);
            UbrTrxClose(ubrTrx);
            return HLC_ERR;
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

RETURN_CODE CloseUdpSocketListener(UdpSocket * const udpSocket)
{
    RETURN_CODE ret = HLC_ERR;
    if (udpSocket->listener != NULL) {
        /* 尝试删除socket中的listener */
        ret = UbrListenerDestroy(udpSocket->listener);
        while (ret == SHM_ERR_RESOURCE_ATTACHED) {
            HLC_LOG_WARN_LIMIT("Attempt to destroy listener. Some resources are still attached.");
            ret = UbrListenerDestroy(udpSocket->listener);
            usleep(LISTENER_DESTROY_RETRY_INTERVAL);
        }

        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to destroy listener. ret=%d.", ret);
        }
        udpSocket->listener = NULL;
    }

    return HLC_OK;
}

RETURN_CODE UdpSocketInEventReady(UdpSocket *udpSocket, uint32_t epEvent)
{
    if (udpSocket->listener == NULL) {
        char ipStr[SHM_MAX_NAME_BUFF_LEN];
        /* 将bind的地址转换为ip:port的字符串 */
        SockAddr2IpStr(&udpSocket->sock.localAddr, ipStr, SHM_MAX_NAME_BUFF_LEN);
        UbrListener *listener = UbrListenerCreate(ipStr, (const uint32_t)udpSocket->sock.fd);
        if (UNLIKELY(listener == NULL)) {
            HLC_LOG_ERROR_LIMIT("Failed to create listener for socket fd=%d.", udpSocket->sock.fd);
            return HLC_ERR;
        }
        udpSocket->listener = listener;
    }

    if (udpSocket->listenerTimerFd == 0) {
        if (UNLIKELY(StartAcceptTimer(udpSocket) == HLC_ERR)) {
            HLC_LOG_ERROR("Failed to start accept timer for socket fd=%d.", udpSocket->sock.fd);
            return HLC_ERR;
        }
    }

    /* 先将epoll的rdlist更新到最新 */
    uint64_t curVersion = udpSocket->trxTable.version;
    if (curVersion != udpSocket->trxTable.epollLastVersion) {
        RETURN_CODE ret = ConstructRdList(udpSocket, RD_EPOLL);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to construct epoll's rdlist. ret=%d.", ret);
            return HLC_ERR;
        }
        udpSocket->trxTable.epollLastVersion = curVersion;
    }

    for (uint32_t i = 0; i < udpSocket->epollRdList.size; i++) {
        if (IsUbrTrxReadable(udpSocket->epollRdList.components[i].trx, epEvent) == HLC_OK) {
            return HLC_OK;
        }
    }
    return MPA_MUXER_NOT_READY;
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

    // 按照实际申请
    // UBS模式下在拼接表名前先确保UBS已就绪，nodeLocation会被ubsmem_local_nid_query覆盖为正确的本地nid
    if (EnsureUbsReadyBeforeStatusTable() != HLC_OK) {
        FREE_PTR(g_statusTable);
        ReleaseFileLock(lockFd);
        return HLC_ERR;
    }
    SHM shm = {NULL, GetMulticastStatusTableShmSize(), 0, "", 0};
    int ret = sprintf_s(shm.name, SHM_MAX_NAME_LEN, "%s_%s_%u", SHM_NAME_PREFIX, MULTICAST_STATUS_TABLE_NAME,
                        g_hlcConfig->nodeLocation);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to construct status table's shm name. ret = %d", ret);
        FREE_PTR(g_statusTable);
        ReleaseFileLock(lockFd);
        return HLC_ERR;
    }

    RETURN_CODE retCode = ShmLocalCalloc(&shm);
    if (retCode == SHM_ERR_EXIST) {
        HLC_LOG_WARN_LIMIT("The memory status table is already exists.");
        retCode = ShmLocalMmap(&shm, PROT_READ | PROT_WRITE);
        if (retCode != HLC_OK) {
            HLC_LOG_ERROR("Failed to mmap local shm. ret=%d", retCode);
            FREE_PTR(g_statusTable);
            ReleaseFileLock(lockFd);
            return retCode;
        }
    }

    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to calloc local shm. ret=%d", retCode);
        FREE_PTR(g_statusTable);
        ReleaseFileLock(lockFd);
        return HLC_ERR;
    }

    g_statusTable->statusTableAddr = (MulticastStatus *)shm.addr;
    g_statusTable->len = shm.len;
    ReleaseFileLock(lockFd);
    return HLC_OK;
}

void DestroyMulticastStatusTable(void)
{
    FREE_PTR(g_reuseports);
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

static RETURN_CODE MulticastNotifyNode(uint32_t nodeLocation, uint32_t mulRangeIndex, uint32_t portIndex)
{
    if (g_multicastShms[nodeLocation - 1].addr == NULL) {
        return HLC_ERR;
    }

    MulticastStatus *mem = (MulticastStatus *)g_multicastShms[nodeLocation - 1].addr;
    uint64_t offset = (mulRangeIndex * (g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1) * MAX_NODE_NUM) +
        portIndex * MAX_NODE_NUM + g_hlcConfig->nodeLocation - 1;
    mem->joinedStatus[offset] = 1;

    return HLC_OK;
}

STATIC INLINE RETURN_CODE CheckJoinedStatus(const UdpSocket *sock, uint32_t nodeIndex, uint32_t offset)
{
    UNREFERENCE_PARAM(sock);
    UNREFERENCE_PARAM(nodeIndex);
    MulticastStatus *status = g_statusTable->statusTableAddr;
    return status->joinedStatus[offset] == 0 ? MPA_UDP_STATUS_NOT_JOINED : HLC_OK;
}

RETURN_CODE AfterUdpSocketClose(const char *shmName, Socket *socket)
{
    UdpSocket *udpSocket = NULL;

    if (UNLIKELY(socket == NULL || socket->status >= SOCKET_STATUS_CLOSING)) { // 主动close时后，socket此时已释放
        HLC_LOG_ERROR("Sock is null or closing, fd=%d.", socket == NULL ? -1 : socket->fd);
        return HLC_OK;
    }

    udpSocket = GET_UDP_SOCKET(socket);
    struct sockaddr remoteAddr = {0};
    UDP_TRX_TYPE type = ShmType(shmName);
    int32_t ret;
    if (type == UDP_TRX_TYPE_MULTICAST) {
        ret = GetMulticastIpFromMemName(shmName, &remoteAddr);
    } else {
        ret = GetRemoteAddrFromMemName(shmName, &udpSocket->sock.localAddr, &remoteAddr, type);
    }

    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to get addr from mem name. name=%s, type=%d, ret=%d.", shmName, type, ret);
        return HLC_ERR;
    }

    UdpTrxComponent *component = NULL;
    GetTrxComponent(udpSocket, &remoteAddr, &component);
    size_t size = component->type == UDP_TRX_TYPE_MULTICAST ? MAX_NODE_NUM : 1;
    UbrTrx **trxList = component->trxlist;

    if (size == 1) {
        component->trxlist = NULL;
        FREE_PTR(trxList);
    } else {
        uint32_t connectNode = 0;
        uint32_t acceptNode = 0;
        if (GetNodeFromMemName(shmName, &connectNode, &acceptNode) != HLC_OK) {
            return HLC_ERR;
        }
        
        if (trxList[acceptNode] != NULL) {
            uint64_t offset = GetMulticastAddrOffset(udpSocket, (const struct sockaddr_in *)&remoteAddr, acceptNode);
            udpSocket->multitConnect[offset].connectedStatus = UDP_MULTI_CONNECTING;
        }
        trxList[connectNode] = NULL;
        trxList[acceptNode] = NULL;
    }
    ATOMIC_ADD(udpSocket->trxTable.version, 1);
    return HLC_OK;
}

STATIC bool IsPortReuse(UdpSocket * const sock, const struct sockaddr_in *addr, bool isLocal)
{
    if (g_reuseports == NULL || sock == NULL || addr == NULL) {
        return false;
    }
    bool reuseFlag = true; // 对于远端port，均视为开启reuse
    if (isLocal) {
        reuseFlag = sock->sock.reuseFlag;
    }
    uint32_t portIndex = ntohs(addr->sin_port) - g_hlcConfig->hlcMinPort;
    return (g_reuseports[portIndex] == 1) && reuseFlag;
}