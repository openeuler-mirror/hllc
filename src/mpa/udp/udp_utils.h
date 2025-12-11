/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 内部方法
* Created: 2025/09/01
*/

#ifndef UDP_UTILS_H_
#define UDP_UTILS_H_
#include <sys/socket.h>
#include "udp_sock_def.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr);
STATIC RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr,
    UbrTrx * const trx, uint32_t isMulticast);
STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx);
void *AcceptNewConnection(void *args);
STATIC int FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen);
STATIC RETURN_CODE InitMulticastTrxTable(UdpSocket * const sock);
static RETURN_CODE AddMulticastTrx(UdpSocket * const sock, const uint32_t realPort, const uint32_t remoteNode,
    const UbrTrx * const trx);
static void DestroyMulticastTrxTable(UdpSocket * const sock);

static RETURN_CODE MulticastUbrConnect(UdpSocket * const sock, const struct sockaddr *multicastAddr);
static ssize_t MutilcastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
static RETURN_CODE JoinMulticastGroup(UdpSocket * const sock, const struct ip_mreq *mreq);
static RETURN_CODE LeaveMulticastGroup(UdpSocket * const sock);
static RETURN_CODE TryAccept(UbrListener *listener, UdpSocket * const udpSock,
    uint32_t maxTry, uint32_t isMulticast);
static RETURN_CODE CloseUdpSocketListener(UdpSocket * const udpSocket);
static RETURN_CODE MulticastNotifyNode(uint32_t nodeNum, uint32_t port);
static INLINE RETURN_CODE CheckJoinedStatus(uint32_t nodeNum, uint32_t realPort);
STATIC INLINE RETURN_CODE CheckConnectedStatus(uint32_t nodeIndex, uint32_t realPort);
static int RecvFromConnectAddr(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen);
static RETURN_CODE CreateListener(UdpSocket *sock);
static RETURN_CODE StartAcceptTimer(UdpSocket * const sock);
static RETURN_CODE UdpAutoBind(UdpSocket *sock);

static RETURN_CODE InitUdpSocketRdList(UdpTrxRdlist *rdlist);
static void DestoryUdpSocketRdlist(UdpTrxRdlist *rdlist);
static RETURN_CODE InitUdpSocketTrxTable(UdpTrxTable *trxTable);
static void CloseUdpTrxTableList(UbrTrx **trxList, size_t size);
static void DestroyUdpTrxComponentsInner(UdpTrxComponent **components, size_t portRangeSize, size_t ipAddrRangeSize);
static void DestoryUdpSocketTrxTable(UdpTrxTable *trxTable);
static RETURN_CODE InitUdpSocket(UdpSocket *sock, int fd, int domain, int sflag);
static void DestoryUdpSocket(UdpSocket *sock);
static size_t GetMulticastStatusTableShmSize(void);

#ifdef __cplusplus
}
#endif
#endif // UDP_UTILS_H_