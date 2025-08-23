/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: UDP ut用例
* Created: 2025/08/23
*/
#include <sys/socket.h>
#include <arpa/inet.h>
#include <string>
#include "gtest/gtest.h"
#include "socket_mgr.h"
#include "udp_mgr.h"
#include "validation_utils.h"
#include "socket_def.h"
#include "ubs_mem_def.h"
#include "socket_mgr.h"
#include "stub.h"
#include "udp_sock_def.h"
#include "sock_unix.h"
#include "udp_test.h"

#ifdef __cplusplus
extern "C" {
#endif
STATIC INLINE void SockAddr2IpStr(const struct sockaddr *addr, char *buffer, size_t bufLen);
STATIC RETURN_CODE IpStr2SockAddr(const char *ipstr, struct sockaddr *addr);
STATIC INLINE int SockAddrCmp(const struct sockaddr *addr1, const struct sockaddr *addr2);
STATIC INLINE RETURN_CODE FindTrx(const UdpSocket *udpSock, const struct sockaddr *addr, UbrTrx **trxPtr);
STATIC RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr, UbrTrx * const trx);
STATIC RETURN_CODE RequestNewConnection(UdpSocket * const udpSock, const struct sockaddr *addr, UbrTrx **sockTrx);
STATIC RETURN_CODE AcceptNewConnection(UdpSocket * const udpSock);
STATIC int FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen);
#ifdef __cplusplus
}
#endif
#define BUF_LEN 16
UbrListener *listener =NULL;
RETURN_CODE UT_UbrTrxConnect(const char *listenerName, const char *localName, const uint32_t fd, UbrTrx **ubrTrxPtr)
{
    UNREFERENCE_PARAM(listenerName);
    UNREFERENCE_PARAM(localName);
    UNREFERENCE_PARAM(fd);

    *ubrTrxPtr = (UbrTrx *)malloc(sizeof(UbrTrx));
    resources[curSlot++] = (void *)*ubrTrxPtr;
    return HLC_OK;
}

int UT_UbrTrxSend(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(buf);
    UNREFERENCE_PARAM(bufLen);

    return bufLen;
}

RETURN_CODE UT_UbrListernerAccept(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr)
{
    UNREFERENCE_PARAM(listener);
    UNREFERENCE_PARAM(fd);
    *ubrTrxPtr = (UbrTrx *)malloc(sizeof(UbrTrx));
    strcpy((*ubrTrxPtr)->remoteShm.name, "127.0.0.1:5050_CLIENT");
    resources[curSlot++] = (void *)*ubrTrxPtr;
    return HLC_OK;
}

UbrListener *UT_UbrListenerCreate(const char *listenerName, const uint32_t fd)
{
    listener = (UbrListener *)malloc(sizeof(UbrListener));
    listener->listenerShm.fd = fd;
    return listener;
}

int UT_UbrTrxRecv(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(buf);
    return bufLen;
}

static int ConstructSockAddr(struct sockaddr_in * const addr, char *ip, uint16_t port);
TEST_F(UdpTest, UDP_CREATE_TEST) {
    int fd = sys_socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GE(fd, 0);
    Socket *sock = NULL;
    RETURN_CODE ret = UdpSocketCreate(&sock, fd, AF_INET, 0);
    g_socketMgr.table[fd] = sock;
    EXPECT_EQ(ret, HLC_OK);
    EXPECT_EQ(sock->fd, fd);
    EXPECT_EQ(sock->status, SOCKET_STATUS_CREATED);
    free(g_socketMgr.table[fd]);
    g_socketMgr.table[fd] = NULL;
    close(fd);
}

TEST_F(UdpTest, UDP_CONNECT_TEST) {
    int fd = sys_socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GE(fd, 0);
    Socket *sock = NULL;
    RETURN_CODE retCode = UdpSocketCreate(&sock, fd, AF_INET, 0);
    g_socketMgr.table[fd] = sock;
    EXPECT_EQ(retCode, HLC_OK);
    EXPECT_EQ(sock->fd, fd);
    EXPECT_EQ(sock->status, SOCKET_STATUS_CREATED);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 8080;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    UdpSocket *udpSock = (UdpSocket *)g_socketMgr.table[fd];
    UdpSocketConnect(udpSock, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));

    char remoteAddr[IP_MAX_SIZE];
    struct sockaddr_in *sin = (struct sockaddr_in *)&udpSock->sock.remoteAddr;
    if (inet_ntop(AF_INET, &sin->sin_addr, remoteAddr, IP_MAX_SIZE) == NULL) {
        printf("Failed to convert addr to str ip\n");
    }
    EXPECT_STREQ(ip, remoteAddr);

    free(g_socketMgr.table[fd]);
    g_socketMgr.table[fd] = NULL;
    close(fd);
}

TEST_F(UdpTest, UDP_HELPER_CONVERTOR_TEST) {
    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t port = 1010;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    char ipStr[MAX_SHM_NAME_LENGTH];
    SockAddr2IpStr((const struct sockaddr *)&addr, ipStr, MAX_SHM_NAME_LENGTH);
    printf("current ip str is %s\n", ipStr);
    EXPECT_STREQ(ipStr, "127.0.0.1:1010");

    struct sockaddr addr2;
    struct sockaddr_in *sinPtr = (struct sockaddr_in *)&addr2;
    sinPtr->sin_family = AF_INET;
    RETURN_CODE retc = IpStr2SockAddr(ipStr, &addr2);
    ASSERT_EQ(retc, HLC_OK);

    int result = SockAddrCmp((const struct sockaddr *)&addr, &addr2);
    EXPECT_EQ(result, 1);
}

TEST_F(UdpTest, UDP_MOCK_RECV_TEST) {
    Stub stub;
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxRecv, UT_UbrTrxRecv);

    uint8_t buf[BUF_LEN];
    ssize_t size = UdpSocketRecv(NULL, buf, BUF_LEN, 0);
    EXPECT_EQ(size, -1);

    UdpSocket sock;
    memset(&sock, 0, sizeof(sock));

    struct sockaddr_in sin;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    ConstructSockAddr(&sin, ip, 5050);
    memcpy_s(&sock.sock.remoteAddr, sizeof(sock.sock.remoteAddr), &sin, sizeof(sin));
    sock.sock.remoteAddrLen = sizeof(sin);

    size = UdpSocketRecv(&sock, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);
    free(listener);
    listener = NULL;
}

TEST_F(UdpTest, UDP_MOCK_RECVFROM_TEST) {
    Stub stub;
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxRecv, UT_UbrTrxRecv);
    
    uint8_t buf[BUF_LEN];
    struct sockaddr srcAddr ={0};
    socklen_t len = 0;
    ssize_t size = UdpSocketRecvfrom(NULL, buf, BUF_LEN, 0, &srcAddr, &len);
    EXPECT_EQ(size, -1);

    UdpSocket sock;
    memset(&sock, 0, sizeof(sock));

    struct sockaddr_in sin;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    ConstructSockAddr(&sin, ip, 5050);
    memcpy_s(&sock.sock.remoteAddr, sizeof(sock.sock.remoteAddr), &sin, sizeof(sin));
    sock.sock.remoteAddrLen = sizeof(sin);

    size = UdpSocketRecvfrom(&sock, buf, BUF_LEN, 0, &srcAddr, &len);
    EXPECT_EQ(size, BUF_LEN);
    free(listener);
    listener = NULL;
}

TEST_F(UdpTest, UDP_MOCK_SEND_TEST) {
    Stub stub;
    stub.set(UbrTrxConnect, UT_UbrTrxConnect);
    stub.set(UbrTrxSend, UT_UbrTrxSend);

    uint8_t buf[BUF_LEN];
    ssize_t size = UdpSocketSend(NULL, buf, BUF_LEN, 0);
    EXPECT_EQ(size, -1);

    UdpSocket sock;
    memset(&sock, 0, sizeof(sock));

    struct sockaddr_in sin;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    ConstructSockAddr(&sin, ip, 5050);
    memcpy_s(&sock.sock.remoteAddr, sizeof(sock.sock.remoteAddr), &sin, sizeof(sin));
    sock.sock.remoteAddrLen = sizeof(sin);
    sock.connectedAddrSet = 1;

    size = UdpSocketSend(&sock, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);
}

TEST_F(UdpTest, UDP_MOCK_MULTI_SEND_TEST) {
    Stub stub;
    stub.set(UbrTrxConnect, UT_UbrTrxConnect);
    stub.set(UbrTrxSend, UT_UbrTrxSend);

    UdpSocket sock;
    memset(&sock, 0, sizeof(sock));

    struct sockaddr_in sin;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    ConstructSockAddr(&sin, ip, 5050);
    memcpy_s(&sock.sock.remoteAddr, sizeof(sock.sock.remoteAddr), &sin, sizeof(sin));
    sock.sock.remoteAddrLen = sizeof(sin);
    sock.connectedAddrSet = 1;

    struct sockaddr_in sin2;
    char ip2[IP_MAX_SIZE] = "127.0.0.1";
    ConstructSockAddr(&sin2, ip2, 6060);

    uint8_t buf[BUF_LEN];
    ssize_t size = UdpSocketSend(&sock, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);
    size = UdpSocketSend(&sock, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);

    size = UdpSocketSendTo(&sock, buf, BUF_LEN, 0, (const struct sockaddr *)&sin2, sizeof(sin2));
    EXPECT_EQ(size, BUF_LEN);
}

TEST_F(UdpTest, UDP_MOCK_CONNECT_RECV_TEST) {
    int fd = sys_socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GE(fd, 0);
    Socket *sock = NULL;
    RETURN_CODE retCode = UdpSocketCreate(&sock, fd, AF_INET, 0);
    g_socketMgr.table[fd] = sock;
    EXPECT_EQ(retCode, HLC_OK);
    EXPECT_EQ(sock->fd, fd);
    EXPECT_EQ(sock->status, SOCKET_STATUS_CREATED);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 5050;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    UdpSocket *udpSock = (UdpSocket *)g_socketMgr.table[fd];
    UdpSocketConnect(udpSock, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));

    Stub stub;
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxRecv, UT_UbrTrxRecv);

    uint8_t buf[BUF_LEN];
    ssize_t size = UdpSocketRecv(udpSock, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);

    struct sockaddr srcAddr;
    socklen_t sockLen;
    size = UdpSocketRecvfrom(udpSock, buf, BUF_LEN, 0, &srcAddr, &sockLen);
    EXPECT_EQ(size, BUF_LEN);
}

static int ConstructSockAddr(struct sockaddr_in * const addr, char *ip, uint16_t port)
{
    addr->sin_family = AF_INET;
    if (inet_pton(AF_INET, ip, &addr->sin_addr) <= 0) {
        printf("Failed to transfer ip str to addr\n");
        return -1;
    }
    addr->sin_port = htons(port);
    return 0;
}