/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp mgr接口头文件
* Created: 2025/08/16
 */

#ifndef UDP_MGR_H_
#define UDP_MGR_H_
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "udp_sock_def.h"
#include "socket_mgr.h"
#include "statistics.h"
#include "common.h"
#ifdef __cplusplus
extern "C" {
#endif

#define ACCEPT_RETRY 5
#define LISTENER_DESTROY_RETRY_INTERVAL 10 // us
#define MULTICAST_STATUS_TABLE_MAX_SIZE_BYTE 4194304
#define ACCEPT_INTERVAL_NS 100000000 // 纳秒
#define UDP_SOCKET_LOCK_NAME "hlc_udp_socket"

#define MULTICAST_STATUS_TABLE_NAME "MULTICAST_STATUS_TABLE"
#define UDP_MAX_PACK_SIZE 65535
#define MULTICAST_NOTIFY_FREQ 1000000 // 1 ms
#define MULTICAST_MAP_FREQ 100000000 // 100 ms

RETURN_CODE UdpSocketCreate(Socket **out, int fd, int domain, int sflag);
RETURN_CODE UdpSocketConnect(UdpSocket *udpSock, const struct sockaddr *addr, socklen_t addrLen);
ssize_t UdpSocketSend(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags);
ssize_t UdpSocketSendTo(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
ssize_t UdpSocketRecv(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag);
ssize_t UdpSocketRecvfrom(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag,
    struct sockaddr *srcAddr, socklen_t *addrLen);
ssize_t UdpSocketSendmsg(UdpSocket *udpSock, const struct msghdr *msg, int flags);
ssize_t UdpSocketRecvmsg(UdpSocket *udpSock, struct msghdr *message, int flags);
int UdpSocketSendmmsg(UdpSocket *udpSock, struct mmsghdr *msgvec, unsigned int vlen, int flags);
int UdpSocketRecvmmsg(UdpSocket *udpSock, struct mmsghdr *msgvec, unsigned int vlen,
    int flags, struct timespec *timeout);

RETURN_CODE UdpSetSockOpt(UdpSocket * const udpSocket, int level, int optionName,
    const void *optionValue, socklen_t optionLen);
RETURN_CODE UdpAddClearTimer(UdpSocket *udpSocket);
void *UdpAsyncClearCallback(void *args);
RETURN_CODE UdpClose(UdpSocket *udpSocket);
void UdpSocketFree(UdpSocket *sock);
RETURN_CODE UdpSocketInEventReady(UdpSocket *udpSocket, uint32_t epEvent);
RETURN_CODE CreateMulticastStatusTable(void);
void DestroyMulticastStatusTable(void);
RETURN_CODE StartMulticastMapTimer(void);
RETURN_CODE InitUdpReusePorts(UdpSocket *sock);
RETURN_CODE HlcUdpListen(UdpSocket *udpSocket);
RETURN_CODE AfterUdpSocketClose(const char *shmName, Socket *socket);
RETURN_CODE CloseUdpSocketListener(UdpSocket * const udpSocket);

#ifdef __cplusplus
}
#endif
#endif // UDP_MGR_H_