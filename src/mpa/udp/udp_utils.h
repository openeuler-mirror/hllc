/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 内部方法
* Note: Do not include this file except udp module
* Created: 2025/09/01
*/

#ifndef UDP_UTILS_H_
#define UDP_UTILS_H_
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "udp_sock_def.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC int UnicastConstructShmName(const struct sockaddr_in *localAddr, const struct sockaddr_in *remoteAddr,
    const char *remoteIpHex, const char *localIp, char *memName);
STATIC RETURN_CODE UdpTrxConnect(UdpSocket * const udpSock, const char *remoteIpHex, const char *memName,
    UbrTrx **sockTrx, int shmNameFlag);
STATIC INLINE uint64_t GetMulticastAddrOffset(UdpSocket *sock, const struct sockaddr_in *addr, uint32_t nodeIndex);
STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr);
STATIC RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr,
    UbrTrx * const trx, UDP_MULTICAST_PARAM multicastFlag);
STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx);
void *AcceptNewConnection(void *args);
STATIC int FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen);
STATIC ssize_t FairRecvmsg(UdpSocket * const udpSocket, const struct iovec *iov, int iovcnt,
    struct sockaddr *srcAddr, socklen_t *addrLen);
static RETURN_CODE MulticastUbrConnect(UdpSocket * const sock, const struct sockaddr *multicastAddr,
    uint32_t nodeIndex, uint32_t offset);
static ssize_t UnicastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
static ssize_t MulticastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
static RETURN_CODE JoinMulticastGroup(UdpSocket * const sock, const struct ip_mreq *mreq);
static RETURN_CODE LeaveMulticastGroup(UdpSocket * const sock, const struct ip_mreq *mreq);
static RETURN_CODE TryAccept(UbrListener *listener, UdpSocket * const udpSock,
    uint32_t maxTry, uint32_t multicastFlag);
static RETURN_CODE MulticastNotifyNode(uint32_t nodeLocation, uint32_t mulRangeIndex, uint32_t portIndex);
STATIC INLINE RETURN_CODE CheckJoinedStatus(const UdpSocket *sock, uint32_t nodeIndex, uint32_t offset);
STATIC INLINE RETURN_CODE CheckConnectedStatus(const UdpSocket *sock, uint32_t nodeIndex, uint32_t offset);
static RETURN_CODE CreateListener(UdpSocket *sock);
static RETURN_CODE StartAcceptTimer(UdpSocket * const sock);
static RETURN_CODE UdpAutoBind(UdpSocket *sock);

STATIC RETURN_CODE InitUdpSocketRdList(UdpTrxRdlist *rdlist);
STATIC void DestroyUdpSocketRdlist(UdpTrxRdlist *rdlist);
STATIC RETURN_CODE InitUdpSocketTrxTable(UdpTrxTable *trxTable);
STATIC RETURN_CODE UdpMultiListenerDestroy(MultiListener *multicastListener);
static void CloseUdpTrxTableList(UbrTrx **trxList, size_t size);
static void DestroyUdpTrxComponentsInner(UdpTrxComponent **components, size_t portRangeSize, size_t ipAddrRangeSize);
static void DestroyUdpSocketTrxTable(UdpTrxTable *trxTable);
static RETURN_CODE InitUdpSocket(UdpSocket *sock, int fd, int domain, int sflag);
static void DestroyUdpSocket(UdpSocket *sock);
STATIC RETURN_CODE InitUdpSocketConnectStatusTable(MultitConnect **multicastConnectStatusTable);
static size_t GetMulticastStatusTableShmSize(void);
/**
 * 从trx共享内存名字中解析出对端的ip addr。
 * 会解析出两个地址，并返回不是自己地址的地址
 * @param name - 共享内存名
 * @param localAddr - 本地地址，用作排除其中一个地址
 * @param addr - 用作返回选出的地址
 * @returns RETURN_CODE
 */
static RETURN_CODE GetRemoteAddrFromMemName(const char *name, const struct sockaddr *localAddr, struct sockaddr *addr,
    UDP_TRX_TYPE type);
STATIC RETURN_CODE ConstructRdList(UdpSocket *sock, RdListType type);
STATIC RETURN_CODE Index2Ip(uint32_t ipIndex, uint32_t portIndex, struct sockaddr *addr);
static RETURN_CODE GetMulticastIpFromMemName(const char *name, struct sockaddr *addr);
static inline void GetTrxComponent(const UdpSocket *sock, const struct sockaddr *addr, UdpTrxComponent **component);
static RETURN_CODE ConstructNamesForConnect(const struct sockaddr *remoteAddr, const struct sockaddr *localAddr,
    char *remoteName, char *memName, uint32_t node);
STATIC RETURN_CODE FillRdList(uint32_t ipIndex, uint32_t portIndex, const UdpSocket *sock, UdpTrxRdlist *rdList);
static ssize_t MulticastSendmsg(UdpSocket *sock, const struct sockaddr *destAddr,
    const struct iovec *iov, int iovcnt);
void *MulticastNotifyProc(void *args);
void ParamFreeProc(void *args);
void *MulticastConnect(void *args);
void MulticastConnectFree(void *args);
STATIC bool IsPortReuse(UdpSocket * const sock, const struct sockaddr_in *addr, bool isLocal);
#ifdef __cplusplus
}
#endif
#endif // UDP_UTILS_H_