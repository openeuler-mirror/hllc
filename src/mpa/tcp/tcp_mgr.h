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

#ifndef TCP_MGR_H_
#define TCP_MGR_H_

#include <sys/socket.h>
#include "tcp_socket_def.h"

#ifdef __cplusplus
extern "C" {
#endif

RETURN_CODE TcpSocketCreate(Socket **out, int fd, int domain, int sflag);
RETURN_CODE TcpListenSocketCreate(TcpSocket *tcpSock);
RETURN_CODE TcpComSocketCreate(TcpSocket *tcpSock, int fd, UbrTrx *ubrTrx, SOCKET_TYPE type);
int TcpListenSocketAccept(TcpListenSocket *tcpListenSock, struct sockaddr *addr, socklen_t *addrLen);
RETURN_CODE TcpSocketConnect(TcpSocket *tcpSock, const struct sockaddr *addr, socklen_t addrLen);

ssize_t TcpSend(TcpComSocket *sock, const void *buf, size_t buflen, int flags);
ssize_t TcpRecv(TcpComSocket *sock, void *buf, size_t buflen, int flags);

ssize_t TcpWritev(TcpComSocket *sock, const struct iovec *iov, int iovcnt);
ssize_t TcpReadv(TcpComSocket *sock, const struct iovec *iov, int iovcnt);

ssize_t TcpSendmsg(TcpComSocket *sock, const struct msghdr *message, int flags);
ssize_t TcpRecvmsg(TcpComSocket *sock, struct msghdr *message, int flags);

RETURN_CODE TcpSetsockopt(TcpSocket *sock, int level, int optname, const void *optval, socklen_t *optlen);
RETURN_CODE TcpGetsockopt(TcpSocket *sock, int level, int optname, void *optval, socklen_t *optlen);
RETURN_CODE TcpSocketClose(TcpSocket *tcpSock);
RETURN_CODE TcpSocketShutdown(TcpSocket *tcpSock, int how);
RETURN_CODE BeforeSocketClose(Socket* sock);
RETURN_CODE AfterSocketClose(Socket* sock);
RETURN_CODE TcpListenSocketClose(TcpListenSocket *tcpListenSock);

#ifdef __cplusplus
}
#endif
#endif // TCP_MGR_H_