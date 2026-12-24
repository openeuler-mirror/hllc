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

#include "ip_utils_test.h"
#include "ip_utils.h"
#include "common.h"
#include <cstring>

char* StrdupFailMock(const char *s)
{
    UNREFERENCE_PARAM(s);
    errno = ENOMEM;
    return NULL;
}

int InetPtonFailMock(int af, const char *src, void *dst)
{
    UNREFERENCE_PARAM(af);
    UNREFERENCE_PARAM(src);
    UNREFERENCE_PARAM(dst);
    errno = EAFNOSUPPORT;
    return -1;
}

int InetNtopFailMock(int af, const void *src, char *dst, socklen_t size)
{
    UNREFERENCE_PARAM(af);
    UNREFERENCE_PARAM(src);
    UNREFERENCE_PARAM(dst);
    UNREFERENCE_PARAM(size);
    errno = EAFNOSUPPORT;
    return -1;
}

TEST_F(IpUtilsTest, TEST_IP_PORT_STR2SOCKADDR_SUCCESS) {
    struct sockaddr addr;
    EXPECT_EQ(IpPortStr2SockAddr("192.168.1.1:8080", &addr), HLC_OK);
    struct sockaddr_in *sin = (struct sockaddr_in *)&addr;
    EXPECT_EQ(sin->sin_family, AF_INET);
    EXPECT_EQ(ntohs(sin->sin_port), 8080);
}

TEST_F(IpUtilsTest, TEST_IP_PORT_STR2SOCKADDR_STRDUP_FAIL) {
    Stub stub;
    stub.set(strdup, StrdupFailMock);
    struct sockaddr addr;
    EXPECT_EQ(IpPortStr2SockAddr("192.168.1.1:8080", &addr), HLC_ERR);
    stub.reset(strdup);
}

TEST_F(IpUtilsTest, TEST_IP_PORT_STR2SOCKADDR_NO_COLON) {
    struct sockaddr addr;
    EXPECT_EQ(IpPortStr2SockAddr("192.168.1.18080", &addr), HLC_ERR);
}

TEST_F(IpUtilsTest, TEST_IP_PORT_STR2SOCKADDR_INVALID_PORT) {
    struct sockaddr addr;
    EXPECT_EQ(IpPortStr2SockAddr("192.168.1.1:abc", &addr), HLC_ERR);
    EXPECT_EQ(IpPortStr2SockAddr("192.168.1.1:", &addr), HLC_ERR);
}

TEST_F(IpUtilsTest, TEST_IP_PORT_STR2SOCKADDR_INET_PTON_FAIL) {
    Stub stub;
    stub.set(inet_pton, InetPtonFailMock);
    struct sockaddr addr;
    EXPECT_EQ(IpPortStr2SockAddr("192.168.1.1:8080", &addr), HLC_ERR);
    stub.reset(inet_pton);
}

TEST_F(IpUtilsTest, TEST_SOCK_ADDR2IP_STR_SUCCESS) {
    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(8080);
    inet_pton(AF_INET, "192.168.1.1", &sin.sin_addr);
    
    char buffer[64];
    SockAddr2IpStr((struct sockaddr *)&sin, buffer, sizeof(buffer));
    EXPECT_STREQ(buffer, "192.168.1.1:8080");
}

TEST_F(IpUtilsTest, TEST_SOCK_ADDR2IP_STR_INET_NTOP_FAIL) {
    Stub stub;
    stub.set(inet_ntop, InetNtopFailMock);
    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(8080);
    inet_pton(AF_INET, "192.168.1.1", &sin.sin_addr);
    
    char buffer[64];
    SockAddr2IpStr((struct sockaddr *)&sin, buffer, sizeof(buffer));
    stub.reset(inet_ntop);
}

TEST_F(IpUtilsTest, TEST_SOCK_ADDR2IP_STR_IPV6) {
    struct sockaddr_in6 sin6;
    memset(&sin6, 0, sizeof(sin6));
    sin6.sin6_family = AF_INET6;
    
    char buffer[64];
    SockAddr2IpStr((struct sockaddr *)&sin6, buffer, sizeof(buffer));
}

TEST_F(IpUtilsTest, TEST_SOCK_ADDR2IP_HEX_STR_SUCCESS) {
    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(8080);
    inet_pton(AF_INET, "192.168.1.1", &sin.sin_addr);
    
    char buffer[32];
    SockAddr2IpHexStr((struct sockaddr *)&sin, buffer, sizeof(buffer));
    EXPECT_STREQ(buffer, "C0A80101:1F90");
}

TEST_F(IpUtilsTest, TEST_IP_HEX_STR2SOCKADDR_SUCCESS) {
    struct sockaddr addr;
    EXPECT_EQ(IpHexStr2SockAddr("C0A80101:1F90", &addr), HLC_OK);
    struct sockaddr_in *sin = (struct sockaddr_in *)&addr;
    EXPECT_EQ(sin->sin_family, AF_INET);
    EXPECT_EQ(ntohs(sin->sin_port), 8080);
}

TEST_F(IpUtilsTest, TEST_IP_HEX_STR2SOCKADDR_STRDUP_FAIL) {
    Stub stub;
    stub.set(strdup, StrdupFailMock);
    struct sockaddr addr;
    EXPECT_EQ(IpHexStr2SockAddr("C0A80101:1F90", &addr), HLC_ERR);
    stub.reset(strdup);
}

TEST_F(IpUtilsTest, TEST_IP_HEX_STR2SOCKADDR_NO_COLON) {
    struct sockaddr addr;
    EXPECT_EQ(IpHexStr2SockAddr("C0A801011F90", &addr), HLC_ERR);
}

TEST_F(IpUtilsTest, TEST_SOCK_ADDR_CMP_NULL) {
    struct sockaddr_in sin1, sin2;
    memset(&sin1, 0, sizeof(sin1));
    memset(&sin2, 0, sizeof(sin2));
    sin1.sin_family = AF_INET;
    sin2.sin_family = AF_INET;
    
    EXPECT_EQ(SockAddrCmp(NULL, (struct sockaddr *)&sin2), 0);
    EXPECT_EQ(SockAddrCmp((struct sockaddr *)&sin1, NULL), 0);
    EXPECT_EQ(SockAddrCmp(NULL, NULL), 0);
}

TEST_F(IpUtilsTest, TEST_SOCK_ADDR_CMP_SUCCESS) {
    struct sockaddr_in sin1, sin2;
    memset(&sin1, 0, sizeof(sin1));
    memset(&sin2, 0, sizeof(sin2));
    sin1.sin_family = AF_INET;
    sin2.sin_family = AF_INET;
    sin1.sin_port = htons(8080);
    sin2.sin_port = htons(8080);
    inet_pton(AF_INET, "192.168.1.1", &sin1.sin_addr);
    inet_pton(AF_INET, "192.168.1.1", &sin2.sin_addr);
    
    EXPECT_EQ(SockAddrCmp((struct sockaddr *)&sin1, (struct sockaddr *)&sin2), 1);
}

TEST_F(IpUtilsTest, TEST_SOCK_ADDR_CMP_PORT_DIFF) {
    struct sockaddr_in sin1, sin2;
    memset(&sin1, 0, sizeof(sin1));
    memset(&sin2, 0, sizeof(sin2));
    sin1.sin_family = AF_INET;
    sin2.sin_family = AF_INET;
    sin1.sin_port = htons(8080);
    sin2.sin_port = htons(8081);
    inet_pton(AF_INET, "192.168.1.1", &sin1.sin_addr);
    inet_pton(AF_INET, "192.168.1.1", &sin2.sin_addr);
    
    EXPECT_EQ(SockAddrCmp((struct sockaddr *)&sin1, (struct sockaddr *)&sin2), 0);
}

TEST_F(IpUtilsTest, TEST_SOCK_ADDR_CMP_IP_DIFF) {
    struct sockaddr_in sin1, sin2;
    memset(&sin1, 0, sizeof(sin1));
    memset(&sin2, 0, sizeof(sin2));
    sin1.sin_family = AF_INET;
    sin2.sin_family = AF_INET;
    sin1.sin_port = htons(8080);
    sin2.sin_port = htons(8080);
    inet_pton(AF_INET, "192.168.1.1", &sin1.sin_addr);
    inet_pton(AF_INET, "192.168.1.2", &sin2.sin_addr);
    
    EXPECT_EQ(SockAddrCmp((struct sockaddr *)&sin1, (struct sockaddr *)&sin2), 0);
}

TEST_F(IpUtilsTest, TEST_IS_MULTICAST_ADDR_IPV4) {
    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    inet_pton(AF_INET, "224.0.0.1", &sin.sin_addr);
    
    EXPECT_EQ(IsMulticastAddr((struct sockaddr *)&sin), 1);
}

TEST_F(IpUtilsTest, TEST_IS_MULTICAST_ADDR_NOT_IPV4) {
    struct sockaddr_in6 sin6;
    memset(&sin6, 0, sizeof(sin6));
    sin6.sin6_family = AF_INET6;
    
    EXPECT_EQ(IsMulticastAddr((struct sockaddr *)&sin6), 0);
}

TEST_F(IpUtilsTest, TEST_IS_MULTICAST_ADDR_STR_SUCCESS) {
    EXPECT_EQ(IsMulticastAddrStr("224.0.0.1"), true);
    EXPECT_EQ(IsMulticastAddrStr("239.255.255.255"), true);
}

TEST_F(IpUtilsTest, TEST_IS_MULTICAST_ADDR_STR_NULL) {
    EXPECT_EQ(IsMulticastAddrStr(NULL), false);
}

TEST_F(IpUtilsTest, TEST_IS_MULTICAST_ADDR_STR_INVALID) {
    Stub stub;
    stub.set(inet_pton, InetPtonFailMock);
    EXPECT_EQ(IsMulticastAddrStr("224.0.0.1"), false);
    stub.reset(inet_pton);
}

TEST_F(IpUtilsTest, TEST_IPV4_ADDR_COMPARATOR_LESS) {
    struct sockaddr_in sin1, sin2;
    memset(&sin1, 0, sizeof(sin1));
    memset(&sin2, 0, sizeof(sin2));
    inet_pton(AF_INET, "192.168.1.1", &sin1.sin_addr);
    inet_pton(AF_INET, "192.168.1.2", &sin2.sin_addr);
    
    EXPECT_EQ(Ipv4AddrComparator(&sin1, &sin2), -1);
}

TEST_F(IpUtilsTest, TEST_IPV4_ADDR_COMPARATOR_EQUAL) {
    struct sockaddr_in sin1, sin2;
    memset(&sin1, 0, sizeof(sin1));
    memset(&sin2, 0, sizeof(sin2));
    inet_pton(AF_INET, "192.168.1.1", &sin1.sin_addr);
    inet_pton(AF_INET, "192.168.1.1", &sin2.sin_addr);
    
    EXPECT_EQ(Ipv4AddrComparator(&sin1, &sin2), 0);
}

TEST_F(IpUtilsTest, TEST_IPV4_ADDR_COMPARATOR_GREATER) {
    struct sockaddr_in sin1, sin2;
    memset(&sin1, 0, sizeof(sin1));
    memset(&sin2, 0, sizeof(sin2));
    inet_pton(AF_INET, "192.168.1.2", &sin1.sin_addr);
    inet_pton(AF_INET, "192.168.1.1", &sin2.sin_addr);
    
    EXPECT_EQ(Ipv4AddrComparator(&sin1, &sin2), 1);
}

TEST_F(IpUtilsTest, TEST_IPV4_ADDR_STR_COMPARATOR_SUCCESS) {
    int res = 0;
    EXPECT_EQ(Ipv4AddrStrComparator("192.168.1.1", "192.168.1.2", &res), HLC_OK);
    EXPECT_EQ(res, -1);
}

TEST_F(IpUtilsTest, TEST_IPV4_ADDR_STR_COMPARATOR_INET_PTON_FAIL) {
    Stub stub;
    stub.set(inet_pton, InetPtonFailMock);
    int res = 0;
    EXPECT_EQ(Ipv4AddrStrComparator("192.168.1.1", "192.168.1.2", &res), HLC_ERR);
    stub.reset(inet_pton);
}

TEST_F(IpUtilsTest, TEST_IPV4_ADDR_STR_RANGE_SIZE_SUCCESS) {
    EXPECT_EQ(Ipv4AddrStrRangeSize("192.168.1.1", "192.168.1.3"), 3);
    EXPECT_EQ(Ipv4AddrStrRangeSize("192.168.1.1", "192.168.1.1"), 1);
}

TEST_F(IpUtilsTest, TEST_IPV4_ADDR_STR_RANGE_SIZE_INVALID_ORDER) {
    EXPECT_EQ(Ipv4AddrStrRangeSize("192.168.1.3", "192.168.1.1"), -1);
}

TEST_F(IpUtilsTest, TEST_IPV4_ADDR_STR_RANGE_SIZE_INET_PTON_FAIL) {
    Stub stub;
    stub.set(inet_pton, InetPtonFailMock);
    EXPECT_EQ(Ipv4AddrStrRangeSize("192.168.1.1", "192.168.1.3"), -1);
    stub.reset(inet_pton);
}

TEST_F(IpUtilsTest, TEST_IS_VALID_UDP_REMOTE_MULTICAST_SADDR_SUCCESS) {
    in_addr_t validAddr = g_hlcConfig->minMulticastIp.addr.s_addr;
    EXPECT_EQ(IsValidUdpRemoteMulticastSAddr(validAddr), true);
}

TEST_F(IpUtilsTest, TEST_IS_VALID_UDP_REMOTE_MULTICAST_SADDR_OUT_OF_RANGE) {
    EXPECT_EQ(IsValidUdpRemoteMulticastSAddr(0xFFFFFFFF), false);
}
