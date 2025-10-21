/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: ip 相关辅助函数
* Created: 2025/10/18
*/

#ifndef IP_UTILS_H_
#define IP_UTILS_H_
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include "common.h"

#ifdef __cplusplus
extern "C"
{
#endif
#define MULTICAST_FIRST_BYTE_MIN 224
#define MULTICAST_FIRST_BYTE_MAX 239
#define MULTICAST_TABLE_SLOT_SIZE_IN_BYTE 1

RETURN_CODE IpStr2SockAddr(const char *ipstr, struct sockaddr *addr);
void SockAddr2IpStr(const struct sockaddr *addr, char *buffer, size_t bufLen);
void SockAddr2IpHexStr(const struct sockaddr *addr, char *buffer, size_t bufLen);
RETURN_CODE IpHexStr2SockAddr(const char *ipstr, struct sockaddr *addr);
int SockAddrCmp(const struct sockaddr *addr1, const struct sockaddr *addr2);
int IsMultcastAddr(const struct sockaddr *addr);

#ifdef __cplusplus
}
#endif

#endif // IP_UTILS_H_