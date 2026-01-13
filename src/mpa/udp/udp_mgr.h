/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp mgr接口头文件
* Created: 2025/08/16
 */

#ifndef UDP_MGR_H_
#define UDP_MGR_H_
#include <sys/socket.h>
#include "udp_sock_def.h"
#include "socket_mgr.h"
#include "statistics.h"
#include "common.h"
#ifdef __cplusplus
extern "C" {
#endif
#define CONNECT_RETRY 10
#define ACCEPT_RETRY 5
#define LISTENER_DESTROY_RETRY_INTERVAL 10 // us
#define MULTICAST_STATUS_TABLE_MAX_SIZE_BYTE 4194304
#define ACCEPT_INTERVAL_NS 100000000 // 纳秒
#define UDP_SOCKET_CREATE_SEM "/HLC_UDP_SOCKET_CREATE_SEM"
#define UDP_SOCKET_CREATE_SEM_PER 0644

#define MULTICAST_STATUS_TABLE_NAME "MULTICAST_STATUS_TABLE"
#define UDP_MAX_PACK_SIZE 65535
RETURN_CODE UdpSocketCreate(Socket **out, int fd, int domain, int sflag);
RETURN_CODE UdpSocketConnect(UdpSocket *udpSock, const struct sockaddr *addr, socklen_t addrLen);
ssize_t UdpSocketSend(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags);
ssize_t UdpSocketSendTo(UdpSocket *udpSock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
ssize_t UdpSocketRecv(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag);
ssize_t UdpSocketRecvfrom(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag,
    struct sockaddr *srcAddr, socklen_t *addrLen);
RETURN_CODE UdpSetSockOpt(UdpSocket *udpSocket, int level, int optionName,
    const void *optionValue, socklen_t optionLen);
RETURN_CODE UdpClose(UdpSocket *const udpSocket);
RETURN_CODE UdpSocketInEventReady(UdpSocket *udpSocket, uint32_t epEvent);
RETURN_CODE CreateMulticastStatusTable(void);
void DestroyMulticastStatusTable(void);
RETURN_CODE HlcUdpListen(UdpSocket *udpSocket);
#ifdef __cplusplus
}
#endif
#endif // UDP_MGR_H_