/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp mgr接口头文件
* Created: 2025/08/16
 */

#ifndef UDP_MGR_H_
#define UDP_MGR_H_
#include <sys/socket.h>
#include "udp_sock_def.h"
#include "common.h"
RETURN_CODE UdpSocketCreate(Socket **out, int fd, int domain, int sflag);
RETURN_CODE UdpSocketConnect(const UdpSocket *udpSock, const struct sockaddr *addr, socklen_t addrLen);
ssize_t UdpSocketSend(const UdpSocket *udpSock, const uint8_t *buf, const size_t size, int flags);
ssize_t UdpSocketSendTo(const UdpSocket *udpSock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
ssize_t UdpSocketRecv(const UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag);
ssize_t UdpSocketRecvfrom(const UdpSocket *udpSocket, uint8_t *buf, size_t size, int flag,
    struct sockaddr *srcAddr, socklen_t *addrLen);

#endif // UDP_MGR_H_