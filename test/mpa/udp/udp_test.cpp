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
#include <stdint.h>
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
#include <time.h>
#include "hlc_config.h"
#include "hlc_runtime.h"
#include "shm_def.h"
#include "timer_mgr.h"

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

TEST_F(UdpTest, ADD_TRX_MULTICAST_REPLACE_HALF_DEAD_TRX) {
    UdpTrxComponent component = {};
    component.type = UDP_TRX_TYPE_MULTICAST;
    component.trxlist = (UbrTrx **)calloc(MAX_NODE_NUM, sizeof(UbrTrx *));
    ASSERT_NE(component.trxlist, nullptr);

    /* 半死 trx：槽位指针存在，但共享内存已释放（localShm.addr == NULL） */
    UbrTrx halfDeadTrx = {0};
    strcpy_s(halfDeadTrx.localShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C350_1_E1000001:C350_2_S");
    halfDeadTrx.localShm.addr = NULL;
    component.trxlist[0] = &halfDeadTrx;

    UbrTrx newTrx = {0};
    strcpy_s(newTrx.localShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C350_1_E1000001:C350_2_S");

    /* 同一节点（node 1）重新建链，半死槽不应被当作活链路而走 Node conflict 分支 */
    RETURN_CODE ret = AddTrxMulticast(&component, &newTrx, MP_JOINED);
    EXPECT_EQ(ret, HLC_OK);
    EXPECT_EQ(component.trxlist[0], &newTrx);   /* 半死槽被新 trx 覆盖 */
    EXPECT_EQ(component.trxlist[4], nullptr);   /* 未走 +4 备份槽 */

    FREE_PTR(component.trxlist);
}

TEST_F(UdpTest, FILL_RD_LIST_SKIP_HALF_DEAD_TRX) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    UdpSocket *sock = GET_UDP_SOCKET(g_socketMgr.table[fd]);
    UdpTrxRdlist *rdList = (UdpTrxRdlist *)calloc(1, sizeof(UdpTrxRdlist));
    ASSERT_NE(rdList, nullptr);
    rdList->components = (UdpRdListComponent *)calloc(UDP_TRX_READLIST_CAP, sizeof(UdpRdListComponent));
    ASSERT_NE(rdList->components, nullptr);

    /* hllc 的组播 ipIndex 含单播区间基址（测试配置 udpRemoteIpRangeSize=100），
     * 须取组播区间下标，否则 FillRdListMulticastItem 内 MulticastIndex2Ip 拒绝 */
    uint32_t ipIndex = (uint32_t)g_hlcConfig->udpRemoteIpRangeSize;
    uint32_t portIndex = 0;
    UdpTrxComponent *component = &sock->trxTable.components[portIndex][ipIndex];
    (void)memset(component, 0, sizeof(UdpTrxComponent));
    component->type = UDP_TRX_TYPE_MULTICAST;
    component->isMulticastJoined = 1;
    component->trxlist = (UbrTrx **)calloc(MAX_NODE_NUM, sizeof(UbrTrx *));
    ASSERT_NE(component->trxlist, nullptr);

    /* node 1 半死：指针存在但 addr 为空 */
    UbrTrx halfDeadTrx = {0};
    strcpy_s(halfDeadTrx.remoteShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C350_1_E1000001:C350_2_S");
    halfDeadTrx.localShm.addr = NULL;
    component->trxlist[0] = &halfDeadTrx;

    /* node 2 正常：addr 非空 */
    UbrTrx aliveTrx = {0};
    strcpy_s(aliveTrx.remoteShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C350_1_E1000001:C350_2_S");
    aliveTrx.localShm.addr = (uint8_t *)&aliveTrx;
    component->trxlist[1] = &aliveTrx;

    RETURN_CODE ret = FillRdList(ipIndex, portIndex, sock, rdList);
    EXPECT_EQ(ret, HLC_OK);
    EXPECT_EQ(rdList->size, 1);                        /* 半死 trx 不进入 rdlist */
    EXPECT_EQ(rdList->components[0].trx, &aliveTrx);   /* 只收活链路 */

    FREE_PTR(component->trxlist);
    component->trxlist = NULL;   /* 避免 close(fd) 清理时触碰栈上的 UbrTrx */
    FREE_PTR(rdList->components);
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

/* ==================== udp_mcast.c 补充用例 ==================== */

/* TimerStart / DeleteTimerSafe 的确定性桩：避免真实定时器在栈上 socket 生命周期结束后异步触发。 */
static int g_utTimerMode = 0;      /* 0: 成功返回假 fd；1: 全部失败；2: 首次成功后续失败 */
static int g_utTimerCallCount = 0;

static int32_t UT_TimerStartCounted(const struct itimerspec *time, void *(*cb)(void *), void *args,
    void (*freeFn)(void *))
{
    UNREFERENCE_PARAM(time);
    UNREFERENCE_PARAM(cb);
    UNREFERENCE_PARAM(args);
    UNREFERENCE_PARAM(freeFn);
    g_utTimerCallCount++;
    if (g_utTimerMode == 1) {
        return -1;
    }
    if (g_utTimerMode == 2 && g_utTimerCallCount >= 2) {
        return -1;
    }
    return 3;
}

static void UT_DeleteTimerSafeNoop(uint32_t fd)
{
    UNREFERENCE_PARAM(fd);
}

static int g_utListenerRetryCount = 0;

static RETURN_CODE UT_UbrListenerDestroyRetryOnce(UbrListener *listener)
{
    if (g_utListenerRetryCount++ == 0) {
        return (RETURN_CODE)SHM_ERR_RESOURCE_ATTACHED;
    }
    return UT_UbrListenerDestroy(listener);
}

TEST_F(UdpTest, UDP_MCAST_STATUS_TABLE_SHM_SIZE) {
    ASSERT_NE(g_hlcConfig, nullptr);
    size_t statusCount = (size_t)g_hlcConfig->udpTotalPorts * (size_t)MAX_NODE_NUM *
        (size_t)g_hlcConfig->udpMulticastIpRangeSize;
    size_t expected = 0;
    if (statusCount <= (size_t)MULTICAST_STATUS_CAP) {
        size_t required = sizeof(MulticastStatus) + statusCount * sizeof(uint8_t);
        expected = ((required + SHM_ALLOC_UNIT_SIZE - 1) / SHM_ALLOC_UNIT_SIZE) * SHM_ALLOC_UNIT_SIZE;
    }

    EXPECT_EQ(GetMulticastStatusTableShmSize(), expected);
}

TEST_F(UdpTest, UDP_MCAST_SHM_TYPE) {
    /* 单播：第二个 ':' 前下划线数不超过 2 */
    EXPECT_EQ(ShmType("HLC_7F000001:C350_S"), UDP_TRX_TYPE_NORMAL);
    EXPECT_EQ(ShmType("HLC_7F000001:C350_7F000002:C350_S"), UDP_TRX_TYPE_NORMAL);
    /* 组播：第二个 ':' 前下划线数大于 2 */
    EXPECT_EQ(ShmType("HLC_7F000001:C350_0_E1000001:C350_1_S"), UDP_TRX_TYPE_MULTICAST);
    EXPECT_EQ(ShmType("HLC_7F000001:C350_0_E1000001:C350_1_2_3_S"), UDP_TRX_TYPE_MULTICAST);
}

TEST_F(UdpTest, UDP_MCAST_GET_ADDR_OFFSET) {
    ASSERT_NE(g_hlcConfig, nullptr);
    ASSERT_NE(g_hlcConfig->udpPortMapping, nullptr);

    UdpSocket tmp;
    (void)memset(&tmp, 0, sizeof(tmp));
    struct sockaddr_in addr;
    char ip[] = "225.0.0.5";
    ASSERT_EQ(ConstructSockAddr(&addr, ip, 50050), 0);

    /* portRangeSize=0 -> 端口下标越界 */
    tmp.trxTable.portRangeSize = 0;
    EXPECT_EQ(GetMulticastAddrOffset(&tmp, &addr, 3), UINT64_MAX);

    tmp.trxTable.portRangeSize = (size_t)g_hlcConfig->udpTotalPorts;
    struct sockaddr_in badIp;
    char badIpStr[] = "0.0.0.0";
    ASSERT_EQ(ConstructSockAddr(&badIp, badIpStr, 50050), 0);
    EXPECT_EQ(GetMulticastAddrOffset(&tmp, &badIp, 0), UINT64_MAX);

    uint64_t offset = GetMulticastAddrOffset(&tmp, &addr, 3);
    int64_t ipRangeIndex = (int64_t)ntohl(addr.sin_addr.s_addr) - (int64_t)ntohl(g_hlcConfig->minMulticastIp.addr.s_addr);
    uint32_t portIndex = g_hlcConfig->udpPortMapping[50050];
    uint64_t expected = (uint64_t)ipRangeIndex * tmp.trxTable.portRangeSize * MAX_NODE_NUM +
        (uint64_t)portIndex * MAX_NODE_NUM + 3;
    EXPECT_NE(offset, UINT64_MAX);
    EXPECT_EQ(offset, expected);
}

TEST_F(UdpTest, UDP_MCAST_MULTIT_CONNECT_TABLE) {
    MultitConnect *table = nullptr;
    EXPECT_EQ(InitUdpSocketConnectStatusTable(nullptr), HLC_ERR);
    EXPECT_EQ(InitUdpSocketConnectStatusTable(&table), HLC_OK);
    ASSERT_NE(table, nullptr);

    size_t count = (size_t)g_hlcConfig->udpMulticastIpRangeSize * (size_t)g_hlcConfig->udpTotalPorts *
        (size_t)MAX_NODE_NUM;
    EXPECT_NE(GetMultitConnect(&table, 0, false), nullptr);
    EXPECT_NE(GetMultitConnect(&table, (uint64_t)count - 1, true), nullptr);
    /* 查找未命中分支：越界 */
    EXPECT_EQ(GetMultitConnect(&table, (uint64_t)count, false), nullptr);
    EXPECT_EQ(GetMultitConnect(&table, UINT64_MAX, false), nullptr);
    /* 空表分支 */
    MultitConnect *nullTable = nullptr;
    EXPECT_EQ(GetMultitConnect(&nullTable, 0, false), nullptr);
    EXPECT_EQ(GetMultitConnect(nullptr, 0, false), nullptr);

    DestroyUdpSocketMultitConnect(nullptr);
    DestroyUdpSocketMultitConnect(&nullTable);
    EXPECT_EQ(nullTable, nullptr);

    Stub stub;
    stub.set(DeleteTimerSafe, UT_DeleteTimerSafeNoop);
    table[0].timerFd = 7;
    DestroyUdpSocketMultitConnect(&table);
    EXPECT_EQ(table, nullptr);
}

TEST_F(UdpTest, UDP_MCAST_ADD_TRX) {
    ASSERT_NE(g_hlcConfig, nullptr);
    uint32_t savedNode = g_hlcConfig->nodeLocation;
    g_hlcConfig->nodeLocation = 2;

    /* 名称无法解析出节点号 */
    UdpTrxComponent comp;
    (void)memset(&comp, 0, sizeof(comp));
    UbrTrx trx = {0};
    (void)strcpy_s(trx.localShm.name, SHM_MAX_NAME_BUFF_LEN, "BADNAME");
    EXPECT_EQ(AddTrxMulticast(&comp, &trx, MP_NOT_JOINED), HLC_ERR);
    ASSERT_NE(comp.trxlist, nullptr);
    FREE_PTR(comp.trxlist);

    /* trxlist 分配失败 */
    UdpTrxComponent compAlloc;
    (void)memset(&compAlloc, 0, sizeof(compAlloc));
    Stub stub;
    stub.set(calloc, ReturnNull);
    EXPECT_EQ(AddTrxMulticast(&compAlloc, &trx, MP_NOT_JOINED), HLC_ERR);
    stub.reset(calloc);
    EXPECT_EQ(compAlloc.trxlist, nullptr);

    /* MP_NOT_JOINED：第 5 段为节点号，node=2 */
    UdpTrxComponent compValid;
    (void)memset(&compValid, 0, sizeof(compValid));
    UbrTrx trxC = {0};
    (void)strcpy_s(trxC.localShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C380_1_E1000001:C38C_2_C");
    EXPECT_EQ(AddTrxMulticast(&compValid, &trxC, MP_NOT_JOINED), HLC_OK);
    ASSERT_NE(compValid.trxlist, nullptr);
    EXPECT_EQ(compValid.type, UDP_TRX_TYPE_MULTICAST);
    EXPECT_EQ(compValid.isMulticastJoined, 0);
    EXPECT_EQ(compValid.trxlist[1], &trxC);
    EXPECT_EQ(trxC.isLocal, 1);
    FREE_PTR(compValid.trxlist);

    /* MP_JOINED：第 3 段为节点号，node=3 */
    UdpTrxComponent compJoined;
    (void)memset(&compJoined, 0, sizeof(compJoined));
    UbrTrx trxJ = {0};
    (void)strcpy_s(trxJ.localShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C380_3_E1000001:C38C_2_C");
    EXPECT_EQ(AddTrxMulticast(&compJoined, &trxJ, MP_JOINED), HLC_OK);
    ASSERT_NE(compJoined.trxlist, nullptr);
    EXPECT_EQ(compJoined.isMulticastJoined, 1);
    EXPECT_EQ(compJoined.trxlist[2], &trxJ);
    EXPECT_EQ(trxJ.isLocal, 0);
    FREE_PTR(compJoined.trxlist);

    g_hlcConfig->nodeLocation = savedNode;
}

TEST_F(UdpTest, UDP_MCAST_ADD_TRX_NODE_CONFLICT) {
    ASSERT_NE(g_hlcConfig, nullptr);
    UdpTrxComponent comp;
    (void)memset(&comp, 0, sizeof(comp));
    comp.trxlist = (UbrTrx **)calloc(MAX_NODE_NUM, sizeof(UbrTrx *));
    ASSERT_NE(comp.trxlist, nullptr);

    UbrTrx existing = {0};
    existing.localShm.addr = (uint8_t *)&existing;
    comp.trxlist[1] = &existing;

    UbrTrx trx = {0};
    (void)strcpy_s(trx.localShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C380_1_E1000001:C38C_2_C");
    /* 槽位冲突且 node<=4：落到 node-1+4 扩展槽 */
    EXPECT_EQ(AddTrxMulticast(&comp, &trx, MP_NOT_JOINED), HLC_OK);
    EXPECT_EQ(comp.trxlist[1], &existing);
    EXPECT_EQ(comp.trxlist[5], &trx);

    /* 扩展槽也被占用 -> 冲突失败 */
    UbrTrx other = {0};
    comp.trxlist[5] = &other;
    EXPECT_EQ(AddTrxMulticast(&comp, &trx, MP_NOT_JOINED), HLC_ERR);

    /* node>4 冲突：不再尝试扩展槽，直接忽略返回 OK */
    UbrTrx trx5 = {0};
    comp.trxlist[4] = &existing;
    (void)strcpy_s(trx5.localShm.name, SHM_MAX_NAME_BUFF_LEN, "HLC_7F000001:C380_1_E1000001:C38C_5_C");
    EXPECT_EQ(AddTrxMulticast(&comp, &trx5, MP_NOT_JOINED), HLC_OK);
    EXPECT_EQ(comp.trxlist[4], &existing);

    FREE_PTR(comp.trxlist);
}

TEST_F(UdpTest, UDP_MCAST_MEM_NAME_PARSE) {
    uint32_t connectNode = 0;
    uint32_t acceptNode = 0;
    EXPECT_EQ(GetNodeFromMemName("HLC_7F000001:C380_1_E1000001:C38C_2_C", &connectNode, &acceptNode), HLC_OK);
    EXPECT_EQ(connectNode, 0u);
    EXPECT_EQ(acceptNode, 1u);

    EXPECT_EQ(GetNodeFromMemName("INVALID", &connectNode, &acceptNode), HLC_ERR);
    EXPECT_EQ(GetNodeFromMemName("HLC_7F000001:C380_9_E1000001:C38C_2_C", &connectNode, &acceptNode), HLC_ERR);
    EXPECT_EQ(GetNodeFromMemName(nullptr, &connectNode, &acceptNode), HLC_ERR);

    struct sockaddr_in addr = {0};
    EXPECT_EQ(GetMulticastIpFromMemName("HLC_7F000001:C380_1_E1000001:C38C_2_C", (struct sockaddr *)&addr),
        HLC_OK);
    EXPECT_EQ(addr.sin_addr.s_addr, inet_addr("225.0.0.1"));
    EXPECT_EQ(addr.sin_port, htons(50060));
    /* 缺少端口分隔符 -> hex 转换失败 */
    EXPECT_EQ(GetMulticastIpFromMemName("INVALID", (struct sockaddr *)&addr), HLC_ERR);
    EXPECT_EQ(GetMulticastIpFromMemName("HLC_7F000001:C380_1_E1000001_2_C", (struct sockaddr *)&addr), HLC_ERR);
}

TEST_F(UdpTest, UDP_MCAST_JOIN_LEAVE_ARG_CHECK) {
    ASSERT_NE(g_hlcConfig, nullptr);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);

    struct ip_mreq invalidMreq = {0};
    invalidMreq.imr_multiaddr.s_addr = inet_addr("10.0.0.1");
    EXPECT_EQ(JoinMulticastGroup(sock, nullptr), HLC_ERR);
    EXPECT_EQ(JoinMulticastGroup(sock, &invalidMreq), HLC_ERR);
    EXPECT_EQ(LeaveMulticastGroup(sock, nullptr), HLC_ERR);
    EXPECT_EQ(LeaveMulticastGroup(sock, &invalidMreq), HLC_ERR);

    struct ip_mreq validMreq = {0};
    validMreq.imr_multiaddr.s_addr = inet_addr("225.0.0.1");
    /* 未 bind 的 socket 不允许 join */
    EXPECT_EQ(JoinMulticastGroup(sock, &validMreq), HLC_ERR);
    /* 未 join 就 leave -> ENOENT */
    errno = 0;
    EXPECT_EQ(LeaveMulticastGroup(sock, &validMreq), HLC_ERR);
    EXPECT_EQ(errno, ENOENT);

    close(fd);
}

TEST_F(UdpTest, UDP_MCAST_START_TIMERS_ROLLBACK) {
    ASSERT_NE(g_hlcConfig, nullptr);
    ASSERT_EQ(CreateMulticastStatusTable(), HLC_OK);

    struct sockaddr_in addrIn;
    char ip[] = "225.0.0.1";
    ASSERT_EQ(ConstructSockAddr(&addrIn, ip, 50050), 0);

    UdpSocket sock;
    (void)memset(&sock, 0, sizeof(sock));
    sock.multicastListener = (MultiListener *)calloc(1, sizeof(MultiListener));
    ASSERT_NE(sock.multicastListener, nullptr);

    Stub stub;
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);
    stub.set(DeleteTimerSafe, UT_DeleteTimerSafeNoop);
    stub.set(TimerStart, UT_TimerStartCounted);

    /* accept 定时器创建失败：回滚释放 listener */
    sock.multicastListener[0].listener = UT_UbrListenerCreate("ut_mcast_1", 1);
    ASSERT_NE(sock.multicastListener[0].listener, nullptr);
    g_utTimerMode = 1;
    g_utTimerCallCount = 0;
    EXPECT_EQ(StartMulticastTimers(&sock, 0, &addrIn), HLC_ERR);
    EXPECT_EQ(sock.multicastListener[0].listener, nullptr);

    /* accept 成功、notify 失败：回滚删除定时器并释放 listener */
    sock.multicastListener[0].listener = UT_UbrListenerCreate("ut_mcast_2", 1);
    ASSERT_NE(sock.multicastListener[0].listener, nullptr);
    g_utTimerMode = 2;
    g_utTimerCallCount = 0;
    EXPECT_EQ(StartMulticastTimers(&sock, 0, &addrIn), HLC_ERR);
    EXPECT_EQ(sock.multicastListener[0].listener, nullptr);

    /* 两个定时器均创建成功 */
    sock.multicastListener[0].listener = UT_UbrListenerCreate("ut_mcast_3", 1);
    ASSERT_NE(sock.multicastListener[0].listener, nullptr);
    g_utTimerMode = 0;
    g_utTimerCallCount = 0;
    EXPECT_EQ(StartMulticastTimers(&sock, 0, &addrIn), HLC_OK);
    EXPECT_EQ(sock.multicastListener[0].timerFd, 3u);
    EXPECT_EQ(sock.multicastListener[0].notifierFd, 3u);

    /* 清理（假 fd 不删除真实定时器） */
    UT_UbrListenerDestroy(sock.multicastListener[0].listener);
    sock.multicastListener[0].listener = nullptr;
    FREE_PTR(sock.multicastListener);
}

TEST_F(UdpTest, UDP_MCAST_LISTENER_DESTROY) {
    Stub stub;
    stub.set(DeleteTimerSafe, UT_DeleteTimerSafeNoop);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);

    EXPECT_EQ(UdpMultiListenerDestroy(nullptr), HLC_OK);
    MultiListener empty = {0};
    EXPECT_EQ(UdpMultiListenerDestroy(&empty), HLC_OK);

    MultiListener ml = {0};
    ml.listener = UT_UbrListenerCreate("ut_ml", 1);
    ASSERT_NE(ml.listener, nullptr);
    ml.reuseIndex = 1;
    EXPECT_EQ(UdpMultiListenerDestroy(&ml), HLC_OK);
    EXPECT_EQ(ml.listener, nullptr);

    /* 资源仍被占用的重试分支 */
    stub.reset(UbrListenerDestroy);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroyRetryOnce);
    g_utListenerRetryCount = 0;
    MultiListener ml2 = {0};
    ml2.listener = UT_UbrListenerCreate("ut_ml2", 1);
    ASSERT_NE(ml2.listener, nullptr);
    EXPECT_EQ(UdpMultiListenerDestroy(&ml2), HLC_OK);
    EXPECT_EQ(ml2.listener, nullptr);
    EXPECT_EQ(g_utListenerRetryCount, 2);
}

TEST_F(UdpTest, UDP_MCAST_CLOSE_MULTI_LISTENER) {
    Stub stub;
    stub.set(DeleteTimerSafe, UT_DeleteTimerSafeNoop);
    stub.set(UbrListenerDestroy, UT_UbrListenerDestroy);

    UdpSocket sock;
    (void)memset(&sock, 0, sizeof(sock));
    EXPECT_EQ(CloseUdpMultiListener(&sock), HLC_OK);

    sock.multicastListener = (MultiListener *)calloc((uint32_t)g_hlcConfig->udpMulticastIpRangeSize,
        sizeof(MultiListener));
    ASSERT_NE(sock.multicastListener, nullptr);
    MultiListener *listenerArr = sock.multicastListener;
    listenerArr[0].listener = UT_UbrListenerCreate("ut_close_ml", 1);
    ASSERT_NE(listenerArr[0].listener, nullptr);

    EXPECT_EQ(CloseUdpMultiListener(&sock), HLC_OK);
    EXPECT_EQ(sock.multicastListener, nullptr);
    FREE_PTR(listenerArr);
}

TEST_F(UdpTest, UDP_MCAST_COLLECT_INHERITED_SHM) {
    ASSERT_NE(g_hlcConfig, nullptr);
    g_hlcConfig->nodeLocation = 1;
    ASSERT_EQ(CreateMulticastStatusTable(), HLC_OK);

    EXPECT_EQ(UdpCollectMulticastInheritedShm(nullptr), 0u);

    SHM *collected = nullptr;
    uint32_t base = UdpCollectMulticastInheritedShm(&collected);
    EXPECT_GE(base, 1u);
    ASSERT_NE(collected, nullptr);
    bool hasStatusTable = false;
    for (uint32_t i = 0; i < base; i++) {
        if (strstr(collected[i].name, MULTICAST_STATUS_TABLE_NAME) != nullptr) {
            hasStatusTable = true;
        }
    }
    EXPECT_TRUE(hasStatusTable);
    free(collected);
    collected = nullptr;

    /* 非法/无法识别的条目不改变收集结果 */
    SHM bad[3] = {};
    (void)strcpy_s(bad[0].name, SHM_MAX_NAME_BUFF_LEN, "NOSUCH_TABLE_2");
    bad[0].addr = (uint8_t *)&bad[0];
    bad[0].len = sizeof(SHM);
    (void)strcpy_s(bad[1].name, SHM_MAX_NAME_BUFF_LEN, "HLC_MULTICAST_STATUS_TABLE_9");
    bad[1].addr = (uint8_t *)&bad[1];
    bad[1].len = sizeof(SHM);
    (void)strcpy_s(bad[2].name, SHM_MAX_NAME_BUFF_LEN, "HLC_MULTICAST_STATUS_TABLE_x");
    bad[2].addr = (uint8_t *)&bad[2];
    bad[2].len = sizeof(SHM);
    UdpReinitMulticastInheritedShm(bad, 3);
    UdpReinitMulticastInheritedShm(nullptr, 1);
    UdpReinitMulticastInheritedShm(bad, 0);

    SHM *afterBad = nullptr;
    EXPECT_EQ(UdpCollectMulticastInheritedShm(&afterBad), base);
    free(afterBad);
    afterBad = nullptr;

    /* 通知回调：未映射节点走 RETRY，已映射节点写 joinedStatus 后释放 reader */
    struct sockaddr_in target;
    char ip[] = "225.0.0.1";
    ASSERT_EQ(ConstructSockAddr(&target, ip, 50050), 0);
    EXPECT_EQ(MulticastNotifyProc(&target), nullptr);
}

TEST_F(UdpTest, UDP_MCAST_SEND_INVALID_ARG) {
    uint8_t buf[BUF_LEN] = {0};
    struct iovec iov[1];
    iov[0].iov_base = buf;
    iov[0].iov_len = BUF_LEN;

    /* NULL socket */
    errno = 0;
    EXPECT_EQ(MulticastSendto(nullptr, buf, BUF_LEN, 0, nullptr, 0), HLC_ERR);
    EXPECT_EQ(errno, EBADF);

    /* 目的地址不在组播范围内 */
    UdpSocket tmp;
    (void)memset(&tmp, 0, sizeof(tmp));
    tmp.sock.fd = -1;
    struct sockaddr_in badAddr;
    char badIp[] = "10.0.0.1";
    ASSERT_EQ(ConstructSockAddr(&badAddr, badIp, 50050), 0);
    errno = 0;
    EXPECT_EQ(MulticastSendto(&tmp, buf, BUF_LEN, 0, (const struct sockaddr *)&badAddr, sizeof(badAddr)), HLC_ERR);
    EXPECT_EQ(errno, EINVAL);
    errno = 0;
    EXPECT_EQ(MulticastSendmsg(&tmp, (const struct sockaddr *)&badAddr, iov, 1), HLC_ERR);
    EXPECT_EQ(errno, EINVAL);
}

TEST_F(UdpTest, UDP_MCAST_CONNECT_GUARD_BRANCHES) {
    /* 关闭态 socket：直接返回，不进入建链 */
    UdpConnect closingConnect = {0};
    UdpSocket closingSock;
    (void)memset(&closingSock, 0, sizeof(closingSock));
    closingSock.sock.status = SOCKET_STATUS_CLOSING;
    closingConnect.sock = &closingSock;
    EXPECT_EQ(MulticastConnect(&closingConnect), nullptr);

    /* multitConnect 为空：查表未命中返回 */
    UdpConnect noTableConnect = {0};
    UdpSocket noTableSock;
    (void)memset(&noTableSock, 0, sizeof(noTableSock));
    noTableSock.sock.status = SOCKET_STATUS_CREATED;
    noTableSock.multitConnect = nullptr;
    noTableConnect.sock = &noTableSock;
    noTableConnect.offset = 0;
    EXPECT_EQ(MulticastConnect(&noTableConnect), nullptr);

    /* 已连接态：跳过重复建链 */
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    ASSERT_NE(sock->multitConnect, nullptr);
    sock->multitConnect[0].connectedStatus = UDP_MULTI_CONNECTED;
    UdpConnect connected = {0};
    connected.sock = sock;
    connected.offset = 0;
    EXPECT_EQ(MulticastConnect(&connected), nullptr);
    sock->multitConnect[0].connectedStatus = UDP_MULTI_NOT_CONNECTED;
    close(fd);
}

static RETURN_CODE HlcRuntimeEnterFailStub(void)
{
    return HLC_ERR;
}

/**
 * 场景: 组播建链时生命周期层拒绝进入（进程退出中）
 * 预期: MulticastConnect 直接返回 NULL，不再执行建链实现
 */
TEST_F(UdpTest, UDP_MCAST_CONNECT_REJECT_WHEN_RUNTIME_EXITING) {
    Stub stub;
    stub.set(HlcRuntimeEnter, HlcRuntimeEnterFailStub);
    EXPECT_EQ(MulticastConnect(nullptr), nullptr);
    stub.reset(HlcRuntimeEnter);
}

extern "C" {
void *MulticastConnectImpl(void *args);
RETURN_CODE MulticastUbrConnect(UdpSocket *const sock, const struct sockaddr *multicastAddr,
    uint32_t nodeIndex, uint64_t offset);
}

TEST_F(UdpTest, UDP_MCAST_CONNECT_IMPL_INVALID_ARGS) {
    EXPECT_EQ(MulticastConnectImpl(nullptr), nullptr);
    EXPECT_EQ(MulticastUbrConnect(nullptr, nullptr, 0, 0), HLC_ERR);

    UdpSocket closingSock;
    (void)memset(&closingSock, 0, sizeof(closingSock));
    closingSock.sock.status = SOCKET_STATUS_CLOSING;
    EXPECT_EQ(MulticastUbrConnect(&closingSock, nullptr, 0, 0), HLC_ERR);
}

TEST_F(UdpTest, UDP_MCAST_NOTIFY_OUT_OF_RANGE_IP) {
    ASSERT_NE(g_hlcConfig, nullptr);
    ASSERT_EQ(CreateMulticastStatusTable(), HLC_OK);

    struct sockaddr_in target;
    char ip[] = "10.0.0.1";
    ASSERT_EQ(ConstructSockAddr(&target, ip, 50050), 0);
    EXPECT_EQ(MulticastNotifyProc(&target), nullptr);
}

TEST_F(UdpTest, UDP_UTILS_MEM_NAME_FORMAT) {
    EXPECT_EQ(CheckMemNameFormat(nullptr, UDP_TRX_TYPE_NORMAL), HLC_ERR);
    EXPECT_EQ(CheckMemNameFormat("", UDP_TRX_TYPE_NORMAL), HLC_ERR);

    char longName[SHM_MAX_NAME_LEN + 8];
    (void)memset(longName, 'A', sizeof(longName) - 1);
    longName[sizeof(longName) - 1] = '\0';
    EXPECT_EQ(CheckMemNameFormat(longName, UDP_TRX_TYPE_NORMAL), HLC_ERR);

    EXPECT_EQ(CheckMemNameFormat("HLC_ab$", UDP_TRX_TYPE_NORMAL), HLC_ERR);
    EXPECT_EQ(CheckMemNameFormat("HLC_ab_cd", UDP_TRX_TYPE_NORMAL), HLC_OK);
    EXPECT_EQ(CheckMemNameFormat("HLC_ab_cd", UDP_TRX_TYPE_MULTICAST), HLC_ERR);
    EXPECT_EQ(CheckMemNameFormat("HLC_ab_cd_ef", UDP_TRX_TYPE_MULTICAST), HLC_OK);
}

TEST_F(UdpTest, UDP_UTILS_REMOTE_ADDR_FROM_MEM_NAME) {
    struct sockaddr_in local;
    struct sockaddr_in out;
    (void)memset(&local, 0, sizeof(local));
    (void)memset(&out, 0, sizeof(out));

    EXPECT_EQ(GetRemoteAddrFromMemName(nullptr, (const struct sockaddr *)&local,
        (struct sockaddr *)&out, UDP_TRX_TYPE_NORMAL), HLC_ERR);
    EXPECT_EQ(GetRemoteAddrFromMemName("HLC_ab", nullptr,
        (struct sockaddr *)&out, UDP_TRX_TYPE_NORMAL), HLC_ERR);
    EXPECT_EQ(GetRemoteAddrFromMemName("HLC_ab", (const struct sockaddr *)&local,
        nullptr, UDP_TRX_TYPE_NORMAL), HLC_ERR);

    EXPECT_EQ(GetRemoteAddrFromMemName("abc", (const struct sockaddr *)&local,
        (struct sockaddr *)&out, UDP_TRX_TYPE_NORMAL), HLC_ERR);
    EXPECT_EQ(GetRemoteAddrFromMemName("abc_def", (const struct sockaddr *)&local,
        (struct sockaddr *)&out, UDP_TRX_TYPE_NORMAL), HLC_ERR);
    EXPECT_EQ(GetRemoteAddrFromMemName("abc_def_ghi", (const struct sockaddr *)&local,
        (struct sockaddr *)&out, UDP_TRX_TYPE_MULTICAST), HLC_ERR);
}

TEST_F(UdpTest, UDP_UTILS_REUSE_PORTS_INIT) {
    DestroyReusePorts();
    EXPECT_EQ(InitReusePorts(4096), HLC_OK);
    EXPECT_EQ(InitReusePorts(4096), HLC_OK);
    DestroyReusePorts();
}
extern "C" {
RETURN_CODE CheckJoinedStatus(const UdpSocket *sock, uint32_t nodeIndex, uint64_t offset);
bool MulticastTrxIsLive(const UbrTrx *trx);
}

TEST_F(UdpTest, UDP_MCAST_STATUS_TABLE_CAP_AND_INLINE_BRANCHES) {
    uint32_t savedPorts = g_hlcConfig->udpTotalPorts;
    uint32_t savedRange = g_hlcConfig->udpMulticastIpRangeSize;
    g_hlcConfig->udpTotalPorts = UINT32_MAX;
    g_hlcConfig->udpMulticastIpRangeSize = UINT32_MAX;
    EXPECT_EQ(GetMulticastStatusTableShmSize(), 0u);
    g_hlcConfig->udpTotalPorts = savedPorts;
    g_hlcConfig->udpMulticastIpRangeSize = savedRange;

    /* 关闭环回时本节点不发送，CheckJoinedStatus 直接返回未加入 */
    UdpSocket sock;
    (void)memset(&sock, 0, sizeof(sock));
    sock.multicastLoop = 0;
    EXPECT_EQ(CheckJoinedStatus(&sock, g_hlcConfig->nodeLocation - 1, 0), MPA_UDP_STATUS_NOT_JOINED);

    UbrTrx trx;
    (void)memset(&trx, 0, sizeof(trx));
    EXPECT_FALSE(MulticastTrxIsLive(&trx));
    uint8_t shm[64] = {0};
    trx.localShm.addr = shm;
    ATOMIC_STORE(trx.closeCnt, MAX_CLOSE_COUNT);
    ATOMIC_STORE(trx.closeState, UBR_CLOSE_FIRST);
    EXPECT_TRUE(MulticastTrxIsLive(&trx));
}

extern "C" {
RETURN_CODE UdpTrxConnect(UdpSocket *sock, const char *remoteName, const char *memName,
    UbrTrx **ubrTrx, uint32_t shmNameFlag);
}

static RETURN_CODE UtUdpTrxConnectFail(UdpSocket *sock, const char *remoteName, const char *memName,
    UbrTrx **ubrTrx, uint32_t shmNameFlag)
{
    (void)sock;
    (void)remoteName;
    (void)memName;
    (void)ubrTrx;
    (void)shmNameFlag;
    return HLC_ERR;
}

TEST_F(UdpTest, UDP_MCAST_NOTIFY_INVALID_LOCAL_NODE) {
    ASSERT_NE(g_hlcConfig, nullptr);
    ASSERT_EQ(CreateMulticastStatusTable(), HLC_OK);

    uint32_t saved = g_hlcConfig->nodeLocation;
    g_hlcConfig->nodeLocation = 0;
    struct sockaddr_in target;
    char ip[] = "225.0.0.1";
    ASSERT_EQ(ConstructSockAddr(&target, ip, 50050), 0);
    EXPECT_EQ(MulticastNotifyProc(&target), nullptr);
    g_hlcConfig->nodeLocation = saved;
}

TEST_F(UdpTest, UDP_MCAST_CONNECT_IMPL_TRX_CONNECT_FAIL) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    UdpSocket *sock = (UdpSocket *)g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->multitConnect[0].connectedStatus = UDP_MULTI_NOT_CONNECTED;

    struct sockaddr_in maddr;
    char ip[] = "225.0.0.1";
    ASSERT_EQ(ConstructSockAddr(&maddr, ip, 50050), 0);
    UdpConnect connect;
    (void)memset(&connect, 0, sizeof(connect));
    connect.sock = sock;
    connect.multicastAddr = (struct sockaddr *)&maddr;
    connect.offset = 0;

    Stub stub;
    stub.set(UdpTrxConnect, UtUdpTrxConnectFail);
    EXPECT_EQ(MulticastConnect(&connect), nullptr);
    stub.reset(UdpTrxConnect);
    close(fd);
}

TEST_F(UdpTest, UDP_SET_SOCK_OPT_BRANCHES) {
    EXPECT_EQ(UdpSetSockOpt(nullptr, 0, SO_REUSEADDR, nullptr, 0), HLC_ERR);

    UdpSocket sock;
    (void)memset(&sock, 0, sizeof(sock));
    sock.sock.fd = -1;
    int one = 1;
    int zero = 0;
    unsigned char byteVal = 1;

    EXPECT_EQ(UdpSetSockOpt(&sock, 0, SO_REUSEADDR, &one, sizeof(one)), HLC_OK);
    EXPECT_TRUE(sock.sock.reuseFlag);
    EXPECT_EQ(UdpSetSockOpt(&sock, 0, SO_REUSEADDR, nullptr, 0), HLC_ERR);

    EXPECT_EQ(UdpSetSockOpt(&sock, 0, IP_MULTICAST_LOOP, &zero, sizeof(zero)), HLC_OK);
    EXPECT_EQ(sock.multicastLoop, 0);
    EXPECT_EQ(UdpSetSockOpt(&sock, 0, IP_MULTICAST_LOOP, &byteVal, 1), HLC_OK);
    EXPECT_EQ(sock.multicastLoop, 1);
    EXPECT_EQ(UdpSetSockOpt(&sock, 0, IP_MULTICAST_LOOP, nullptr, 1), HLC_ERR);

    struct ip_mreq badMreq;
    (void)memset(&badMreq, 0, sizeof(badMreq));
    badMreq.imr_multiaddr.s_addr = inet_addr("10.0.0.1");
    EXPECT_EQ(UdpSetSockOpt(&sock, 0, IP_ADD_MEMBERSHIP, &badMreq, sizeof(badMreq)), HLC_ERR);
    EXPECT_EQ(UdpSetSockOpt(&sock, 0, IP_DROP_MEMBERSHIP, &badMreq, sizeof(badMreq)), HLC_ERR);
    EXPECT_EQ(UdpSetSockOpt(&sock, 0, IP_ADD_MEMBERSHIP, nullptr, 0), HLC_ERR);

    struct ip_mreq validMreq;
    (void)memset(&validMreq, 0, sizeof(validMreq));
    validMreq.imr_multiaddr.s_addr = inet_addr("225.0.0.1");
    EXPECT_EQ(UdpSetSockOpt(&sock, 0, IP_ADD_MEMBERSHIP, &validMreq, sizeof(validMreq)), HLC_ERR);
    EXPECT_EQ(UdpSetSockOpt(&sock, 0, IP_DROP_MEMBERSHIP, &validMreq, sizeof(validMreq)), HLC_ERR);
}
