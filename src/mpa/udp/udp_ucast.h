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
