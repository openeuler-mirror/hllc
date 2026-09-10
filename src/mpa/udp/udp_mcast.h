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

size_t GetMulticastStatusTableShmSize(void);
UDP_TRX_TYPE ShmType(const char *name);
uint64_t GetMulticastAddrOffset(const UdpSocket *sock, const struct sockaddr_in *addr, uint32_t nodeIndex);

RETURN_CODE UdpMultiListenerDestroy(MultiListener *multicastListener);
RETURN_CODE CloseUdpMultiListener(UdpSocket * const udpSocket);

#ifdef __cplusplus
}
#endif
#endif // UDP_MCAST_H_