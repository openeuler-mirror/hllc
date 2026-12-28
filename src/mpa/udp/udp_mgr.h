/*
 * Copyright (c) 2025-2026 Huawei Technologies Co., Ltd.
 *
 * HLC is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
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

#define UDP_MAX_PACK_SIZE 65535

RETURN_CODE UdpSocketCreate(Socket **out, int fd, int domain, int sflag);
RETURN_CODE UdpSocketConnect(UdpSocket *udpSock, const struct sockaddr *addr, socklen_t addrLen);
ssize_t UdpSocketSend(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags);
ssize_t UdpSocketSendTo(UdpSocket * const udpSock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
ssize_t UdpSocketRecv(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag);
ssize_t UdpSocketRecvfrom(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag,
    struct sockaddr *srcAddr, socklen_t *addrLen);
/* 带地址元信息的接收接口：额外返回发端地址与组播域地址，供 dump 合成五元组使用 */
ssize_t UdpSocketRecvMeta(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag, UdpRecvMeta *meta);
ssize_t UdpSocketRecvfromMeta(UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag,
    struct sockaddr *srcAddr, socklen_t *addrLen, UdpRecvMeta *meta);
ssize_t UdpSocketSendmsg(UdpSocket *udpSock, const struct msghdr *msg, int flags);
ssize_t UdpSocketRecvmsg(UdpSocket *udpSock, struct msghdr *message, int flags);
int UdpSocketSendmmsg(UdpSocket *udpSock, struct mmsghdr *msgvec, unsigned int vlen, int flags);
int UdpSocketRecvmmsg(UdpSocket *udpSock, struct mmsghdr *msgvec, unsigned int vlen,
    int flags, struct timespec *timeout);

RETURN_CODE UdpSetSockOpt(UdpSocket * const udpSocket, int level, int optionName,
    const void *optionValue, socklen_t optionLen);
RETURN_CODE UdpAddClearTimer(UdpSocket *udpSocket);
void *UdpAsyncClearCallback(void *args);
void UdpTryFreeSocket(UdpSocket *udpSocket);
RETURN_CODE UdpClose(UdpSocket *udpSocket);
void UdpSocketFree(UdpSocket *sock);
RETURN_CODE UdpSocketInEventReady(UdpSocket *udpSocket, uint32_t epEvent);
RETURN_CODE CreateMulticastStatusTable(void);
void DestroyMulticastStatusTable(void);
RETURN_CODE StartMulticastMapTimer(void);
RETURN_CODE HlcUdpListen(UdpSocket *udpSocket);
RETURN_CODE AfterUdpSocketClose(const char *shmName, Socket *socket, int fd, UbrTrx *trx);
UdpSocket *GetValidUdpSocketForClose(const char *shmName, Socket *socket, int fd);
RETURN_CODE CloseUdpSocketListener(UdpSocket * const udpSocket);

RETURN_CODE CheckUdpRecvmsgParam(UdpSocket *udpSock, const struct msghdr *message);
RETURN_CODE WaitUdpRdlistReady(UdpSocket *udpSocket, int flag, uint64_t recvEndNs, uint64_t *curVersion);
ssize_t ProcessUdpRecvResult(UdpSocket *udpSocket, ssize_t recvSize);

#ifdef __cplusplus
}
#endif
#endif // UDP_MGR_H_
