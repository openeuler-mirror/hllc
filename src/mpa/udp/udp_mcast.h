/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 组播内部方法
* Created: 2025/08/25
*/

#ifndef UDP_MCAST_H_
#define UDP_MCAST_H_
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "udp_sock_def.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MULTICAST_STATUS_TABLE_MAX_SIZE_BYTE 4194304
#define UDP_SOCKET_LOCK_NAME "hlc_udp_socket"
#define MULTICAST_STATUS_TABLE_NAME "MULTICAST_STATUS_TABLE"
#define MULTICAST_NOTIFY_FREQ 1000000 // 1 ms
#define MULTICAST_MAP_FREQ 100000000 // 100 ms

size_t GetMulticastStatusTableShmSize(void);
UDP_TRX_TYPE ShmType(const char *name);
uint64_t GetMulticastAddrOffset(const UdpSocket *sock, const struct sockaddr_in *addr, uint32_t nodeIndex);

RETURN_CODE UdpMultiListenerDestroy(MultiListener *multicastListener);
RETURN_CODE CloseUdpMultiListener(UdpSocket * const udpSocket);

RETURN_CODE InitUdpSocketConnectStatusTable(MultitConnect **multicastConnectStatusTable);
void DestroyUdpSocketMultitConnect(MultitConnect *multitConnect);
ssize_t MulticastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
ssize_t MulticastSendmsg(UdpSocket *sock, const struct sockaddr *destAddr,
    const struct iovec *iov, int iovcnt);
RETURN_CODE AddTrxMulticast(UdpTrxComponent *component, UbrTrx *trx, UDP_MULTICAST_PARAM multicastFlag);
RETURN_CODE JoinMulticastGroup(UdpSocket * const sock, const struct ip_mreq *mreq);
RETURN_CODE LeaveMulticastGroup(UdpSocket * const sock, const struct ip_mreq *mreq);
RETURN_CODE GetNodeFromMemName(const char *name, uint32_t *connectNode, uint32_t *acceptNode);
RETURN_CODE GetMulticastIpFromMemName(const char *name, struct sockaddr *addr);

RETURN_CODE CreateMulticastStatusTable(void);
void DestroyMulticastStatusTable(void);
RETURN_CODE StartMulticastMapTimer(void);
void *MulticastNotifyProc(void *args);
void *MulticastConnect(void *args);
void MulticastConnectFree(void *args);
void ParamFreeProc(void *args);

#ifdef __cplusplus
}
#endif
#endif // UDP_MCAST_H_
