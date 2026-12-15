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
#include <sys/socket.h>
#include <arpa/inet.h>
#include <semaphore.h>
#include <string>
#include <pthread.h>
#include "gtest/gtest.h"
#include "socket_mgr.h"
#include "udp_mgr.h"
#include "validation_utils.h"
#include "socket_def.h"
#include "latency_mgr.h"
#include "ubs_mem_def.h"
#include "shm_ubs.h"
#include "shm_mgr.h"
#include "securec.h"
#include "socket_mgr.h"
#include "ip_utils.h"
#include "stub.h"
#include "common_stub.h"
#include "udp_sock_def.h"
#include "sock_unix.h"
#include "udp_utils.h"
#include "udp_mcast.h"
#include "udp_test.h"
#include "port_mgr.h"
#include "ubr_trx.h"
#include "ubr_mgr.h"

#define BUF_LEN 16
#define NODE_IN_MULTICAST_GROUP 2
#define UDP_UNICAST_SERVER_PORT 50050
RETURN_CODE UT_UbrTrxConnect(const char *listenerName, const char *localName, const uint32_t fd, UbrTrx **ubrTrxPtr,
    const UbrTrxType type, uint32_t isLocal)
{
    UNREFERENCE_PARAM(listenerName);
    UNREFERENCE_PARAM(localName);
    UNREFERENCE_PARAM(fd);
    UNREFERENCE_PARAM(type);

    *ubrTrxPtr = (UbrTrx *)malloc(sizeof(UbrTrx));
    (void)memset(*ubrTrxPtr, 0, sizeof(UbrTrx));
    strcpy((*ubrTrxPtr)->localShm.name, "HLC_7F000001:C380_1_7F000001:C382_2_C");
    return HLC_OK;
}

sem_t *UT_sem_open_fail()
{
    return SEM_FAILED;
}
RETURN_CODE UT_UbrTrxMultiConnect(const char *listenerName, const char *localName,
    const uint32_t fd, UbrTrx **ubrTrxPtr, const UbrTrxType type, uint32_t isLocal)
{
    UNREFERENCE_PARAM(listenerName);
    UNREFERENCE_PARAM(localName);
    UNREFERENCE_PARAM(fd);
    UNREFERENCE_PARAM(type);

    *ubrTrxPtr = (UbrTrx *)malloc(sizeof(UbrTrx));
    (void)memset(*ubrTrxPtr, 0, sizeof(UbrTrx));
    strcpy((*ubrTrxPtr)->localShm.name, "HLC_7F000001:C380_1_E1000001:C38C_2_C");
    /* 与 AcquireUbrTrxFromMgrLocked 的真实初始化保持一致，使 MulticastTrxIsLive 判定为存活；
     * addr 必须是可访问内存，不能用 0x1 之类的假地址，否则 ARM64 上原子访问会触发 SIGBUS。 */
    static uint8_t utMultiTrxShm[SHM_ALLOC_SIZE];
    (*ubrTrxPtr)->localShm.addr = utMultiTrxShm;
    ATOMIC_STORE((*ubrTrxPtr)->closeCnt, MAX_CLOSE_COUNT);
    ATOMIC_STORE((*ubrTrxPtr)->closeState, UBR_CLOSE_FIRST);
    return HLC_OK;
}
RETURN_CODE UT_CheckJoinedStatus(uint32_t nodeNum, uint32_t rangeIndex, uint32_t realPort)
{
    UNREFERENCE_PARAM(rangeIndex);
    UNREFERENCE_PARAM(realPort);

    return nodeNum == NODE_IN_MULTICAST_GROUP ? HLC_OK : MPA_UDP_STATUS_NOT_JOINED;
}

int UT_UbrTrxSend(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(buf);
    UNREFERENCE_PARAM(bufLen);

    return bufLen;
}

ssize_t UT_UbrTrxSendmsg(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    UNREFERENCE_PARAM(trx);
    ssize_t retSize = 0;
    for (int i = 0; i < iovcnt; i++) {
        retSize += iov->iov_len;
    }
    return retSize;
}

RETURN_CODE UT_UbrListernerAccept(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr, const UbrTrxType type)
{
    UNREFERENCE_PARAM(listener);
    UNREFERENCE_PARAM(fd);
    UNREFERENCE_PARAM(type);
    *ubrTrxPtr = (UbrTrx *)malloc(sizeof(UbrTrx));
    (void)memset(*ubrTrxPtr, 0, sizeof(UbrTrx));
    strcpy((*ubrTrxPtr)->remoteShm.name, "HLC_7F000001:C380_7F000001:C382_S");
    return HLC_OK;
}
RETURN_CODE UT_UbrListenerMulticastAccept(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr,
    const UbrTrxType type)
{
    /* try accpet 方法如何区分组播单播？ */
    UNREFERENCE_PARAM(listener);
    UNREFERENCE_PARAM(fd);
    UNREFERENCE_PARAM(type);
    *ubrTrxPtr = (UbrTrx *)malloc(sizeof(UbrTrx));
    (void)memset(*ubrTrxPtr, 0, sizeof(UbrTrx));
    strcpy((*ubrTrxPtr)->remoteShm.name, "HLC_7F000001:C380_1_E1000001:C38C_2_S");
    strcpy((*ubrTrxPtr)->localShm.name, "HLC_7F000001:C380_1_E1000001:C38C_2_C");
    /* 与真实 trx 初始化保持一致，使 MulticastTrxIsLive 判定为存活 */
    static uint8_t utMultiAcceptShm[SHM_ALLOC_SIZE];
    (*ubrTrxPtr)->localShm.addr = utMultiAcceptShm;
    ATOMIC_STORE((*ubrTrxPtr)->closeCnt, MAX_CLOSE_COUNT);
    ATOMIC_STORE((*ubrTrxPtr)->closeState, UBR_CLOSE_FIRST);
    return HLC_OK;
}

UbrListener *UT_UbrListenerCreate(const char *listenerName, const uint32_t fd)
{
    (void)listenerName;
    UbrListener *listener = NULL;
    RETURN_CODE rc = AcquireUbrListenerFromMgr(&listener);
    if (rc != HLC_OK) {
        return NULL;
    }
    listener->listenerShm.fd = fd;
    return listener;
}

int UT_UbrTrxRecv(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(buf);
    return bufLen;
}

ssize_t UT_UbrTrxRecvmsg(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    UNREFERENCE_PARAM(iov);
    ssize_t total = 0;
    for (int i = 0; i < iovcnt; i++) {
        total += iov[i].iov_len;
    }
    return total;
}

int UT_UbrTrxRecvBlockMode(UbrTrx *trx, uint8_t *dest, uint32_t bufLen)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(dest);
    return bufLen;
}

RETURN_CODE UT_UbrTrxClose(UbrTrx *trx)
{
    free(trx);
    return HLC_OK;
}

RETURN_CODE UT_CheckConnectedStatus(uint32_t nodeNum, uint32_t rangeIdex, uint32_t portIndex)
{
    UNREFERENCE_PARAM(rangeIdex);
    UNREFERENCE_PARAM(portIndex);
    return nodeNum == NODE_IN_MULTICAST_GROUP ? HLC_OK : MPA_UDP_STATUS_NOT_CONNECTED;
}

RETURN_CODE UT_UbrListenerDestroy(UbrListener *listener)
{
    if (listener == NULL) {
        return HLC_OK;
    }
    return ReleaseUbrListenerFromMgr(listener);
}

void *UT_calloc_fail(size_t nelem, size_t elsize)
{
    return NULL;
}

int UT_pthread_rwlock_init_fail(pthread_rwlock_t *lock, const pthread_rwlockattr_t attr)
{
    return -1;
}

bool UT_IsPortReuse(UdpSocket * const sock, const struct sockaddr_in *addr, bool isLocal)
{
    return false;
}

RETURN_CODE UT_CreateMulticastStatusTable(void)
{
    return HLC_ERR;
}
static int ConstructSockAddr(struct sockaddr_in * const addr, char *ip, uint16_t port);

TEST_F(UdpTest, UDP_SOCKET_CREATE_FAILED) {
    Stub stub;
    stub.set(InitUdpSocketRdList, ReturnHlcError);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
    stub.reset(InitUdpSocketRdList);

    stub.set(InitUdpSocketTrxTable, ReturnHlcError);
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
    stub.reset(InitUdpSocketTrxTable);

    stub.set(InitUdpSocketConnectStatusTable, ReturnHlcError);
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
    stub.reset(InitUdpSocketConnectStatusTable);

    stub.set(CreateMulticastStatusTable, ReturnHlcError);
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
    stub.reset(CreateMulticastStatusTable);

    stub.set(AcquireFileLock, ReturnHlcError);
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
    stub.reset(AcquireFileLock);

    stub.set(sprintf_s, ReturnOsFail);
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
    stub.reset(sprintf_s);

    stub.set(ShmLocalCalloc, ReturnHlcError);
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
    stub.reset(ShmLocalCalloc);

    stub.set(ShmLocalCalloc, ReturnShmExist);
    stub.set(ShmLocalMmap, ReturnHlcError);
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
    stub.reset(ShmLocalMmap);
    stub.reset(ShmLocalCalloc);

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_GT(fd, 0);
    stub.set(ShmLocalFree, ReturnHlcError);
    close(fd);
    stub.reset(ShmLocalFree);
}

TEST_F(UdpTest, UDP_SENDMSG_MULTICAST_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    int mfd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    ASSERT_GT(mfd, 0);

    Stub stub;
    stub.set(UbrTrxSendmsg, UT_UbrTrxSendmsg);
    stub.set(UbrTrxConnect, UT_UbrTrxMultiConnect);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(UbrListenerAccept, UT_UbrListenerMulticastAccept);
    stub.set(IsPortReuse, UT_IsPortReuse);

    struct sockaddr_in destAddr;
    char ip[IP_MAX_SIZE] = "225.0.0.1";
    uint16_t serverPort = UDP_UNICAST_SERVER_PORT;
    ConstructSockAddr(&destAddr, ip, serverPort);
    int ret = bind(mfd, (struct sockaddr *)&destAddr, sizeof(destAddr));
    ASSERT_GT(mfd, 0);

    struct ip_mreq mreq;
    mreq.imr_multiaddr.s_addr = inet_addr("225.0.0.1");
    g_hlcConfig->nodeLocation = 2;
    ret = setsockopt(mfd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));
    ASSERT_EQ(ret, 0);
    sleep(1);
    g_hlcConfig->nodeLocation = 1;

    struct iovec iov[1];
    char message[] = "Hello UDP!";
    iov[0].iov_base = message;
    iov[0].iov_len = strlen(message);

    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_name = &destAddr;          // 目标地址
    msg.msg_namelen = sizeof(destAddr);
    msg.msg_iov = iov;                  // 数据缓冲区数组
    msg.msg_iovlen = 1;   

    ssize_t retSize = sendmsg(fd, &msg, 0);

    EXPECT_GT(retSize, 0);

    close(fd);
    close(mfd);
}

TEST_F(UdpTest, UDP_CREATE_TEST) {
    RETURN_CODE ret = UdpSocketCreate(NULL, 0, 0, 0);
    EXPECT_EQ(ret, HLC_ERR);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    Socket *sock = g_socketMgr.table[fd];
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->fd, fd);
    EXPECT_EQ(sock->status, SOCKET_STATUS_CREATED);
    close(fd);
    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {
        usleep(100);
    }
}

TEST_F(UdpTest, RDLIST_INIT_FAILED) {
    RETURN_CODE ret = InitUdpSocketRdList(NULL);
    EXPECT_EQ(ret, HLC_ERR);

    UdpTrxRdlist list = {0};
    Stub stub;
    stub.set(calloc, ReturnNull);
    ret = InitUdpSocketRdList(&list);
    EXPECT_EQ(ret, HLC_ERR);
}

TEST_F(UdpTest, DESTROY_FAILED) {
    DestroyUdpSocketRdlist(NULL);
}

TEST_F(UdpTest, TRX_TABLE_INIT_FAILED) {
    RETURN_CODE ret = InitUdpSocketTrxTable(NULL);
    EXPECT_EQ(ret, HLC_ERR);

    UdpTrxTable list = {0};
    Stub stub;
    stub.set(calloc, ReturnNull);
    ret = InitUdpSocketTrxTable(&list);
    EXPECT_EQ(ret, HLC_ERR);
}
TEST_F(UdpTest, INDEX_TO_IP_TEST) {
    struct sockaddr localAddr;

    RETURN_CODE retCode = Index2Ip(105, 0, &localAddr);
    EXPECT_EQ(retCode, HLC_OK);

    Stub stub;
    stub.set(inet_pton, ReturnOsFail);
    retCode = Index2Ip(105, 0, &localAddr);
    EXPECT_EQ(retCode, HLC_ERR);

    stub.reset(inet_pton);
    retCode = Index2Ip(50, 0, &localAddr);
    EXPECT_EQ(retCode, HLC_OK);

    stub.set(inet_pton, ReturnOsFail);
    retCode = Index2Ip(50, 0, &localAddr);
    EXPECT_EQ(retCode, HLC_ERR);
}
TEST_F(UdpTest, UDP_CONNECT_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->sock.fd, fd);
    EXPECT_EQ(sock->sock.status, SOCKET_STATUS_CREATED);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 50001;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    connect(fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));

    char remoteAddr[IP_MAX_SIZE];
    struct sockaddr_in *sin = (struct sockaddr_in *)&sock->sock.remoteAddr;
    if (inet_ntop(AF_INET, &sin->sin_addr, remoteAddr, IP_MAX_SIZE) == NULL) {
        printf("Failed to convert addr to str ip\n");
    }
    EXPECT_STREQ(ip, remoteAddr);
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

    int result = SockAddrCmp((const struct sockaddr *)&addr, (const struct sockaddr *)&addr);
    EXPECT_EQ(result, 1);
}

TEST_F(UdpTest, UDP_ADDR_IP_HEX_STR_TEST) {
    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE] = "255.255.255.255";
    uint16_t port = 65535;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    char ipStr[MAX_SHM_NAME_LENGTH];
    SockAddr2IpHexStr((const struct sockaddr *)&addr, ipStr, MAX_SHM_NAME_LENGTH);
    printf("current ip str is %s\n", ipStr);
    EXPECT_STREQ(ipStr, "FFFFFFFF:FFFF");
}

TEST_F(UdpTest, UDP_MOCK_RECV_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->sock.fd, fd);
    EXPECT_EQ(sock->sock.status, SOCKET_STATUS_CREATED);

    Stub stub;
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxRecv, UT_UbrTrxRecv);
    stub.set(UbrTrxRecvBlockMode, UT_UbrTrxRecvBlockMode);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    struct sockaddr_in localAddr;
    char localIp[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t localPort = 50048;
    uint8_t localBuf[BUF_LEN];
    int ret = ConstructSockAddr(&localAddr, localIp, localPort);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);
    uint8_t buf[BUF_LEN];
    ssize_t size = UdpSocketRecv(NULL, buf, BUF_LEN, 0);
    EXPECT_EQ(size, -1);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 50050;
    ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    connect(fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));

    size = UdpSocketRecv(sock, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);
    close(fd);
}

TEST_F(UdpTest, UDP_MOCK_RECVFROM_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->sock.fd, fd);
    EXPECT_EQ(sock->sock.status, SOCKET_STATUS_CREATED);

    Stub stub;
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxRecv, UT_UbrTrxRecv);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrTrxRecvBlockMode, UT_UbrTrxRecvBlockMode);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy); 
    struct sockaddr_in localAddr;
    char localIp[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t localPort = 50048;
    uint8_t localBuf[BUF_LEN];
    int ret = ConstructSockAddr(&localAddr, localIp, localPort);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);
    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 50050;
    ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    connect(fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));

    uint8_t buf[BUF_LEN];
    struct sockaddr srcAddr ={0};
    socklen_t len = 0;
    ssize_t size = recvfrom(fd, buf, BUF_LEN, 0, &srcAddr, &len);
    EXPECT_EQ(size, BUF_LEN);
    close(fd);
}

TEST_F(UdpTest, UDP_MOCK_SEND_TEST) {
    ssize_t size = UdpSocketSendTo(NULL, NULL, 0, 0, NULL, 0);
    EXPECT_EQ(size, -1);
    EXPECT_EQ(errno, EBADF);

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->sock.fd, fd);
    EXPECT_EQ(sock->sock.status, SOCKET_STATUS_CREATED);

    Stub stub;
    stub.set(UbrTrxConnect, UT_UbrTrxConnect);
    stub.set(UbrTrxSend, UT_UbrTrxSend);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 50050;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    connect(fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));
    uint8_t buf[BUF_LEN];
    size = send(fd, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);

    close(fd);
}

TEST_F(UdpTest, UDP_MOCK_MULTI_SEND_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->sock.fd, fd);
    EXPECT_EQ(sock->sock.status, SOCKET_STATUS_CREATED);

    Stub stub;
    stub.set(UbrTrxConnect, UT_UbrTrxConnect);
    stub.set(UbrTrxSend, UT_UbrTrxSend);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    uint8_t buf[BUF_LEN];
    ssize_t size = send(fd, buf, BUF_LEN, 0);
    EXPECT_EQ(size, -1);
    EXPECT_EQ(errno, EDESTADDRREQ);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 50050;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    connect(fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));

    size = send(fd, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);

    struct sockaddr_in sin2;
    char ip2[IP_MAX_SIZE] = "127.0.0.1";
    ConstructSockAddr(&sin2, ip2, 50060);

    size = sendto(fd, buf, BUF_LEN, 0, (const struct sockaddr *)&sin2, sizeof(sin2));
    EXPECT_EQ(size, BUF_LEN);
    close(fd);
}

TEST_F(UdpTest, UDP_MOCK_MULTI_RECV_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->sock.fd, fd);
    EXPECT_EQ(sock->sock.status, SOCKET_STATUS_CREATED);

    Stub stub;
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxRecv, UT_UbrTrxRecv);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);

    uint8_t buf[BUF_LEN];
    ssize_t size = recv(fd, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);

    struct sockaddr_in sin = {0};
    socklen_t len = 0;
    size = recvfrom(fd, buf, BUF_LEN, 0, (struct sockaddr *)&sin, &len);
    EXPECT_EQ(size, BUF_LEN);

    close(fd);
}

TEST_F(UdpTest, UDP_MOCK_ADD_MEMERSHIP_RECV_TEST) {
    InitFdStats(0);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);

    struct sockaddr bindAddr;
    IpPortStr2SockAddr("127.0.0.1:50101", &bindAddr);
    int ret = bind(fd, &bindAddr, sizeof(bindAddr));
    EXPECT_EQ(ret, 0);
    struct sockaddr_in sin;
    char ip[IP_MAX_SIZE] = "225.0.0.1";
    ConstructSockAddr(&sin, ip, 50062);
    struct ip_mreq mreq;
    mreq.imr_multiaddr.s_addr = sin.sin_addr.s_addr;


    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->sock.fd, fd);
    EXPECT_EQ(sock->sock.status, SOCKET_STATUS_BIND);

    Stub stub;
    stub.set(UbrListenerAccept, UT_UbrListenerMulticastAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxRecv, UT_UbrTrxRecv);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    ret = setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));
    ASSERT_EQ(ret, 0);

    uint8_t buf[BUF_LEN];
    ssize_t size = recv(fd, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);
    ret = setsockopt(fd, IPPROTO_IP, IP_DROP_MEMBERSHIP, &mreq, sizeof(mreq));
    ASSERT_EQ(ret, 0);
    close(fd);
}

TEST_F(UdpTest, UDP_MOCK_MULTICAST_SEND_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    int memFd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    UdpSocket *memSock = (UdpSocket *)g_socketMgr.table[memFd];

    struct sockaddr bindAddr;
    IpPortStr2SockAddr("127.0.0.1:50061", &bindAddr);
    int ret = bind(memFd, &bindAddr, sizeof(bindAddr));
    EXPECT_GT(fd, 0);
    EXPECT_EQ(sock->sock.fd, fd);
    EXPECT_EQ(sock->sock.status, SOCKET_STATUS_CREATED);

    Stub stub;
    stub.set(UbrTrxConnect, UT_UbrTrxMultiConnect);
    stub.set(UbrTrxSend, UT_UbrTrxSend);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    struct ip_mreq mreq;
    mreq.imr_multiaddr.s_addr = inet_addr("225.0.0.1");
    g_hlcConfig->nodeLocation = 2;
    ret = setsockopt(memFd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));
    g_hlcConfig->nodeLocation = 1;

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "225.0.0.1";
    uint16_t port = 50061;
    ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    connect(fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));
    uint8_t buf[BUF_LEN];
    ssize_t size = send(fd, buf, BUF_LEN, 0);
    EXPECT_EQ(size, BUF_LEN);
  
    close(fd);
    close(memFd);
    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {
        usleep(1000);
    }
}

TEST_F(UdpTest, UDP_CREATE_SOCKET_FAILED) {
    Stub stub;
    stub.set(calloc, UT_calloc_fail);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);

    stub.set(CreateMulticastStatusTable, UT_CreateMulticastStatusTable);
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    EXPECT_EQ(fd, -1);
}

TEST_F(UdpTest, UDP_SENDMSG_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxSendmsg, UT_UbrTrxSendmsg);
    stub.set(UbrTrxConnect, UT_UbrTrxConnect);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    struct sockaddr_in destAddr;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t serverPort = UDP_UNICAST_SERVER_PORT;
    ConstructSockAddr(&destAddr, ip, serverPort);

    struct iovec iov[1];
    char message[] = "Hello UDP!";
    iov[0].iov_base = message;
    iov[0].iov_len = strlen(message);

    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_name = &destAddr;          // 目标地址
    msg.msg_namelen = sizeof(destAddr);
    msg.msg_iov = iov;                  // 数据缓冲区数组
    msg.msg_iovlen = 1;

    ssize_t ret = sendmsg(fd, &msg, 0);
    EXPECT_GT(ret, 0);
    close(fd);
}

TEST_F(UdpTest, UDP_SENDTO_UBR_CONNECT_FAIL_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxSend, UT_UbrTrxSend);
    stub.set(UbrTrxConnect, ReturnHlcError);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);

    struct sockaddr_in destAddr;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t serverPort = UDP_UNICAST_SERVER_PORT;
    ConstructSockAddr(&destAddr, ip, serverPort);

    struct iovec iov[1];
    char message[11] = "Hello UDP!";
    ssize_t sendSize = sendto(fd, message, 11, 0, (const struct sockaddr *)&destAddr, sizeof(destAddr));
    EXPECT_GT(sendSize, 0);

    stub.reset(UbrTrxConnect);
    stub.set(UbrTrxConnect, ReturnHlcOk);
    stub.set(AddTrx, ReturnHlcError);
    sendSize = sendto(fd, message, 11, 0, (const struct sockaddr *)&destAddr, sizeof(destAddr));
    EXPECT_EQ(sendSize, -1);
    close(fd);
}

TEST_F(UdpTest, UDP_SENDMSG_UBR_CONNECT_FAIL_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxSendmsg, UT_UbrTrxSendmsg);
    stub.set(UbrTrxConnect, ReturnHlcError);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    struct sockaddr_in destAddr;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t serverPort = UDP_UNICAST_SERVER_PORT;
    ConstructSockAddr(&destAddr, ip, serverPort);

    struct iovec iov[1];
    char message[] = "Hello UDP!";
    iov[0].iov_base = message;
    iov[0].iov_len = strlen(message);

    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_name = &destAddr;          // 目标地址
    msg.msg_namelen = sizeof(destAddr);
    msg.msg_iov = iov;                  // 数据缓冲区数组
    msg.msg_iovlen = 1;

    ssize_t ret = sendmsg(fd, &msg, 0);

    EXPECT_GT(ret, 0);

    stub.reset(UbrTrxConnect);
    stub.set(UbrTrxConnect, ReturnHlcOk);
    stub.set(AddTrx, ReturnHlcError);
    ret = sendmsg(fd, &msg, 0);
    EXPECT_EQ(ret, -1);
    close(fd);
}


TEST_F(UdpTest, UDP_SENDMMSG_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxSendmsg, UT_UbrTrxSendmsg);
    stub.set(UbrTrxConnect, UT_UbrTrxConnect);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    struct sockaddr_in destAddr;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t serverPort = UDP_UNICAST_SERVER_PORT;
    ConstructSockAddr(&destAddr, ip, serverPort);

    struct mmsghdr mhdr[1] = {0};

    struct iovec iov[1];
    char message[] = "Hello UDP!";
    iov[0].iov_base = message;
    iov[0].iov_len = strlen(message);

    mhdr[0].msg_hdr.msg_name = &destAddr;          // 目标地址
    mhdr[0].msg_hdr.msg_namelen = sizeof(destAddr);
    mhdr[0].msg_hdr.msg_iov = iov;                  // 数据缓冲区数组
    mhdr[0].msg_hdr.msg_iovlen = 1;

    int sucCnt = sendmmsg(fd, mhdr, 1, 0);
    EXPECT_EQ(sucCnt, 1);
    EXPECT_GT(mhdr[0].msg_len, 0);
    close(fd);
}


TEST_F(UdpTest, UDP_RECVMSG_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxRecvmsg, UT_UbrTrxRecvmsg);
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);

    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t localPort = 50048;
    int ret = ConstructSockAddr(&localAddr, localIpStr, localPort);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    char buffer[BUF_LEN] = {0};
    struct msghdr hdr = {0};
    struct sockaddr_in originAddr;
    hdr.msg_name = &originAddr;
    hdr.msg_namelen = sizeof(originAddr);

    struct iovec iovs[1] = {0};
    iovs[0].iov_len = BUF_LEN;
    iovs[0].iov_base = buffer;
    hdr.msg_iov = iovs;
    hdr.msg_iovlen = 1;

    ssize_t retSize = recvmsg(fd, &hdr, 0);
    EXPECT_EQ(retSize, BUF_LEN);

    close(fd);
}

TEST_F(UdpTest, UDP_RECVMMSG_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxRecvmsg, UT_UbrTrxRecvmsg);
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);

    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t localPort = 50048;
    int ret = ConstructSockAddr(&localAddr, localIpStr, localPort);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    char buffer[BUF_LEN] = {0};
    struct mmsghdr mhdr[1] = {0};
    struct sockaddr_in originAddr;
    mhdr[0].msg_hdr.msg_name = &originAddr;
    mhdr[0].msg_hdr.msg_namelen = sizeof(originAddr);

    struct iovec iovs[1] = {0};
    iovs[0].iov_len = BUF_LEN;
    iovs[0].iov_base = buffer;


    mhdr[0].msg_hdr.msg_iov = iovs;
    mhdr[0].msg_hdr.msg_iovlen = 1;

    int retSize = recvmmsg(fd, mhdr, 1, 0, NULL);
    EXPECT_EQ(retSize, 1);
    EXPECT_GT(mhdr[0].msg_len, 0);

    close(fd);
}

TEST_F(UdpTest, UDP_AFTER_CLOSE_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);

    char multicastShmName[SHM_MAX_NAME_BUFF_LEN] = "HLC_7F000001:C350_1_E1000001:C350_2_S";
    char unicastShmName[SHM_MAX_NAME_BUFF_LEN] = "HLC_7F000001:C350_1_7F000002:C350_2_S";
    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.3";
    uint16_t Port = 50000;
    int ret = ConstructSockAddr(&localAddr, localIpStr, Port);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    struct sockaddr_in remoteUaddr;
    char remoteUipStr[IP_MAX_SIZE] = "127.0.0.2";
    ret = ConstructSockAddr(&remoteUaddr, remoteUipStr, Port);
    ASSERT_EQ(ret, 0);

    struct sockaddr_in remoteMaddr;
    char remoteMipStr[IP_MAX_SIZE] = "225.0.0.1";
    ret = ConstructSockAddr(&remoteMaddr, remoteMipStr, Port);
    ASSERT_EQ(ret, 0);

    UbrTrx uTrx = {0};
    strcpy_s(uTrx.localShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C350_1_7F000002:C350_2_S");
    UbrTrx mTrx = {0};
    strcpy_s(mTrx.localShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C350_1_E1000001:C350_2_S");

    ret = AddTrx(sock, (const struct sockaddr *)&remoteUaddr, &uTrx, MP_IS_NOT_MULTICAST_TRX);
    ASSERT_EQ(ret, 0);
    ret = AddTrx(sock, (const struct sockaddr *)&remoteMaddr, &mTrx, MP_JOINED);
    ASSERT_EQ(ret, 0);
    ret = AfterUdpSocketClose(unicastShmName, &sock->sock, fd, &uTrx);
    ASSERT_EQ(ret, 0);
    ret = AfterUdpSocketClose(multicastShmName, &sock->sock, fd, &mTrx);
    ASSERT_EQ(ret, 0);
    close(fd);
    // close后socket已失效, 命中stale/CLOSING校验提前返回HLC_OK
    ret = AfterUdpSocketClose(multicastShmName, &sock->sock, fd, &mTrx);
    ASSERT_EQ(ret, 0);
    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {
        usleep(1000);
    }
}

TEST_F(UdpTest, UDP_AFTER_CLOSE_MALFORMED_SHM_NAME_TEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
 
    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);
 
    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.3";
    uint16_t port = 50001;
    int ret = ConstructSockAddr(&localAddr, localIpStr, port);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);
 
    char noSeparatorName[SHM_MAX_NAME_BUFF_LEN] = "NOSTRCHR";
    char oneSeparatorName[SHM_MAX_NAME_BUFF_LEN] = "HLC_7F000001:C350";
    char shortMulticastName[SHM_MAX_NAME_BUFF_LEN] = "HLC_7F000001:C350_1_E1000001";
 
    UbrTrx dummyTrx = {0};
    ret = AfterUdpSocketClose(noSeparatorName, &sock->sock, fd, &dummyTrx);
    ASSERT_EQ(ret, HLC_OK);
    ret = AfterUdpSocketClose(oneSeparatorName, &sock->sock, fd, &dummyTrx);
    ASSERT_EQ(ret, HLC_OK);
    ret = AfterUdpSocketClose(shortMulticastName, &sock->sock, fd, &dummyTrx);
    ASSERT_EQ(ret, HLC_OK);
    close(fd);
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

RETURN_CODE UdpAddClearTimerMockErr(UdpSocket *sock)
{
    UNREFERENCE_PARAM(sock);
    return HLC_ERR;
}

void DeleteTimerSafeMock(uint32_t fd)
{
    UNREFERENCE_PARAM(fd);
    return;
}

RETURN_CODE CloseUdpSocketListenerMock(UdpSocket * const udpSocket)
{
    UNREFERENCE_PARAM(udpSocket);
    return HLC_ERR;
}

TEST_F(UdpTest, TEST_UDP_CLOSE_FAIL) {
    RETURN_CODE ret = UdpClose(NULL);
    ASSERT_EQ(ret, 0);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);
    sock->sock.status = SOCKET_STATUS_CONNECTED;
    Stub stub;
    stub.set(DeleteTimerSafe, DeleteTimerSafeMock);
    stub.set(CloseUdpSocketListener, CloseUdpSocketListenerMock);
    stub.set(UdpAddClearTimer, UdpAddClearTimerMockErr);
    ret = UdpClose(sock);
    ASSERT_EQ(ret, HLC_ERR);
    stub.reset(UdpAddClearTimer);
    stub.reset(CloseUdpSocketListener);
    stub.reset(DeleteTimerSafe);
    sys_close(fd);
    g_socketMgr.table[fd] = NULL;
}

TEST_F(UdpTest, UDP_SOCKET_CONNECT_REMOTE_IP_BEFORE_RANGE) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE] = "127.0.0.0";
    uint16_t port = 50001;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    RETURN_CODE code = UdpSocketConnect(sock, (const struct sockaddr *)&addr, sizeof(addr));
    EXPECT_EQ(code, HLC_ERR);

    close(fd);
}

errno_t MemcpyMockFail(void *dest, size_t destMax, const void *src, size_t count)
{
    UNREFERENCE_PARAM(dest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(src);
    UNREFERENCE_PARAM(count);
    return -1;
}

TEST_F(UdpTest, UDP_SOCKET_CONNECT_MEMCPY_S_FAIL) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);

    Stub stub;
    stub.set(memcpy_s, MemcpyMockFail);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE] = "127.0.0.10";
    uint16_t port = 50001;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    RETURN_CODE code = UdpSocketConnect(sock, (const struct sockaddr *)&addr, sizeof(addr));
    EXPECT_EQ(code, HLC_ERR);

    close(fd);
}

TEST_F(UdpTest, UDP_SOCKET_SEND_TO_FAIL) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);

    uint8_t buf[BUF_LEN];
    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t port = 50001;
    int ret = ConstructSockAddr(&addr, ip, port);
    ssize_t size = UdpSocketSendTo(sock, buf, UDP_MAX_PACK_SIZE + 1, 0, (const struct sockaddr *)&addr, sizeof(addr));
    EXPECT_EQ(size, HLC_ERR);

    size = UdpSocketSendTo(sock, buf, BUF_LEN, 0, (const struct sockaddr *)&addr, sizeof(addr));
    sock->sock.status = SOCKET_STATUS_CREATED;
    size = UdpSocketSendTo(sock, buf, BUF_LEN, 0, (const struct sockaddr *)&addr, sizeof(addr));
    EXPECT_EQ(size, HLC_ERR);
    close(fd);
}

TEST_F(UdpTest, FILL_RD_LIST_FAIL) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);
    UdpTrxRdlist *rdList = (UdpTrxRdlist *)calloc(1, sizeof(UdpTrxRdlist));
    rdList->size = UDP_TRX_READLIST_CAP + 1;

    uint32_t ipIndex = 0;
    uint32_t portIndex = 0;
    (void)memset(&sock->trxTable.components[ipIndex][portIndex], 0, sizeof(UdpTrxComponent));
    sock->trxTable.components[ipIndex][portIndex].type = UDP_TRX_TYPE_MULTICAST;
    sock->trxTable.components[ipIndex][portIndex].isMulticastJoined = 0;
    sock->trxTable.components[ipIndex][portIndex].trxlist = NULL;

    RETURN_CODE ret = FillRdList(ipIndex, portIndex, sock, rdList);
    EXPECT_EQ(ret, MPA_UDP_RDLIST_FULL);


    FREE_PTR(rdList);
    close(fd);
}

TEST_F(UdpTest, UDP_INIT_UDP_SOCKET_TRX_TABLE_COMPONENTS_FAIL) {
    UdpTrxTable table = {0};
    Stub stub;
    stub.set(calloc, ReturnNull);
    RETURN_CODE ret = InitUdpSocketTrxTable(&table);
    EXPECT_EQ(ret, HLC_ERR);
}

TEST_F(UdpTest, UDP_INIT_UDP_SOCKET_CONNECT_STATUS_TABLE_FAIL) {
    MultitConnect *table = NULL;
    Stub stub;
    stub.set(calloc, ReturnNull);
    RETURN_CODE ret = InitUdpSocketConnectStatusTable(&table);
    EXPECT_EQ(ret, HLC_ERR);
}

TEST_F(UdpTest, UDP_SEND_SIZE_TOO_LARGE) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    ASSERT_GT(fd, 0);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 50050;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    connect(fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr));

    uint8_t buf[UDP_MAX_PACK_SIZE + 1];
    ssize_t size = UdpSocketSendTo(sock, buf, UDP_MAX_PACK_SIZE + 1, 0, NULL, 0);
    EXPECT_EQ(size, -1);
    EXPECT_EQ(errno, EMSGSIZE);
    close(fd);
    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {
        usleep(1000);
    }
}

TEST_F(UdpTest, UDP_CLOSE_LISTENER_DESTROY_FAIL) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, ReturnHlcError);

    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t localPort = 50048;
    int ret = ConstructSockAddr(&localAddr, localIpStr, localPort);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    char ipStr[SHM_MAX_NAME_BUFF_LEN];
    SockAddr2IpStr(&sock->sock.localAddr, ipStr, SHM_MAX_NAME_BUFF_LEN);
    UbrListener *listener = UbrListenerCreate(ipStr, (uint32_t)fd);
    sock->listener = listener;
    sock->listenerTimerFd = 1;

    ret = CloseUdpSocketListener(sock);
    EXPECT_EQ(ret, HLC_OK);
    close(fd);
    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {
        usleep(1000);
    }
}

TEST_F(UdpTest, UDP_CLOSE_MULTICAST_LISTENER_DESTROY_FAIL) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, ReturnHlcError);

    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t localPort = 50048;
    int ret = ConstructSockAddr(&localAddr, localIpStr, localPort);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    char ipStr[SHM_MAX_NAME_BUFF_LEN];
    SockAddr2IpStr(&sock->sock.localAddr, ipStr, SHM_MAX_NAME_BUFF_LEN);
    UbrListener *listener = UbrListenerCreate(ipStr, (uint32_t)fd);
    sock->multicastListener =
        (MultiListener *)calloc((uint32_t)g_hlcConfig->udpMulticastIpRangeSize, sizeof(MultiListener));
    sock->multicastListener[0].listener = listener;

    ret = CloseUdpSocketListener(sock);
    EXPECT_EQ(ret, HLC_OK);
    close(fd);
    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {
        usleep(1000);
    }
}

TEST_F(UdpTest, UDP_IN_EVENT_READY_LISTENER_CREATE_FAIL) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrListenerCreate, ReturnNull);

    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t localPort = 50049;
    int ret = ConstructSockAddr(&localAddr, localIpStr, localPort);
    ASSERT_EQ(ret, 0);
    ret = bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr));
    if (ret != 0) {
        close(fd);
        return;
    }

    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    sock->listener = NULL;
    sock->listenerTimerFd = 0;

    ret = UdpSocketInEventReady(sock, 0);
    EXPECT_EQ(ret, HLC_ERR);
    close(fd);
    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {
        usleep(1000);
    }
}

TEST_F(UdpTest, UDP_SENDTO_CONNECT_FAIL) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxConnect, ReturnHlcError);

    struct sockaddr_in addr;
    char ip[IP_MAX_SIZE]= "127.0.0.1";
    uint16_t port = 50050;
    int ret = ConstructSockAddr(&addr, ip, port);
    ASSERT_EQ(ret, 0);

    uint8_t buf[BUF_LEN];
    ssize_t size = UdpSocketSendTo(sock, buf, BUF_LEN, 0, (const struct sockaddr *)&addr, sizeof(addr));
    EXPECT_GE(size, 0);
    close(fd);
    while (ATOMIC_LOAD(g_ubrAsyncClearNum) > 0) {
        usleep(1000);
    }
}

TEST_F(UdpTest, UDP_RECVFROM_SOCK_NULL) {
    uint8_t buf[BUF_LEN];
    ssize_t size = UdpSocketRecvfrom(NULL, buf, BUF_LEN, 0, NULL, NULL);
    EXPECT_EQ(size, -1);
    EXPECT_EQ(errno, EBADF);
}

TEST_F(UdpTest, UDP_SENDMSG_NULL_DEST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxSendmsg, UT_UbrTrxSendmsg);
    stub.set(UbrTrxConnect, UT_UbrTrxConnect);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    struct iovec iov[1];
    char message[] = "Hello";
    iov[0].iov_base = message;
    iov[0].iov_len = strlen(message);

    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_name = NULL;
    msg.msg_namelen = 0;
    msg.msg_iov = iov;
    msg.msg_iovlen = 1;

    ssize_t ret = sendmsg(fd, &msg, 0);
    close(fd);
}

TEST_F(UdpTest, UDP_RECVMSG_NULL_ADDR) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxRecvmsg, UT_UbrTrxRecvmsg);
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);

    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t localPort = 50048;
    int ret = ConstructSockAddr(&localAddr, localIpStr, localPort);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    struct iovec iov[1];
    char buffer[BUF_LEN] = {0};
    iov[0].iov_base = buffer;
    iov[0].iov_len = BUF_LEN;

    struct msghdr hdr = {0};
    hdr.msg_name = NULL;
    hdr.msg_namelen = 0;
    hdr.msg_iov = iov;
    hdr.msg_iovlen = 1;

    ssize_t retSize = recvmsg(fd, &hdr, 0);
    close(fd);
}

TEST_F(UdpTest, UDP_SENDMMSG_TEST_NEW) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxSendmsg, UT_UbrTrxSendmsg);
    stub.set(UbrTrxConnect, UT_UbrTrxConnect);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(IsPortReuse, UT_IsPortReuse);

    struct sockaddr_in destAddr;
    char ip[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t serverPort = UDP_UNICAST_SERVER_PORT;
    ConstructSockAddr(&destAddr, ip, serverPort);

    struct mmsghdr mhdr[1] = {0};
    struct iovec iov[1];
    char message[] = "Hello";
    iov[0].iov_base = message;
    iov[0].iov_len = strlen(message);

    mhdr[0].msg_hdr.msg_name = &destAddr;
    mhdr[0].msg_hdr.msg_namelen = sizeof(destAddr);
    mhdr[0].msg_hdr.msg_iov = iov;
    mhdr[0].msg_hdr.msg_iovlen = 1;

    int sucCnt = sendmmsg(fd, mhdr, 1, 0);
    close(fd);
}

TEST_F(UdpTest, UDP_RECVMMSG_TEST_NEW) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrTrxRecvmsg, UT_UbrTrxRecvmsg);
    stub.set(UbrListenerAccept, UT_UbrListernerAccept);
    stub.set(UbrListenerCreate, UT_UbrListenerCreate);
    stub.set(UbrTrxClose, UT_UbrTrxClose);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);

    struct sockaddr_in localAddr;
    char localIpStr[IP_MAX_SIZE] = "127.0.0.1";
    uint16_t localPort = 50048;
    int ret = ConstructSockAddr(&localAddr, localIpStr, localPort);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    char buffer[BUF_LEN] = {0};
    struct mmsghdr mhdr[1] = {0};
    struct sockaddr_in originAddr;
    mhdr[0].msg_hdr.msg_name = &originAddr;
    mhdr[0].msg_hdr.msg_namelen = sizeof(originAddr);

    struct iovec iovs[1] = {0};
    iovs[0].iov_len = BUF_LEN;
    iovs[0].iov_base = buffer;
    mhdr[0].msg_hdr.msg_iov = iovs;
    mhdr[0].msg_hdr.msg_iovlen = 1;

    int retSize = recvmmsg(fd, mhdr, 1, 0, NULL);
    close(fd);
}

TEST_F(UdpTest, UDP_FILL_RD_LIST_NULL_TRXLIST) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);

    UdpTrxRdlist *rdList = (UdpTrxRdlist *)calloc(1, sizeof(UdpTrxRdlist));

    uint32_t ipIndex = 0;
    uint32_t portIndex = 0;
    (void)memset(&sock->trxTable.components[ipIndex][portIndex], 0, sizeof(UdpTrxComponent));
    sock->trxTable.components[ipIndex][portIndex].type = UDP_TRX_TYPE_MULTICAST;
    sock->trxTable.components[ipIndex][portIndex].isMulticastJoined = 1;
    sock->trxTable.components[ipIndex][portIndex].trxlist = NULL;

    RETURN_CODE ret = FillRdList(ipIndex, portIndex, sock, rdList);

    FREE_PTR(rdList);
    close(fd);
}

TEST_F(UdpTest, UDP_DESTROY_RDLIST_COMPONENTS_NULL) {
    UdpTrxRdlist rdlist = {0};
    rdlist.components = NULL;
    DestroyUdpSocketRdlist(&rdlist);
}

TEST_F(UdpTest, UDP_CLOSE_TIMERFD_INVALID) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);
    sock->sock.status = SOCKET_STATUS_CONNECTED;
    sock->listenerTimerFd = -1;

    RETURN_CODE ret = UdpClose(sock);
    close(fd);
}