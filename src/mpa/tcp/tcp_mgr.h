/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef TCP_MGR_H_
#define TCP_MGR_H_

#include <sys/socket.h>
#include "tcp_socket_def.h"

#ifdef __cplusplus
extern "C" {
#endif
RETURN_CODE TcpSocketCreate(Socket **out, int fd, int domain, int sflag);
RETURN_CODE TcpConnect(TcpComSocket *sock, __CONST_SOCKADDR_ARG addr, socklen_t len);
RETURN_CODE TcpListen(TcpSocket *sock);
RETURN_CODE TcpBind(TcpSocket *sock, __CONST_SOCKADDR_ARG addr, socklen_t len);
RETURN_CODE TcpAccept(TcpListenSocket *sock, __SOCKADDR_ARG addr, socklen_t *addrLen);
ssize_t TcpSend(TcpComSocket *sock, const void *buf, size_t buflen, int flags);
ssize_t TcpRecv(TcpComSocket *sock, void *buf, size_t buflen, int flags);

RETURN_CODE TcpSetsockopt(TcpSocket *sock, int level, int optname, const void *optval, socklen_t *optlen);
RETURN_CODE TcpGetsockopt(TcpSocket *sock, int level, int optname, void *optval, socklen_t *optlen);
RETURN_CODE TcpClose(TcpSocket *sock);
#ifdef __cplusplus
}
#endif
#endif // TCP_MGR_H_