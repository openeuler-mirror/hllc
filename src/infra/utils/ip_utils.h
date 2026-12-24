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

#ifndef IP_UTILS_H_
#define IP_UTILS_H_
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <stdbool.h>
#include "common.h"
#include "hlc_config.h"

#ifdef __cplusplus
extern "C"
{
#endif
#define MAX_HEX_IP_STR_LEN 14
#define MULTICAST_FIRST_BYTE_MIN 224
#define MULTICAST_FIRST_BYTE_MAX 239
#define MULTICAST_TABLE_SLOT_SIZE_IN_BYTE 1
#define MULTICAST_ADDRESS_MIN 0xE0000000
#define MULTICAST_ADDRESS_MAX 0xEFFFFFFF

typedef enum {
    LIST_TYPE_WHITE,
    LIST_TYPE_BLACK
} LIST_TYPE;

RETURN_CODE IpPortStr2SockAddr(const char *ipstr, struct sockaddr *addr);
void SockAddr2IpStr(const struct sockaddr *addr, char *buffer, size_t bufLen);
void SockAddr2IpHexStr(const struct sockaddr *addr, char *buffer, size_t bufLen);
RETURN_CODE IpHexStr2SockAddr(const char *ipstr, struct sockaddr *addr);
int SockAddrCmp(const struct sockaddr *addr1, const struct sockaddr *addr2);
int IsMulticastAddr(const struct sockaddr *addr);
bool IsMulticastAddrStr(const char *addrStr);
int Ipv4AddrComparator(const struct sockaddr_in *ipv4Addr1, const struct sockaddr_in *ipv4Addr2);
RETURN_CODE Ipv4AddrStrComparator(const char *addr1, const char *addr2, int *res);
ssize_t Ipv4AddrStrRangeSize(const char *addr1, const char *addr2);
bool IsValidUdpRemoteMulticastSAddr(const in_addr_t multiSAddr);
bool IsInList(const struct sockaddr *addr, LIST_TYPE type);
bool IsPortInBlackList(uint16_t port);

static inline int64_t IPV4Offset(in_addr_t baseAddr, in_addr_t endAddr)
{
    return (int64_t)ntohl(endAddr) - (int64_t)ntohl(baseAddr);
}

#ifdef __cplusplus
}
#endif

#endif // IP_UTILS_H_