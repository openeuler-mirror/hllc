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
#include "log.h"
#include "validation_utils.h"
#include "ip_utils.h"

RETURN_CODE IpPortStr2SockAddr(const char *ipstr, struct sockaddr *addr)
{
    if (UNLIKELY(ipstr == NULL || addr == NULL)) {
        HLC_LOG_ERROR("Invalid param, ipstr or addr is null.");
        return HLC_ERR;
    }
    char *copy = strdup(ipstr);
    if (UNLIKELY(!copy)) {
        HLC_LOG_ERROR("Failed to duplicate the string. errno=%d.", errno);
        return HLC_ERR;
    }
 
    char *colon = strchr(copy, ':');
    if (UNLIKELY(!colon)) {
        HLC_LOG_ERROR("Failed to split ipstr to ipn + port.");
        free(copy);
        copy = NULL;
        return HLC_ERR;
    }
 
    *colon = '\0';
 
    const char *ipPart = copy;
    const char *portPart = colon + 1;
 
    char *endPtr = NULL;
    long portNum = 0;

    errno = 0;
    portNum = strtol(portPart, &endPtr, DECIMAL_BASE);
    if (portPart == endPtr || *endPtr != '\0' || portNum < 0 || portNum > UINT16_MAX ||
        (portNum == 0 && errno == ERANGE)) {
        free(copy);
        copy = NULL;
        HLC_LOG_ERROR("Failed to convert str to port num");
        return HLC_ERR;
    }
  
    struct sockaddr_in *sin = (struct sockaddr_in *)addr;
  
    sin->sin_port = htons((uint16_t)portNum);
    if (inet_pton(AF_INET, ipPart, &sin->sin_addr) != 1) {
        HLC_LOG_ERROR("Failed to conver str to addr");
        free(copy);
        copy = NULL;
        return HLC_ERR;
    }
    sin->sin_family = AF_INET;
 
    free(copy);
    copy = NULL;
    return HLC_OK;
}

void SockAddr2IpStr(const struct sockaddr *addr, char *buffer, size_t bufLen)
{
    if (UNLIKELY(addr == NULL)) {
        HLC_LOG_ERROR("Invalid param, addr or buffer is null.");
        return;
    }
    if (LIKELY(addr->sa_family == AF_INET)) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)addr;

        char ip[IP_MAX_SIZE];
        if (inet_ntop(AF_INET, &sin->sin_addr, ip, IP_MAX_SIZE) == NULL) {
            HLC_LOG_ERROR("Failed to convert addr to str, errno=%d", errno);
            return;
        }
        uint16_t port = ntohs(sin->sin_port);
        int ret = sprintf_s(buffer, bufLen, "%s:%u", ip, port);
        if (ret < 0) {
            HLC_LOG_ERROR("Failed to concate ip + port to shm name.");
            return;
        }
    } else {
        HLC_LOG_ERROR("Not support IPV6 yet.");
        return;
    }
}

void SockAddr2IpHexStr(const struct sockaddr *addr, char *buffer, size_t bufLen)
{
    const struct sockaddr_in *addrIn = (const struct sockaddr_in *)addr;
    const uint8_t *ip = (const uint8_t *)&addrIn->sin_addr.s_addr;
    uint16_t port = ntohs(addrIn->sin_port);

    int ret = sprintf_s(buffer, bufLen, "%02X%02X%02X%02X:%04X", ip[0], ip[1], ip[2], ip[3], port);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to convert addr to hex ip str");
        return;
    }
}

RETURN_CODE IpHexStr2SockAddr(const char *ipstr, struct sockaddr *addr)
{ 
    char *copy = strdup(ipstr);
    if (UNLIKELY(!copy)) {
        HLC_LOG_ERROR("Failed to duplicate the string. errno=%d.", errno);
        return HLC_ERR;
    }

    char *colon = strchr(copy, ':');
    if (UNLIKELY(!colon)) {
        HLC_LOG_ERROR("Failed to split ipstr to ipn + port.");
        free(copy);
        copy = NULL;
        return HLC_ERR;
    }

    *colon = '\0';

    const char *ipPart = copy;
    const char *portPart = colon + 1;

    char *endPtr = NULL;
    errno = 0;
    uint64_t addrVal = strtoul(ipPart, &endPtr, 16);
    if (errno == ERANGE || addrVal > UINT32_MAX) {
        FREE_PTR(copy);
        HLC_LOG_ERROR("Failed to convert str to ip addr.");
        return HLC_ERR;
    }
 
    errno = 0;
    endPtr = NULL;
    uint64_t portVal = strtoul(portPart, &endPtr, 16);
    if (errno == ERANGE || portVal > UINT16_MAX) {
        FREE_PTR(copy);
        HLC_LOG_ERROR("Failed to convert str to port num.");
        return HLC_ERR;
    }

    struct sockaddr_in *sin = (struct sockaddr_in *)addr;

    sin->sin_port = htons((uint16_t)portVal);
    sin->sin_addr.s_addr = htonl((uint32_t)addrVal);
    sin->sin_family = AF_INET;
    free(copy);
    copy = NULL;
    return HLC_OK;
}

int SockAddrCmp(const struct sockaddr *addr1, const struct sockaddr *addr2)
{
    if (addr1 == NULL || addr2 == NULL) {
        return 0;
    }
    const struct sockaddr_in *sin1 = (const struct sockaddr_in *)addr1;
    const struct sockaddr_in *sin2 = (const struct sockaddr_in *)addr2;
    if (sin1->sin_port != sin2->sin_port) {
        return 0;
    }

    if (sin1->sin_addr.s_addr != sin2->sin_addr.s_addr) {
        return 0;
    }

    return 1;
}

int IsMulticastAddr(const struct sockaddr *addr)
{
    if (UNLIKELY(addr->sa_family != AF_INET)) {
        HLC_LOG_ERROR("Unsupported type of address.");
        return 0;
    }

    const struct sockaddr_in *addrIn = (const struct sockaddr_in *)addr;
    uint64_t firstByte = ntohl(addrIn->sin_addr.s_addr) >> IPV4_FIRST_BYTE_OFFSET;
    return firstByte >= MULTICAST_FIRST_BYTE_MIN && firstByte <= MULTICAST_FIRST_BYTE_MAX;
}

bool IsMulticastAddrStr(const char *addrStr)
{
    if (UNLIKELY(addrStr == NULL)) {
        HLC_LOG_ERROR("Multicast addr is null.");
        return false;
    }

    struct sockaddr_in ipv4Addr = {0};
    if (inet_pton(AF_INET, addrStr, &ipv4Addr.sin_addr) != 1) {
        HLC_LOG_ERROR("Multicast addr is not a ipv4 address.");
        return false;
    }
    uint32_t ipv4AddrNum = ntohl(ipv4Addr.sin_addr.s_addr);
    return ipv4AddrNum >= MULTICAST_ADDRESS_MIN && ipv4AddrNum <= MULTICAST_ADDRESS_MAX;
}

int Ipv4AddrComparator(const struct sockaddr_in *ipv4Addr1, const struct sockaddr_in *ipv4Addr2)
{
    uint32_t hostIpv4Addr1 = ntohl(ipv4Addr1->sin_addr.s_addr);
    uint32_t hostIpv4Addr2 = ntohl(ipv4Addr2->sin_addr.s_addr);
    if (hostIpv4Addr1 < hostIpv4Addr2) {
        return -1;
    } else if (hostIpv4Addr1 == hostIpv4Addr2) {
        return 0;
    } else {
        return 1;
    }
}

RETURN_CODE Ipv4AddrStrComparator(const char *addr1, const char *addr2, int *res)
{
    struct sockaddr_in ipv4Addr1 = {0};
    struct sockaddr_in ipv4Addr2 = {0};
    if (inet_pton(AF_INET, addr1, &ipv4Addr1.sin_addr) !=  1 ||
        inet_pton(AF_INET, addr2, &ipv4Addr2.sin_addr) !=  1) {
        return HLC_ERR;
    }

    *res = Ipv4AddrComparator(&ipv4Addr1, &ipv4Addr2);
    return HLC_OK;
}

ssize_t Ipv4AddrStrRangeSize(const char *addr1, const char *addr2)
{
    struct in_addr ipv4Addr1 = {0};
    struct in_addr ipv4Addr2 = {0};
    if (inet_pton(AF_INET, addr1, &ipv4Addr1.s_addr) !=  1 ||
        inet_pton(AF_INET, addr2, &ipv4Addr2.s_addr) !=  1) {
        return -1; // 小于0表示失败
    }

    uint32_t hostIpv4Addr1 = ntohl(ipv4Addr1.s_addr);
    uint32_t hostIpv4Addr2 = ntohl(ipv4Addr2.s_addr);
    if (hostIpv4Addr2 >= hostIpv4Addr1) {
        return (ssize_t)((uint64_t)hostIpv4Addr2 - hostIpv4Addr1 + 1);
    }

    return -1;
}

bool IsValidUdpRemoteMulticastSAddr(const in_addr_t multiSAddr)
{
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Hlc config is null.");
        return false;
    }
    const int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, multiSAddr);
    if (ipRangeIndex < 0 || ipRangeIndex >= g_hlcConfig->udpMulticastIpRangeSize) {
        HLC_LOG_ERROR("Multicast addr needs to be in the range of min_remote_multicast_ip '%s' "
            "and max_remote_multicast_ip '%s'. ipIndex = %ld, min_addr = %d",
            g_hlcConfig->minMulticastIp.ip, g_hlcConfig->maxMulticastIp.ip, ipRangeIndex,
            (int64_t)ntohl(g_hlcConfig->minMulticastIp.addr.s_addr));
        return false;
    }
    return true;
}

bool IsInList(const struct sockaddr *addr, LIST_TYPE type)
{
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Invalid param, config is null.");
        return false;
    }
    if (UNLIKELY(addr->sa_family != AF_INET)) {
        HLC_LOG_ERROR("Only ipv4 address is supported in ip list check.");
        return false;
    }
    IpList *ipList = (type == LIST_TYPE_WHITE) ? &g_hlcConfig->whiteList : &g_hlcConfig->blackList;
    if (ipList->listSwitch == 0) {
        // 白名单失效开放(fail-open)：开关未开启/缺省时视为命中白名单，使 connect 默认进入HLC接管路径
        // 黑名单失效开放(fail-open)：开关未开启时视为不在黑名单，不额外拦截
        return (type == LIST_TYPE_WHITE);
    }
 
    for (uint32_t i = 0; i < ipList->ipList.arraySize; i++) {
        struct sockaddr_in listAddr = {0};
        listAddr.sin_addr = ipList->ipList.arrayList.ipArray[i].addr;
        if (Ipv4AddrComparator((const struct sockaddr_in *)addr, &listAddr) == 0) {
            HLC_LOG_INFO("Addr is in %s list, ip = %s",
                (type == LIST_TYPE_WHITE) ? "white" : "black", ipList->ipList.arrayList.ipArray[i].ip);
            return true;
        }
    }
    return false;
}

bool IsPortInBlackList(uint16_t port)
{
    if (g_hlcConfig->blackListPorts.arraySize == 0) {
        return false;
    }

    for (uint32_t i = 0; i < g_hlcConfig->blackListPorts.arraySize; i++) {
        if (g_hlcConfig->blackListPorts.arrayList.intArray[i] == port) {
            HLC_LOG_INFO("port %u is in black list", port);
            return true;
        }
    }
    return false;
}
