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
#include "ubr_trx.h"
#include "ip_utils.h"
#include "ubr_listener.h"
#include "timer_mgr.h"
#include "udp_utils.h"
#include "port_mgr.h"
#include "udp_mgr.h"

MulticastStatusTable *g_statusTable = NULL;

static RETURN_CODE InitUdpSocketRdList(UdpTrxRdlist *rdlist)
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

static void DestoryUdpSocketRdlist(UdpTrxRdlist *rdlist)
{
    if (rdlist == NULL) {
        return; // 不需要清理
    }

    rdlist->statIdx = 0;
    rdlist->size = 0;
    if (rdlist->components == NULL) {
        return;
    }

    UdpRdListComponent *components = rdlist->components;
    rdlist->components = NULL;
    FREE_PTR(components); // 直接清理，不需要关心trx*的释放
}

static RETURN_CODE InitUdpSocketTrxTable(UdpTrxTable *trxTable)
{
    if (trxTable == NULL) {
        HLC_LOG_ERROR("Input udp trx table ptr is NULL.");
        return HLC_ERR;
    }

    // 获取port大小
    size_t portRangeSize = (size_t)(g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort);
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

    for (int i = 0; i < portBitmapSize; i++) {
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
            continue; // 未申请的则跳过
        }
        for (size_t j = 0; j < ipAddrRangeSize; i++) {
            // clear single component
            UdpTrxComponent *component = &components[i][j];
            size_t size = component->type == UDP_TRX_TYPE_MULTICAST ? 8 : 1;
            UbrTrx **trxList = component->trxlist;
            component->trxlist = NULL;

            // clear single component's trxList
            CloseUdpTrxTableList(component->trxlist, size);
            FREE_PTR(trxList);
        }
        FREE_PTR(components[i]); // free and setnull for components[i]
    } // components 在外部释放
}

static void DestoryUdpSocketTrxTable(UdpTrxTable *trxTable)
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

static RETURN_CODE UdpAutoBind(UdpSocket *sock)
{
    uint16_t port = 0;
    RETURN_CODE retCode = GetAvailablePort(&port, SOCKET_TYPE_UDP);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to get a port num. ret=%d.", retCode);
        return retCode;
    }

    struct sockaddr_in *addrIn = (struct sockaddr_in*)&sock->sock.localAddr;

    // 设置ip
    if (inet_pton(AF_INET, g_hlcConfig->ip, &addrIn->sin_addr) != 1) {
        HLC_LOG_ERROR("Failed to set ip to udp socket localaddr.");
        return HLC_ERR;
    }
    addrIn->sin_port = htons(port);
    addrIn->sin_family = AF_INET;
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

    RETURN_CODE ret;
    /* UDP Socket字段赋值 */
    if ((ret = InitUdpSocketRdList(&sock->rdlist)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to Init udp socket rdlist.");
        return HLC_ERR;
    }

    if ((ret = InitUdpSocketTrxTable(&sock->trxTable)) != HLC_OK) {
        HLC_LOG_ERROR("Failed to Init udp socket trxTable.");
        return HLC_ERR;
    }

    if ((ret = CreateMulticastStatusTable()) != HLC_OK) {
        HLC_LOG_ERROR("Failed to create multicast status table. ret=%d", ret);
        return ret;
    }

    // 提前bind一个端口，避免send/recv等流程进行判断
    ret = UdpAutoBind(sock);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to auto bind ip+port. ret=%d.", ret);
        FREE_PTR(sock);
        return ret;
    }

    return HLC_OK;
}

// 释放UdpSocket内部数据结构
static void DestoryUdpSocket(UdpSocket *sock)
{
    if (sock == NULL) {
        return;
    }

    // 释放rdlist, rdlist为成员不需要释放
    DestoryUdpSocketRdlist(&sock->rdlist);
    // 释放TrxTable, trxTable为成员不需要释放
    DestoryUdpSocketTrxTable(&sock->trxTable);
    // 尝试销毁组播表
    DestroyMulticastStatusTable();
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
        DestoryUdpSocket(sock);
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
    errno_t err = memcpy_s(&udpSock->sock.remoteAddr, sizeof(udpSock->sock.remoteAddr), addr, addrLen);
    if (UNLIKELY(err != EOK)) {
        HLC_LOG_ERROR("Failed to store addr to remote addr. errno=%d.", err);
        return HLC_ERR;
    }
    udpSock->sock.remoteAddrLen = addrLen;
    udpSock->connectedAddrSet = 1;
    return HLC_OK;
}

/*
 * 首次发送需要同步完成建链
 */
ssize_t UdpSocketSend(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags)
{
    UNREFERENCE_PARAM(flags);

    return UdpSocketSendTo(udpSock, buf, size, flags, NULL, 0);
}

ssize_t UdpSocketSendTo(UdpSocket *udpSock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen)
{
    if (udpSock == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket.");
        return -1;
    }

    if (destAddr == NULL && udpSock->connectedAddrSet == 0) {
        /* 没有有效地址 */
        errno = EDESTADDRREQ; /* Destination address required */
        HLC_LOG_ERROR("Destination required.");
        return -1;
    }

    RETURN_CODE ret = AutoBind(udpSock);
    if (ret != HLC_OK) {
        return -1;
    }

    UbrTrx *sockTrx = NULL;

    /* 发送时只需根据ip(name)寻找trx，如无以往链接，则尝试建链 */
    /* 优先采用参数作为地址，其次尝试使用connect后的地址 */
    const struct sockaddr *queryKey = (destAddr == NULL ? &udpSock->sock.remoteAddr : destAddr);
    if (IsMulticastAddr(queryKey)) {
        return MutilcastSendto(udpSock, buf, size, flags, queryKey, addrLen);
    }

    ret = FindTrx(udpSock, queryKey, &sockTrx);
    if (UNLIKELY(ret == MPA_UDP_NO_TRX)) {
        HLC_LOG_WARN("Failed to find exist trx. Request a connection now.");
        ret = RequestNewConnection(udpSock, queryKey, &sockTrx);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to add connection to udp socket.");
            errno = EINVAL;
            return -1;
        }
    } else if (ret != HLC_OK) {
        HLC_LOG_ERROR("Error occured when finding trx");
        return -1;
    }

    int sendSize = UbrTrxSend(sockTrx, buf, (uint32_t)size);
    if (sendSize == HLC_RETRY) {
        HLC_LOG_ERROR_LIMIT("Failed to send the message. Dataq is probably full. ret=%d", sendSize);
        errno = EAGAIN;
        return -1;
    }
    if (UNLIKELY(sendSize < 0)) {
        HLC_LOG_ERROR("Failed to send the message. ret=%d", sendSize);
        return -1;
    }

    return sendSize;
}

ssize_t UdpSocketRecv(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag)
{
    UNREFERENCE_PARAM(flag);

    return UdpSocketRecvfrom(udpSocket, buf, size, flag, NULL, 0);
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
    RETURN_CODE ret = AutoBind(udpSocket);
    if (ret != HLC_OK) {
        return -1;
    }
    ret = HLC_ERR;
    if (UNLIKELY(udpSocket->listener == NULL)) {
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

    while (UNLIKELY(udpSocket->trxList == NULL)) {
        /*  还未进行第一次建链，无法接收消息 */
        HLC_LOG_WARN_LIMIT("There is no connection is sockect fd=%d.", udpSocket->sock.fd);
    }

    if (UNLIKELY(udpSocket->firstQueryNode == NULL)) {
        /* 刚初始化为null */
        udpSocket->firstQueryNode = udpSocket->trxList;
    }

    /* 如果socket已被connected则直接尝试接收connect地址的消息，忽略其他消息。 */
    if (udpSocket->connectedAddrSet) {
        return RecvFromConnectAddr(udpSocket, buf, size, srcAddr, addrLen);
    }

    int recvSize = FairRecv(udpSocket, buf, size, srcAddr, addrLen);
    if (recvSize < 0) {
        HLC_LOG_ERROR("UbrTrx failed to receive message.");
        return -1;
    }
    return recvSize;
}

RETURN_CODE UdpSetSockOpt(UdpSocket *udpSocket, int level, int optionName,
    const void *optionValue, socklen_t optionLen)
{
    UNREFERENCE_PARAM(optionLen);
    UNREFERENCE_PARAM(level);

    RETURN_CODE ret = AutoBind(udpSocket);
    if (ret != HLC_OK) {
        return -1;
    }

    /* 目前只支持组播相关配置，加入组播域和退出组播域 */
    /* 上层需保证optioname的正确性 */
    if (optionName == IP_DROP_MEMBERSHIP) {
        ret = LeaveMulticastGroup(udpSocket);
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
    }
    return HLC_OK;
}

RETURN_CODE UdpClose(UdpSocket *const udpSocket)
{
    uint64_t startT = LatencyStart();
    if (udpSocket->sock.status >= SOCKET_STATUS_CLOSING) {
        HLC_LOG_WARN("The Socket is already closing or closed.");
        return HLC_OK;
    }

    udpSocket->sock.status = SOCKET_STATUS_CLOSING;
    RETURN_CODE res = HLC_OK;
    // 删除timer
    // 待添加删除timer
    // 删除UdpSocket内部资源: rdlist, trxTable, MulticastTable
    DestoryUdpSocket(udpSocket);

    RETURN_CODE ret = CloseUdpSocketListener(udpSocket);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to cleanup udp socket listeners.");
        res = HLC_ERR;
    }

    udpSocket->sock.status = SOCKET_STATUS_CLOSED;
    LatencyEnd((uint32_t)udpSocket->sock.fd, UDP_CLOSE_LATENCY, startT);
    PrintfCloseDelay((uint32_t)udpSocket->sock.fd, UDP_CLOSE_LATENCY);
    return res;
}

STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr)
{
    UbrTrxLinkNode *curNode = udpSock->trxList;
    do {
        if (UNLIKELY(curNode == NULL)) {
            /* trx 环形链表还未初始化 */
            HLC_LOG_WARN("TRX list not initialized yet.");
            break;
        }
        if (curNode->isMulticast) {
            curNode = curNode->next;
            continue;
        }
        if (SockAddrCmp(&curNode->remoteAddr, addr) == 1) {
            *trxPtr = curNode->ubr;
            return HLC_OK;
        }

        curNode = curNode->next;
    } while (curNode != NULL && curNode != udpSock->trxList);

    return MPA_UDP_NO_TRX;
}

STATIC RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr,
    UbrTrx * const trx, uint32_t isMulticast)
{
    W_LOCK_GUARD(sock->trxListRWLock);
    if (UNLIKELY(sock->tail == NULL)) {
        /* 环形链表还未初始化 */
        sock->trxList = (UbrTrxLinkNode *)malloc(sizeof(UbrTrxLinkNode));
        if (UNLIKELY(sock->trxList == NULL)) {
            HLC_LOG_ERROR("Failed to malloc trx list node.");
            return HLC_ERR;
        }
        sock->tail = sock->trxList;
    } else {
        sock->tail->next = (UbrTrxLinkNode *)malloc(sizeof(UbrTrxLinkNode));
        if (UNLIKELY(sock->tail->next == NULL)) {
            HLC_LOG_ERROR("Failed to malloc trx next node.");
            return HLC_ERR;
        }
        sock->tail = sock->tail->next;
    }
    sock->tail->next = sock->trxList;

    errno_t err = memcpy_s(&sock->tail->remoteAddr, sizeof(sock->tail->remoteAddr), addr, sizeof(*addr));
    if (UNLIKELY(err != EOK)) {
        HLC_LOG_ERROR("Failed to copy addr. errno=%d.", err);
        return HLC_ERR;
    }
    sock->tail->ubr = trx;
    sock->tail->isMulticast = isMulticast;

    sock->listSize += 1;
    return HLC_OK;
}

STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx)
{
    char remoteIp [MAX_IP_PORT_STR_LEN];
    /* 将sockaddr 转变为 ip:port结构的string */
    SockAddr2IpStr(addr, remoteIp, MAX_IP_PORT_STR_LEN);
    char remoteIpHex[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr(addr, remoteIpHex, MAX_IP_PORT_STR_LEN);
    char localName [SHM_MAX_NAME_LEN] = {0};
    char localIp[MAX_IP_PORT_STR_LEN] = {0};
    SockAddr2IpHexStr(&udpSock->sock.localAddr, localIp, MAX_IP_PORT_STR_LEN);
    int err = sprintf_s(localName, SHM_MAX_NAME_LEN, "%s_%s", localIp, remoteIpHex);
    if (err <= 0) {
        HLC_LOG_ERROR("Failed concate localname. remoteIp = %s.", remoteIp);
        return HLC_ERR;
    }
    int retry = 0;
    while (retry++ < CONNECT_RETRY) {
        /* 当尝试connect 不存在的listener时，预期会返错而不是coredump */
        RETURN_CODE ret = UbrTrxConnect(remoteIp, localName, (uint32_t)udpSock->sock.fd, sockTrx, UDP_TRX);
        if (UNLIKELY(ret != HLC_OK)) {
            HLC_LOG_WARN("Failed to connect server. retry=%d, ret=%d.", retry, ret);
            continue;
        }
        ret = AddTrx(udpSock, addr, *sockTrx, 0);
        if (UNLIKELY(ret != HLC_OK)) {
            HLC_LOG_ERROR("Failed to add the connection. fd=%d, ip=%s.", udpSock->sock.fd, remoteIp);
            return HLC_ERR;
        }
        break;
    }

    if (retry > CONNECT_RETRY) {
        HLC_LOG_WARN_LIMIT("Exceed max connect retry. retry=%d.", retry);
        return HLC_ERR;
    }

    return HLC_OK;
}

static RETURN_CODE CreateListener(UdpSocket * const sock)
{
    char ipStr[SHM_MAX_NAME_BUFF_LEN];
    /* 将bind的地址转换为ip:port的字符串 */
    SockAddr2IpStr(&sock->sock.localAddr, ipStr, SHM_MAX_NAME_BUFF_LEN);
    UbrListener *listener = UbrListenerCreate(ipStr, (const uint32_t)sock->sock.fd);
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

    int32_t timerFd = TimerStart(&time, AcceptNewConnection, (void *)sock);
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
    RETURN_CODE ret = TryAccept(udpSock->listener, udpSock, ACCEPT_RETRY, 0);
    if (ret == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to accept a connection after %d tries.", ACCEPT_RETRY);
    } else if (ret == HLC_ERR) {
        HLC_LOG_ERROR("Internal error when accept a new connection");
        return NULL;
    }

    if (udpSock->multicastListener != NULL) {
        ret = TryAccept(udpSock->multicastListener, udpSock, ACCEPT_RETRY, 1);
        if (ret == HLC_RETRY) {
            HLC_LOG_WARN_LIMIT("Failed to accept a connection after %d tries.", ACCEPT_RETRY);
        } else if (ret == HLC_ERR) {
            HLC_LOG_ERROR("Internal error when accept a new connection");
            return NULL;
        }
    }
    return NULL;
}

static int RecvFromConnectAddr(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen)
{
    UbrTrx *trx = NULL;
    RETURN_CODE ret = FindTrx(udpSocket, &udpSocket->sock.remoteAddr, &trx);
    if (ret != HLC_OK) {
        HLC_LOG_WARN_LIMIT("Failed to find trx with connected addr.");
        return 0;
    }
    int recvSize = UbrTrxRecvBlockMode(trx, buf, (uint32_t)size);
    if (recvSize < 0) {
        HLC_LOG_ERROR("Failed to recv from trx. ret=%d", recvSize);
        return 0;
    }
    if (srcAddr != NULL) {
        errno_t err = memcpy_s(srcAddr, sizeof(*srcAddr),
            &udpSocket->sock.remoteAddr, sizeof(udpSocket->sock.remoteAddr));
        if (err != EOK) {
            HLC_LOG_ERROR("Failed to fill src sockaddr. errno=%d.", err);
            return -1;
        }
    }
    if (addrLen != NULL) {
        *addrLen = (socklen_t)sizeof(*srcAddr);
    }
    return recvSize;
}

STATIC int FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen)
{
    R_LOCK_GUARD(udpSocket->trxListRWLock);
    /* 如果socket没有被connected则尝试用公平轮转去接收消息 */
    UbrTrxLinkNode *cur = udpSocket->firstQueryNode;
    int recvSize = 0;
    do {
        UbrTrx *trx = cur->ubr;
        recvSize = UbrTrxRecv(trx, buf, (uint32_t)size);
        if (UNLIKELY(recvSize < 0 && recvSize != HLC_RETRY)) {
            HLC_LOG_ERROR("Failed to recv from trx ret:%d", recvSize);
            return -1;
        }
        if (recvSize > 0 && srcAddr != NULL) {
            errno_t err = memcpy_s(srcAddr, sizeof(struct sockaddr), &cur->remoteAddr, sizeof(cur->remoteAddr));
            if (err != EOK) {
                HLC_LOG_ERROR("Failed to fill src sockaddr. errno=%d.", err);
                return -1;
            }
            ((struct sockaddr_in *)srcAddr)->sin_family = AF_INET;

            if (addrLen != NULL) {
                *addrLen = (socklen_t)sizeof(*srcAddr);
            }
        }
        cur = cur->next;
        if (UNLIKELY(cur == udpSocket->firstQueryNode && recvSize <=0)) {
            /* 当轮询一圈list后还没有数据时，需短暂释放一下读锁，提供一个写trx的时间窗口， 否则将死锁 */
            pthread_rwlock_unlock(&udpSocket->trxListRWLock);
            pthread_rwlock_rdlock(&udpSocket->trxListRWLock);
        }
    } while (recvSize <= 0); // 阻塞收到为止

    udpSocket->firstQueryNode = udpSocket->firstQueryNode->next;
    if (recvSize == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Nothing to recv.");
        return 0;
    }
    return recvSize;
}

STATIC RETURN_CODE InitMulticastTrxTable(UdpSocket * const sock)
{
    uint32_t totalPortNum = g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort;
    sock->multicastTrxTable = (UbrTrx **)calloc(totalPortNum, sizeof(UbrTrx *));
    if (sock->multicastTrxTable == NULL) {
        HLC_LOG_ERROR("Failed to alloc port pointer space. errno=%d.", errno);
        return HLC_ERR;
    }

    /* 初始化table里port指针指向的trx数组 */
    for (uint32_t port = 0; port < totalPortNum; port++) {
        sock->multicastTrxTable[port] = (UbrTrx *)calloc(MAX_NODE_NUM, sizeof(UbrTrx));
        if (sock->multicastTrxTable[port] == NULL) {
            HLC_LOG_ERROR("Failed to alloc trx array. errno=%d.", errno);
            DestroyMulticastTrxTable(sock);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

static RETURN_CODE AddMulticastTrx(UdpSocket * const sock, const uint32_t realPort, const uint32_t remoteNode,
    const UbrTrx * const trx)
{
    uint32_t index = realPort - g_hlcConfig->hlcMinPort;
    errno_t err = memcpy_s(sock->multicastTrxTable[index] + remoteNode, sizeof(UbrTrx), trx, sizeof(UbrTrx));
    if (err != EOK) {
        HLC_LOG_ERROR("Failed to assign trx value to table. index=%d, remoteNode=%d, errno=%d.",
            realPort, remoteNode, err);
        return err;
    }
    return HLC_OK;
}

static void DestroyMulticastTrxTable(UdpSocket * const sock)
{
    if (sock->multicastTrxTable == NULL) {
        HLC_LOG_INFO("Multicast Table is already destoryed.");
        return;
    }

    uint32_t totalPortNum = g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort;
    for (uint32_t port = 0; port < totalPortNum; port++) {
        if (sock->multicastTrxTable[port] == NULL) {
            continue;
        }

        FREE_PTR(sock->multicastTrxTable[port]);
    }
    FREE_PTR(sock->multicastTrxTable);
}

static RETURN_CODE MulticastUbrConnect(UdpSocket * const sock, const struct sockaddr *multicastAddr)
{
    uint16_t remoteRealPort = ntohs(((const struct sockaddr_in *)multicastAddr)->sin_port);
    char remoteIp[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr(multicastAddr, remoteIp, MAX_IP_PORT_STR_LEN);
    char localIp[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr(&sock->sock.localAddr, localIp, MAX_IP_PORT_STR_LEN);
    UbrTrx *ubrTrx = NULL;
    int successFlag = 0;
    for (uint32_t node = 0; node < MAX_NODE_NUM; node++) {
        RETURN_CODE retCode = CheckJoinedStatus(node, remoteRealPort);
        if (retCode != HLC_OK) {
            continue;
        }

        char remoteName[SHM_MAX_NAME_LEN];
        int ret = sprintf_s(remoteName, SHM_MAX_NAME_LEN, "%s_%u", remoteIp, node);
        if (ret <= 0) {
            HLC_LOG_ERROR("Failed concate remoteName. err=%d", ret);
            return HLC_ERR;
        }

        char localName[SHM_MAX_NAME_LEN];
        ret = sprintf_s(localName, SHM_MAX_NAME_LEN, "%s_%s_%u", localIp, remoteName, node);
        if (ret <= 0) {
            HLC_LOG_ERROR("Failed concate localname. err=%d", ret);
            return HLC_ERR;
        }

        int retry = 0;
        retCode = HLC_ERR;
        do {
            retCode = UbrTrxConnect(remoteName, localName, (uint32_t)sock->sock.fd, &ubrTrx, UDP_TRX);
            if (retCode != HLC_OK && retCode != HLC_RETRY) {
                HLC_LOG_WARN("Failed to connect listener:%s.", remoteName);
                break;
            }
        } while (retry++ < CONNECT_RETRY && retCode == HLC_RETRY);
        if (retCode != HLC_OK && retCode != HLC_RETRY) {
            continue;
        }

        retCode = AddMulticastTrx(sock, remoteRealPort, node, ubrTrx);
        if (retCode != HLC_OK) {
            HLC_LOG_ERROR("Failed to add trx to container. rc=%d.", retCode);
            continue;
        }

        uint32_t offset = MAX_NODE_NUM * (remoteRealPort - g_hlcConfig->hlcMinPort) *
            MULTICAST_TABLE_SLOT_SIZE_IN_BYTE + node;
        *(g_statusTable->statusTableAddr + offset) = CONNECTED;
        successFlag = 1;
    }

    errno = successFlag == 1 ? EOK : EAGAIN;
    return successFlag == 1 ? HLC_OK : HLC_RETRY;
}

static ssize_t MutilcastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen)
{
    UNREFERENCE_PARAM(flags);
    UNREFERENCE_PARAM(addrLen);
    RETURN_CODE ret = MulticastUbrConnect(sock, destAddr);
    if (ret == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("No node available yet.");
    } else if (ret != HLC_OK) {
        HLC_LOG_ERROR("Internal error. rc=%d.", ret);
        return -1;
    }
    int successFlag = 0;
    int successSendSize = 0;
    uint16_t realPort = ntohs(((const struct sockaddr_in *)destAddr)->sin_port);
    uint32_t portIndex = realPort - g_hlcConfig->hlcMinPort;
    for (uint32_t node = 0; node < MAX_NODE_NUM; node++) {
        if (CheckConnectedStatus(node, realPort) != HLC_OK) {
            continue;
        }
        UbrTrx *trx = &sock->multicastTrxTable[portIndex][node];
        int sendSize = UbrTrxSend(trx, buf, (uint32_t)size);
        if (sendSize == HLC_RETRY) {
            HLC_LOG_ERROR_LIMIT("Failed to send the message. Dataq is probably full. ret=%d", sendSize);
            errno = EAGAIN;
            return -1;
        }

        if (sendSize < 0) {
            HLC_LOG_ERROR("Failed to send. ubrId=%d ret=%d.", trx->ubrId, sendSize);
            continue;
        }
        successFlag = 1;
        successSendSize = sendSize;
    }

    return successFlag == 0 ? -1 : successSendSize;
}

static RETURN_CODE JoinMulticastGroup(UdpSocket * const sock, const struct ip_mreq * mreq)
{
    if (UNLIKELY(sock->multicastListener != NULL)) {
        HLC_LOG_WARN("Already joined a multicast group.");
        return HLC_OK;
    }

    struct sockaddr_in addrIn;
    addrIn.sin_family = AF_INET;
    addrIn.sin_addr.s_addr = mreq->imr_multiaddr.s_addr;
    addrIn.sin_port = ((struct sockaddr_in *)&sock->sock.localAddr)->sin_port;

    char multicastIpStr[MAX_IP_PORT_STR_LEN];
    SockAddr2IpHexStr((struct sockaddr *)&addrIn, multicastIpStr, MAX_IP_PORT_STR_LEN);

    char listenerName[SHM_MAX_NAME_LEN];
    int ret = sprintf_s(listenerName, SHM_MAX_NAME_LEN, "%s_%u", multicastIpStr, g_hlcConfig->nodeLocation);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to construct multicast listener name.");
        return HLC_ERR;
    }

    UbrListener *listener = UbrListenerCreate(listenerName, (uint32_t)sock->sock.fd);
    if (listener == NULL) {
        HLC_LOG_ERROR("Failed to create multicast listener.");
        return HLC_ERR;
    }

    sock->multicastListener = listener;

    for (uint32_t node = 0; node < MAX_NODE_NUM; node++) {
        if (node == g_hlcConfig->nodeLocation) {
            continue;
        }
        RETURN_CODE retCode = MulticastNotifyNode(node, ntohs(addrIn.sin_port));
        if (retCode != HLC_OK) {
            continue;
        }
    }

    return HLC_OK;
}
static RETURN_CODE LeaveMulticastGroup(UdpSocket * const sock)
{
    UNREFERENCE_PARAM(sock);
    return HLC_OK;
}
static RETURN_CODE TryAccept(UbrListener *listener, UdpSocket * const udpSock,
    uint32_t maxTry, uint32_t isMulticast)
{
    UbrTrx *ubrTrx = NULL;
    uint32_t retry = 0;
    while (retry++ < maxTry) {
        RETURN_CODE ret = UbrListenerAccept(listener, (uint32_t)udpSock->sock.fd, &ubrTrx, UDP_TRX);
        if (ret != HLC_OK) {
            HLC_LOG_WARN_LIMIT("Failed to accept a connection.");
            continue;
        }
        char nameBuf [SHM_MAX_NAME_BUFF_LEN];
        errno_t err = memcpy_s(nameBuf, SHM_MAX_NAME_BUFF_LEN,
            ubrTrx->remoteShm.name + SHM_NAME_PREFIX_LENGTH, SHM_MAX_NAME_BUFF_LEN - SHM_NAME_PREFIX_LENGTH);
        if (err != EOK) {
            HLC_LOG_ERROR("Failed to copy remote name. name=%s.", ubrTrx->remoteShm.name);
            return HLC_ERR;
        }

        char *delimiter = strchr(nameBuf, '_');
        if (delimiter != NULL) {
            *delimiter = '\0';
        }
        struct sockaddr remoteAddr;
        ret = IpHexStr2SockAddr(nameBuf, &remoteAddr);
        if (UNLIKELY(ret != HLC_OK)) {
            HLC_LOG_ERROR("Failed to conver ip str to addr");
            return ret;
        }

        ret = AddTrx(udpSock, &remoteAddr, ubrTrx, isMulticast);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to add trx to recv socket fd=%d.", udpSock->sock.fd);
            return HLC_ERR;
        }
        break;
    }
    if (retry > ACCEPT_RETRY) {
        HLC_LOG_WARN_LIMIT("Failed to accept a connection after %d retries.", retry);
        return HLC_RETRY;
    }
    return HLC_OK;
}

static RETURN_CODE CloseUdpSocketListener(UdpSocket * const udpSocket)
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

    if (udpSocket->multicastListener != NULL) {
        /* 尝试删除socket中的multicastlistener */
        ret = UbrListenerDestroy(udpSocket->multicastListener);
        while (ret == SHM_ERR_RESOURCE_ATTACHED) {
            HLC_LOG_WARN_LIMIT("Attempt to destroy listener. Some resources are still attached.");
            ret = UbrListenerDestroy(udpSocket->multicastListener);
            usleep(LISTENER_DESTROY_RETRY_INTERVAL);
        }

        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to destroy listener. ret=%d.", ret);
        }
        udpSocket->multicastListener = NULL;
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

    if (udpSocket->connectedAddrSet) {
        UbrTrx *trx = NULL;
        if (UNLIKELY(FindTrx(udpSocket, &udpSocket->sock.remoteAddr, &trx) != HLC_OK)) {
            HLC_LOG_WARN_LIMIT("Failed to find trx with connected addr for socket fd=%d.", udpSocket->sock.fd);
            return MPA_MUXER_NOT_READY;
        }
        if (IsUbrTrxReadable(trx, epEvent) == HLC_OK) {
            return HLC_OK;
        }
        return MPA_MUXER_NOT_READY;
    }

    UbrTrxLinkNode *headNode = udpSocket->trxList;
    UbrTrxLinkNode *curNode = udpSocket->trxList;
    if (curNode == NULL) {
        return MPA_MUXER_NOT_READY;
    }
    do {
        if (IsUbrTrxReadable(curNode->ubr, epEvent) == HLC_OK) {
            return HLC_OK;
        }
        curNode = curNode->next;
    } while (curNode != headNode);
    return MPA_MUXER_NOT_READY;
}

static size_t GetMulticastStatusTableShmSize(void)
{
    size_t requiredMemory = (g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort) * MAX_NODE_NUM *
        g_hlcConfig->udpMulticastIpRangeSize * (sizeof(MulticastStatus));
    size_t requiredBlock = (requiredMemory + SHM_ALLOC_UNIT_SIZE - 1) / SHM_ALLOC_UNIT_SIZE;
    return requiredBlock * SHM_ALLOC_UNIT_SIZE;
}

RETURN_CODE CreateMulticastStatusTable(void)
{
    sem_t *sem = sem_open(UDP_SOCKET_CREATE_SEM, O_CREAT, UDP_SOCKET_CREATE_SEM_PER, 1);
    if (sem == SEM_FAILED) {
        HLC_LOG_ERROR("Failed to open a semaphore with name: %s, errno=%d.", UDP_SOCKET_CREATE_SEM, errno);
        return HLC_ERR;
    }
    SEMAPHORE_WAIT_GUARD_WITH_CLOSE(sem);
    if (g_statusTable != NULL) {
        HLC_LOG_INFO("The multicast status table should only be inited once.");
        return HLC_OK;
    }

    g_statusTable = (MulticastStatusTable *)calloc(1, sizeof(MulticastStatusTable));
    if (g_statusTable == NULL) {
        HLC_LOG_ERROR("Failed to alloc status table's local mem. errno=%d", errno);
        return HLC_ERR;
    }

    // 按照实际申请
    SHM shm = {NULL, GetMulticastStatusTableShmSize(), 0, "", 0};
    int ret = sprintf_s(shm.name, SHM_MAX_NAME_LEN, "%s_%s_%u",
        SHM_NAME_PREFIX, g_hlcConfig->multicastIp, g_hlcConfig->nodeLocation);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to construct status table's shm name. ret = %d", ret);
        FREE_PTR(g_statusTable);
        return HLC_ERR;
    }

    RETURN_CODE retCode = ShmLocalCalloc(&shm);
    if (retCode == SHM_ERR_EXIST) {
        HLC_LOG_WARN_LIMIT("The memory status table is already exists.");
        retCode = ShmLocalMmap(&shm, PROT_READ | PROT_WRITE);
        if (retCode != HLC_OK) {
            HLC_LOG_ERROR("Failed to mmap local shm");
            return retCode;
        }
    }

    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to calloc local shm. ret=%d", retCode);
        FREE_PTR(g_statusTable);
        return HLC_ERR;
    }

    g_statusTable->statusTableAddr = (MulticastStatusTable*)shm.addr;
    g_statusTable->len = shm.len;

    return HLC_OK;
}

void DestroyMulticastStatusTable(void)
{
    if (g_statusTable == NULL) {
        HLC_LOG_WARN("The multicast status table is not inited yet");
        return;
    }


    SHM shm = {g_statusTable->statusTableAddr, g_statusTable->len, 0, "", 0};
    FREE_PTR(g_statusTable);

    int ret = sprintf_s(shm.name, SHM_MAX_NAME_LEN, "%s_%s_%u",
        SHM_NAME_PREFIX, g_hlcConfig->multicastIp, g_hlcConfig->nodeLocation);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to construct status table's shm name. ret = %d", ret);
        return;
    }

    RETURN_CODE retCode = ShmLocalFree(&shm);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to free local shm. ret=%d", retCode);
    }
}

static RETURN_CODE MulticastNotifyNode(uint32_t nodeNum, uint32_t port)
{
    SHM shm = {NULL, MULTICAST_STATUS_TABLE_MAX_SIZE_BYTE, 0, "", 0};
    int ret = sprintf_s(shm.name, SHM_MAX_NAME_LEN, "%s_%s_%u", SHM_NAME_PREFIX, g_hlcConfig->multicastIp, nodeNum);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to construct the remote status table's shm name. ret = %d", ret);
        return HLC_ERR;
    }

    RETURN_CODE retCode = ShmRemoteMalloc(&shm);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to map remote status table. ret=%d", ret);
        return HLC_ERR;
    }

    uint8_t *mem = shm.addr;
    uint64_t offset = (port - g_hlcConfig->hlcMinPort) * MAX_NODE_NUM * MULTICAST_TABLE_SLOT_SIZE_IN_BYTE +
        g_hlcConfig->nodeLocation;
    *(mem + offset) = (uint8_t)JOINED;

    retCode = ShmRemoteFree(&shm);
    if (retCode != HLC_OK) {
        HLC_LOG_ERROR("Failed to free remote status table. ret = %d.", retCode);
        return HLC_ERR;
    }

    return HLC_OK;
}

static INLINE RETURN_CODE CheckJoinedStatus(uint32_t nodeNum, uint32_t realPort)
{
    if (nodeNum == g_hlcConfig->nodeLocation) {
        return MPA_UDP_STATUS_NOT_JOINED;
    }
    uint8_t *mem = g_statusTable->statusTableAddr;
    uint32_t offset = (realPort - g_hlcConfig->hlcMinPort) * MAX_NODE_NUM * MULTICAST_TABLE_SLOT_SIZE_IN_BYTE + nodeNum;
    return *(mem + offset) == JOINED ? HLC_OK : MPA_UDP_STATUS_NOT_JOINED;
}

STATIC INLINE RETURN_CODE CheckConnectedStatus(uint32_t nodeIndex, uint32_t realPort)
{
    if (nodeIndex == g_hlcConfig->nodeLocation) {
        return MPA_UDP_STATUS_NOT_CONNECTED;
    }
    uint8_t *mem = g_statusTable->statusTableAddr;
    uint32_t offset = (realPort - g_hlcConfig->hlcMinPort) *
        MAX_NODE_NUM * MULTICAST_TABLE_SLOT_SIZE_IN_BYTE + nodeIndex;
    return *(mem + offset) == CONNECTED ? HLC_OK : MPA_UDP_STATUS_NOT_CONNECTED;
}