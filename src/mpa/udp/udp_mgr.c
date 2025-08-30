/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp mgr实现类
* Created: 2025/08/16
*/
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include "securec.h"
#include "hlc_config.h"
#include "common.h"
#include "ubr_trx.h"
#include "ubr_listener.h"
#include "validation_utils.h"
#include "udp_mgr.h"

STATIC INLINE void SockAddr2IpStr(const struct sockaddr *addr, char *buffer, size_t bufLen);
STATIC RETURN_CODE IpStr2SockAddr(const char *ipstr, struct sockaddr *addr);
STATIC INLINE int SockAddrCmp(const struct sockaddr *addr1, const struct sockaddr *addr2);
STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr);
STATIC RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr, UbrTrx * const trx);
STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx);
STATIC RETURN_CODE AcceptNewConnection(UdpSocket * const udpSock);
STATIC int FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen);

RETURN_CODE UdpSocketCreate(Socket **out, int fd, int domain, int sflag)
{
    if (out == NULL) {
        HLC_LOG_ERROR("Output socket ptr is NULL.");
        return HLC_ERR;
    }

    UdpSocket *sock = (UdpSocket*)calloc(1, sizeof(UdpSocket));
    if (sock == NULL) {
        HLC_LOG_ERROR("Allocate udp socket failed, errno=%d.", errno);
        return HLC_ERR;
    }

    /* 通用socket字段赋值 */
    sock->sock.status = SOCKET_STATUS_CREATED;
    sock->sock.sflag = (uint32_t)sflag;
    sock->sock.type = SOCKET_TYPE_UDP;
    sock->sock.fd = fd;
    sock->sock.domain = domain;

    /* UDP Socket字段赋值 */
    sock->trxList = NULL;
    sock->tail = NULL;
    sock->firstQueryNode = NULL;
    sock->listSize = 0;
    sock->connectedAddrSet = 0;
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

ssize_t UdpSocketSendTo(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen)
{
    UNREFERENCE_PARAM(flags);
    UNREFERENCE_PARAM(addrLen);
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
    UbrTrx *sockTrx = NULL;

    /* 发送时只需根据ip(name)寻找trx，如无以往链接，则尝试建链 */
    /* 优先采用参数作为地址，其次尝试使用connect后的地址 */
    const struct sockaddr *queryKey = (destAddr == NULL ? &udpSock->sock.remoteAddr : destAddr);
    RETURN_CODE ret = FindTrx(udpSock, queryKey, &sockTrx);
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
    if (UNLIKELY(sendSize < 0)) {
        HLC_LOG_ERROR("Failed to send the message.");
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

    RETURN_CODE ret = AcceptNewConnection(udpSocket);
    if (ret == HLC_ERR) {
        errno = EAGAIN;
        return -1;
    }
    /* 如果返回 HLC_RETRY 或者 HLC_OK还得尝试接收 */

    int recvSize = FairRecv(udpSocket, buf, size, srcAddr, addrLen);
    if (recvSize < 0) {
        HLC_LOG_ERROR("UbrTrx failed to receive message.");
        return -1;
    }
    return recvSize;
}

RETURN_CODE UdpClose(UdpSocket *const udpSocket)
{
    if (udpSocket->sock.status >= SOCKET_STATUS_CLOSING) {
        HLC_LOG_WARN("The Socket is already closing or closed.");
        return HLC_OK;
    }
    udpSocket->sock.status = SOCKET_STATUS_CLOSING;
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

    if (udpSocket->tail != NULL) {
        udpSocket->tail->next = NULL; /* 断环 */
    }

    UbrTrxLinkNode *cur = udpSocket->trxList;
    while (cur != NULL) {
        ret = UbrTrxClose(cur->ubr);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to close the trx");
        }
        UbrTrxLinkNode *toBeFreed = cur;
        cur = cur->next;
        free(toBeFreed);
        toBeFreed = NULL;
    }
    udpSocket->trxList = NULL;
    udpSocket->tail = NULL;
    udpSocket->firstQueryNode = NULL;
    udpSocket->listSize = 0;
    udpSocket->connectedAddrSet = 0;
    udpSocket->sock.status = SOCKET_STATUS_CLOSED;
    return HLC_OK;
}

STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr)
{
    UbrTrxLinkNode *curNode = udpSock->trxList;
    do {
        if (UNLIKELY(curNode == NULL)) {
            /* trx 环形链表还未初始化 */
            break;
        }

        if (SockAddrCmp(&curNode->remoteAddr, addr) == 1) {
            *trxPtr = curNode->ubr;
            return HLC_OK;
        }

        curNode = curNode->next;
    } while (curNode != NULL && curNode != udpSock->trxList);

    HLC_LOG_WARN("Failed to find sockect.");
    return MPA_UDP_NO_TRX;
}

STATIC INLINE int SockAddrCmp(const struct sockaddr *addr1, const struct sockaddr *addr2)
{
    if (addr1 == NULL || addr2 == NULL) {
        return 0;
    }
    const struct sockaddr_in *sin1 = (const struct sockaddr_in *)addr1;
    const struct sockaddr_in *sin2 = (const struct sockaddr_in *)addr2;
    if (sin1->sin_port != sin2->sin_port) {
        return 0;
    }

    if (sin1->sin_addr.s_addr != sin2->sin_addr.s_addr) {
        return 0;
    }

    return 1;
}

STATIC INLINE void SockAddr2IpStr(const struct sockaddr *addr, char *buffer, size_t bufLen)
{
    if (LIKELY(addr->sa_family == AF_INET)) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)addr;

        char ip[IP_MAX_SIZE];
        if (inet_ntop(AF_INET, &sin->sin_addr, ip, IP_MAX_SIZE) == NULL) {
            HLC_LOG_ERROR("Failed to convert addr to str, errno=%d", errno);
            return;
        }
        uint16_t port = ntohs(sin->sin_port);
        int ret = sprintf_s(buffer, bufLen, "%s:%u", ip, port);
        if (ret < 0) {
            HLC_LOG_ERROR("Failed to concate ip + port to shm name.");
            return;
        }
    } else {
        HLC_LOG_ERROR("Not support IPV6 yet.");
        return;
    }
}

STATIC RETURN_CODE IpStr2SockAddr(const char *ipstr, struct sockaddr *addr)
{
    char *copy = strdup(ipstr);
    if (UNLIKELY(!copy)) {
        HLC_LOG_ERROR("Failed to duplicate the string. errno=%d.", errno);
        return HLC_ERR;
    }

    char *colon = strchr(copy, ':');
    if (UNLIKELY(!colon)) {
        HLC_LOG_ERROR("Failed to split ipstr to ipn + port.");
        free(copy);
        copy = NULL;
        return HLC_ERR;
    }

    *colon = '\0';

    const char *ipPart = copy;
    const char *portPart = colon + 1;

    int portNum = atoi(portPart);
    if (UNLIKELY(portNum == 0)) {
        free(copy);
        copy = NULL;
        HLC_LOG_ERROR("Failed to convert str to port num");
        return HLC_ERR;
    }

    struct sockaddr_in *sin = (struct sockaddr_in *)addr;

    sin->sin_port = ntohs((uint16_t)portNum);
    if (inet_pton(AF_INET, ipPart, &sin->sin_addr) != 1) {
        HLC_LOG_ERROR("Failed to conver str to addr");
        free(copy);
        copy = NULL;
        return HLC_ERR;
    }

    free(copy);
    copy = NULL;
    return HLC_OK;
}

STATIC RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr, UbrTrx * const trx)
{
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
        if (UNLIKELY(sock->trxList == NULL)) {
            HLC_LOG_ERROR("Failed to malloc trx list node.");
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
    sock->listSize += 1;
    return HLC_OK;
}

STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx)
{
    char remoteIp [MAX_IP_PORT_STR_LEN];
    /* 将sockaddr 转变为 ip:port结构的string */
    SockAddr2IpStr(addr, remoteIp, MAX_IP_PORT_STR_LEN);
    char localName [SHM_MAX_NAME_LEN];
    char localIp[MAX_IP_PORT_STR_LEN];
    SockAddr2IpStr(&udpSock->sock.localAddr, localIp, MAX_IP_PORT_STR_LEN);
    int err = sprintf_s(localName, SHM_MAX_NAME_LEN, "%s_%s", localIp, remoteIp);
    if (err <= 0) {
        HLC_LOG_ERROR("Failed concate localname. remoteIp = %s.", remoteIp);
        return HLC_ERR;
    }
    int retry = 0;
    while (retry++ < CONNECT_RETRY) {
        /* 当尝试connect 不存在的listener时，预期会返错而不是coredump */
        RETURN_CODE ret = UbrTrxConnect(remoteIp, localName, (uint32_t)udpSock->sock.fd, sockTrx);
        if (UNLIKELY(ret != HLC_OK)) {
            HLC_LOG_WARN("Failed to connect server. retry=%d, ret=%d.", retry, ret);
            continue;
        }
        ret = AddTrx(udpSock, addr, *sockTrx);
        if (UNLIKELY(ret != HLC_OK)) {
            HLC_LOG_ERROR("Failed to add the connection. fd=%d, ip=%s.", udpSock->sock.fd, remoteIp);
            return HLC_ERR;
        }
        break;
    }

    if (retry > CONNECT_RETRY) {
        HLC_LOG_ERROR("Exceed max connect retry. retry=%d.", retry);
        return HLC_ERR;
    }

    return HLC_OK;
}

STATIC RETURN_CODE AcceptNewConnection(UdpSocket * const udpSock)
{
    if (udpSock->listener == NULL) {
        char ipStr[SHM_MAX_NAME_BUFF_LEN];
        /* 将bind的地址转换为ip:port的字符串 */
        SockAddr2IpStr(&udpSock->sock.localAddr, ipStr, SHM_MAX_NAME_BUFF_LEN);
        UbrListener *listener = UbrListenerCreate(ipStr, (const uint32_t)udpSock->sock.fd);
        if (listener == NULL) {
            HLC_LOG_ERROR("Failed to create listener for socket fd=%d.", udpSock->sock.fd);
            return HLC_ERR;
        }
        udpSock->listener = listener;
    }
    int retry = 0;
    UbrTrx *trx = NULL;
    while (retry++ < ACCEPT_RETRY) {
        RETURN_CODE ret = UbrListenerAccept(udpSock->listener, (const uint32_t)udpSock->sock.fd, &trx);
        if (ret != HLC_OK) {
            HLC_LOG_WARN_LIMIT("Failed to accept a connection.");
            continue;
        }

        char nameBuf [SHM_MAX_NAME_BUFF_LEN];
        errno_t err = memcpy_s(nameBuf, SHM_MAX_NAME_BUFF_LEN, trx->remoteShm.name, SHM_MAX_NAME_BUFF_LEN);
        if (err != EOK) {
            HLC_LOG_ERROR("Failed to copy remote name. name=%s.", trx->remoteShm.name);
            return HLC_ERR;
        }

        char *delimiter = strchr(nameBuf, '_');
        if (delimiter != NULL) {
            *delimiter = '\0';
        }
        struct sockaddr remoteAddr;
        ret = IpStr2SockAddr(nameBuf, &remoteAddr);
        if (UNLIKELY(ret != HLC_OK)) {
            HLC_LOG_ERROR("Failed to conver ip str to addr");
            return ret;
        }

        ret = AddTrx(udpSock, &remoteAddr, trx);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to add trx to recv socket fd=%d.", udpSock->sock.fd);
            return HLC_ERR;
        }
        break;
    }
    if (retry > ACCEPT_RETRY) {
        HLC_LOG_ERROR("Failed to accept a connection after %d retries.", retry);
        return HLC_RETRY;
    }
    return HLC_OK;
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
    int recvSize = UbrTrxRecv(trx, buf, (uint32_t)size);
    if (recvSize == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Nothing to recv.");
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
        *addrLen = sizeof(*srcAddr);
    }
    return recvSize;
}

STATIC int FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen)
{
    if (UNLIKELY(udpSocket->trxList == NULL)) {
        HLC_LOG_WARN_LIMIT("There is no connection is sockect fd=%d.", udpSocket->sock.fd);
        return 0;
    }
    if (udpSocket->firstQueryNode == NULL) {
        /* 刚初始化为null */
        udpSocket->firstQueryNode = udpSocket->trxList;
    }

    /* 如果socket已被connected则直接尝试接收connect地址的消息，忽略其他消息。 */
    if (udpSocket->connectedAddrSet) {
        return RecvFromConnectAddr(udpSocket, buf, size, srcAddr, addrLen);
    }

    /* 如果socket没有被connected则尝试用公平轮转去接收消息 */
    UbrTrxLinkNode *cur = udpSocket->firstQueryNode;
    int recvSize = 0;
    do {
        UbrTrx *trx = cur->ubr;
        recvSize = UbrTrxRecv(trx, buf, (uint32_t)size);
        if (recvSize > 0 && srcAddr != NULL) {
            errno_t err = memcpy_s(srcAddr, sizeof(struct sockaddr), &cur->remoteAddr, sizeof(cur->remoteAddr));
            if (err != EOK) {
                HLC_LOG_ERROR("Failed to fill src sockaddr. errno=%d.", err);
                return -1;
            }
        }
        if (addrLen != NULL) {
            *addrLen = sizeof(*srcAddr);
        }
    } while (recvSize == HLC_RETRY && cur != udpSocket->firstQueryNode);

    udpSocket->firstQueryNode = udpSocket->firstQueryNode->next;
    if (recvSize == HLC_RETRY) {
        HLC_LOG_WARN_LIMIT("Nothing to recv.");
        return 0;
    }
    return recvSize;
}
