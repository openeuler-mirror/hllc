/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 单播内部方法
* Note: Do not include this file except udp module
* Created: 2025/09/20
*/

#ifndef UDP_UCAST_H_
#define UDP_UCAST_H_
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "udp_sock_def.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

RETURN_CODE AddTrxNormal(UdpTrxComponent *component, UbrTrx *trx, const struct sockaddr *addr);
RETURN_CODE CreateListener(UdpSocket * const sock);
RETURN_CODE StartAcceptTimer(UdpSocket *sock);
RETURN_CODE FillRemoteIpToRdlist(UdpSocket *sock, UdpTrxRdlist *rdlist);
ssize_t UnicastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
ssize_t UnicastSendmsg(UdpSocket *sock, const struct sockaddr *destAddr,
    const struct iovec *iov, int iovcnt, ssize_t totalSize);
void *AcceptNewConnection(void *args);

#ifdef __cplusplus
}
#endif
#endif // UDP_UCAST_H_
