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

#include <stdint.h>
#include <string.h>
#include <string>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <pthread.h>
#include <unistd.h>
#include <arpa/inet.h>
#include "gtest/gtest.h"
#include "securec.h"
#include "log.h"
#include "hlc.h"
#include "ubr_wait_util.h"
#include "common.h"
#include "stub.h"
#include "hlc_config.h"
#include "latency_mgr.h"
#include "shm_mgr.h"
#include "ubr_mgr.h"
#include "tcp_mgr.h"
#include "socket_mgr.h"
#include "statistics.h"

class TcpMgrTest : public ::testing::Test {
    void TearDown() override { WaitUbrAsyncClear(); }
public:
    TcpMgrTest() {}

    virtual ~TcpMgrTest() {}

    static void SetUpTestCase()
    {
        HlcInit();
        InitFdStats(9);
        InitFdStats(10);
        InitFdStats(11);
        InitFdStats(15);
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }
};

void* TestSendConnectingFailed(void *arg)
{
    TcpComSocket *sock = (TcpComSocket*)arg;
    sock->sock.sock.bgErrno = ENOTCONN;
    usleep(1); // 模拟建链时延
    sock->sock.sock.status = SOCKET_STATUS_CONNECTED;
    return NULL;
}

void* TestSendConnectingClosed(void *arg)
{
    TcpComSocket *sock = (TcpComSocket*)arg;
    sock->sock.sock.bgErrno = 0;
    usleep(1); // 模拟建链时延
    sock->sock.sock.status = SOCKET_STATUS_CLOSED;
    return NULL;
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_OFFSET) {
    EXPECT_EQ(__builtin_offsetof(TcpSocket, sock), 0);
    EXPECT_EQ(__builtin_offsetof(TcpComSocket, sock), 0);
    EXPECT_EQ(__builtin_offsetof(TcpComSocket, trx), sizeof(TcpSocket));
    EXPECT_EQ(__builtin_offsetof(TcpListenSocket, sock), 0);
    EXPECT_EQ(__builtin_offsetof(TcpListenSocket, listener), sizeof(TcpSocket));
    TcpSocket ts;
    EXPECT_EQ(GET_TCP_SOCKET(&ts.sock), &ts);
    TcpComSocket tcs;
    EXPECT_EQ(GET_TCP_COM_SOCKET(&tcs.sock.sock), &tcs);
    TcpListenSocket tls;
    EXPECT_EQ(GET_TCP_LISTEN_SOCKET(&tls.sock.sock), &tls);
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_TCP_SOCKET_CREATE) {
    Socket *sock = NULL;
    EXPECT_EQ(TcpSocketCreate(NULL, 0, 0, 0), HLC_ERR);

    EXPECT_EQ(TcpSocketCreate(&sock, 1, AF_INET, SOCK_NONBLOCK), HLC_OK);
    EXPECT_EQ(sock->status, SOCKET_STATUS_CREATED);
    EXPECT_EQ(sock->sflag, SOCK_NONBLOCK);
    EXPECT_EQ(sock->fd, 1);
    EXPECT_EQ(sock->domain, AF_INET);
    free(GET_TCP_SOCKET(sock));
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_SEND_FAILED) {
    TcpComSocket sock;
    sock.sock.sock.fd = 1;
    sock.sock.sock.sflag = 0;
    sock.sock.sock.status = SOCKET_STATUS_CLOSING;
    EXPECT_EQ(TcpSend(&sock, NULL, 0, 0), HLC_ERR); // closing，不允许发送
    EXPECT_EQ(errno, EPIPE);
    sock.sock.sock.status = SOCKET_STATUS_CREATED;
    EXPECT_EQ(TcpSend(&sock, NULL, 0, 0), HLC_ERR); // non-connect
    EXPECT_EQ(errno, ENOTCONN);
    sock.sock.sock.sflag = SOCK_NONBLOCK;
    sock.sock.sock.status = SOCKET_STATUS_CONNECTING;
    sock.sock.sock.bgErrno = 0;
    EXPECT_EQ(TcpSend(&sock, NULL, 0, MSG_DONTWAIT), HLC_ERR); // non-blocking connecting
    EXPECT_EQ(errno, EAGAIN);
    sock.sock.sock.bgErrno = EINPROGRESS;
    EXPECT_EQ(TcpSend(&sock, NULL, 0, 0), HLC_ERR); // non-blocking connecting
    EXPECT_EQ(errno, EINPROGRESS);

    sock.sock.sock.sflag = 0;
    sock.sock.sock.status = SOCKET_STATUS_CONNECTING;
    sock.sock.sock.bgErrno = 0;
    pthread_t tid;
    pthread_create(&tid, NULL, TestSendConnectingFailed, &sock);
    EXPECT_EQ(TcpSend(&sock, NULL, 0, 0), HLC_ERR); // blocking wait
    EXPECT_EQ(errno, ENOTCONN); // 连接失败

    sock.sock.sock.sflag = 0;
    sock.sock.sock.status = SOCKET_STATUS_CONNECTING;
    sock.sock.sock.bgErrno = 0;
    pthread_t tid2;
    pthread_create(&tid2, NULL, TestSendConnectingClosed, &sock);
    EXPECT_EQ(TcpSend(&sock, NULL, 0, 0), HLC_ERR); // blocking wait
    EXPECT_EQ(errno, EPIPE); // 连接失败
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_RECV_FAIL) {
    TcpComSocket sock;
    sock.sock.sock.fd = 1;
    sock.sock.sock.sflag = 0;
    sock.sock.sock.status = SOCKET_STATUS_CLOSED;
    EXPECT_EQ(TcpRecv(&sock, NULL, 0, 0), 0); // 值为0
    sock.sock.sock.status = SOCKET_STATUS_CREATED;
    EXPECT_EQ(TcpRecv(&sock, NULL, 0, 0), HLC_ERR);
}

int UbrTrxSendFail(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    return HLC_ERR;
}

int UbrTrxSendRetry(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    return HLC_RETRY;
}

int UbrTrxSendSuccess(UbrTrx *trx, const void *buf, uint32_t bufLen)
{
    return bufLen;
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_TCP_SEND) {
    TcpComSocket sock;
    sock.sock.sock.fd = 11;
    sock.sock.sock.domain = AF_INET;
    sock.sock.sock.sflag = 0;
    sock.sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    sock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    UbrTrx trx;
    sock.trx = &trx;

    uint8_t sntf[256];
    Stub stub;
    stub.set(UbrTrxSend, UbrTrxSendFail);
    EXPECT_EQ(TcpSend(&sock, sntf, 256, 0), HLC_ERR); // 阻塞失败
    EXPECT_EQ(errno, EPIPE);
    stub.reset(UbrTrxSend);

    errno = 0;
    stub.set(UbrTrxSend, UbrTrxSendSuccess);
    EXPECT_EQ(TcpSend(&sock, sntf, 256, 0), 256); // 阻塞成功
    EXPECT_EQ(errno, 0);
    stub.reset(UbrTrxSend);

    errno = 0;
    stub.set(UbrTrxSend, UbrTrxSendFail);
    EXPECT_EQ(TcpSend(&sock, sntf, 256, MSG_DONTWAIT), -1); // 非阻塞失败
    EXPECT_EQ(errno, EPIPE);
    stub.reset(UbrTrxSend);

    errno = 0;
    stub.set(UbrTrxSend, UbrTrxSendRetry);
    EXPECT_EQ(TcpSend(&sock, sntf, 256, MSG_DONTWAIT), -1); // 非阻塞重试
    EXPECT_EQ(errno, EAGAIN);
    stub.reset(UbrTrxSend);

    errno = 0;
    stub.set(UbrTrxSend, UbrTrxSendSuccess);
    EXPECT_EQ(TcpSend(&sock, sntf, 256, MSG_DONTWAIT), 256); // 非阻塞成功
    EXPECT_EQ(errno, 0);
    stub.reset(UbrTrxSend);
}

int UbrTrxRecvFail(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    return HLC_ERR;
}

int UbrTrxRecvRetry(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    return HLC_RETRY;
}

int UbrTrxRecvSuccess(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    return bufLen;
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_TCP_RECV) {
    TcpComSocket sock;
    sock.sock.sock.fd = 11;
    sock.sock.sock.domain = AF_INET;
    sock.sock.sock.sflag = 0;
    sock.sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    sock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    UbrTrx trx;
    sock.trx = &trx;

    uint8_t rcvf[256];
    Stub stub;
    stub.set(UbrTrxRecvBlockMode, UbrTrxRecvFail);
    EXPECT_EQ(TcpRecv(&sock, rcvf, 256, 0), HLC_ERR); // 阻塞失败
    EXPECT_EQ(errno, EPIPE);
    stub.reset(UbrTrxRecvBlockMode);

    errno = 0;
    stub.set(UbrTrxRecvBlockMode, UbrTrxRecvSuccess);
    EXPECT_EQ(TcpRecv(&sock, rcvf, 256, 0), 256); // 阻塞成功
    EXPECT_EQ(errno, 0);
    stub.reset(UbrTrxRecvBlockMode);

    errno = 0;
    stub.set(UbrTrxRecv, UbrTrxRecvFail);
    EXPECT_EQ(TcpRecv(&sock, rcvf, 256, MSG_DONTWAIT), -1); // 非阻塞失败
    EXPECT_EQ(errno, EPIPE);
    stub.reset(UbrTrxRecv);

    errno = 0;
    stub.set(UbrTrxRecv, UbrTrxRecvRetry);
    EXPECT_EQ(TcpRecv(&sock, rcvf, 256, MSG_DONTWAIT), -1); // 非阻塞重试
    EXPECT_EQ(errno, EAGAIN);
    stub.reset(UbrTrxRecv);

    errno = 0;
    stub.set(UbrTrxRecv, UbrTrxRecvSuccess);
    EXPECT_EQ(TcpRecv(&sock, rcvf, 256, MSG_DONTWAIT), 256); // 非阻塞成功
    EXPECT_EQ(errno, 0);
    stub.reset(UbrTrxRecv);
}

UbrListener *UbrListenerCreateStub(const char *listenerName, const uint32_t fd)
{
    UbrListener *listener = (UbrListener *)malloc(sizeof(UbrListener));
    return listener;
}

RETURN_CODE UbrListenerAcceptRetryStub(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr, const UbrTrxType type)
{
    return HLC_RETRY;
}

RETURN_CODE UbrListenerAcceptSuccessStub(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr, const UbrTrxType type)
{
    *ubrTrxPtr = (UbrTrx *)calloc(1, sizeof(UbrTrx));
    strcpy((*ubrTrxPtr)->remoteShm.name, "HLC_127.0.0.1:50000_CLIENT");
    strcpy((*ubrTrxPtr)->localShm.name, "HLC_127.0.0.1:50000_CLIENT");
    return HLC_OK;
}

RETURN_CODE UbrTrxConnectStub(const char *listenerName, const char *localName, const uint32_t fd, UbrTrx **ubrTrxPtr,
    const UbrTrxType type, uint32_t isLocal)
{
    return HLC_OK;
}

RETURN_CODE UbrTrxConnectFillStub(const char *listenerName, const char *localName, const uint32_t fd,
    UbrTrx **ubrTrxPtr, const UbrTrxType type, uint32_t isLocal)
{
    *ubrTrxPtr = (UbrTrx *)calloc(1, sizeof(UbrTrx));
    return HLC_OK;
}


TEST_F(TcpMgrTest, TCP_MGR_TEST_CONNECT) {
    Socket *sock = NULL;
    EXPECT_EQ(TcpSocketCreate(&sock, 1, AF_INET, SOCK_NONBLOCK), HLC_OK);   //创建socket
    EXPECT_EQ(sock->status, SOCKET_STATUS_CREATED);
    EXPECT_EQ(sock->sflag, SOCK_NONBLOCK);
    EXPECT_EQ(sock->fd, 1);
    EXPECT_EQ(sock->domain, AF_INET);
    g_socketMgr.table[1] = sock;

    struct sockaddr_in server_addr;
    memset_s(&server_addr, sizeof(server_addr), 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET; // IPv4
    server_addr.sin_port = htons(51022); // 端口号 51022
    server_addr.sin_addr.s_addr = inet_addr("127.0.0.1"); // IP地址

    memcpy_s(&g_socketMgr.table[1]->localAddr, sizeof(sockaddr_in), &server_addr, sizeof(sockaddr_in));
    g_socketMgr.table[1]->status = SOCKET_STATUS_BIND;    // bind本地地址

    Stub stub;
    stub.set(UbrListenerCreate, UbrListenerCreateStub);
    EXPECT_EQ(TcpListenSocketCreate(GET_TCP_SOCKET(g_socketMgr.table[1])), HLC_OK); //listen成功
    EXPECT_EQ(g_socketMgr.table[1]->status, SOCKET_STATUS_LISTENED);
    stub.reset(UbrListenerCreate);

    struct sockaddr_in client_addr;
    memset_s(&client_addr, sizeof(server_addr), 0, sizeof(client_addr));
    client_addr.sin_family = AF_INET; // IPv4
    client_addr.sin_port = htons(51023); // 端口号 51023
    client_addr.sin_addr.s_addr = inet_addr("127.0.0.1"); // IP地址

    stub.set(UbrListenerAccept, UbrListenerAcceptRetryStub);
    g_socketMgr.table[1]->sflag = SOCK_NONBLOCK;
    socklen_t addrLen;
    EXPECT_EQ(TcpListenSocketAccept(GET_TCP_LISTEN_SOCKET(g_socketMgr.table[1]),
        (struct sockaddr*)&client_addr, &addrLen), -1);
    EXPECT_EQ(errno, EAGAIN);   // accept失败
    stub.reset(UbrListenerAccept);

    stub.set(UbrListenerAccept, UbrListenerAcceptSuccessStub);
    g_socketMgr.table[1]->sflag = 0;
    int fdClient = TcpListenSocketAccept(GET_TCP_LISTEN_SOCKET(g_socketMgr.table[1]),
        (struct sockaddr*)&client_addr, &addrLen);
    TcpComSocket *tcpComSocket = GET_TCP_COM_SOCKET(g_socketMgr.table[fdClient]);
    free(tcpComSocket->trx);
    tcpComSocket->trx = NULL;
    EXPECT_NE(fdClient, -1);
    EXPECT_EQ(tcpComSocket->sock.sock.fd, fdClient);    // accept成功
    stub.reset(UbrListenerAccept);

    stub.set(UbrTrxConnect, UbrTrxConnectStub);
    tcpComSocket->sock.sock.status = SOCKET_STATUS_CONNECTED;
    EXPECT_EQ(TcpSocketConnect(&tcpComSocket->sock, (const struct sockaddr*)&client_addr, sizeof(client_addr)), HLC_ERR);
    EXPECT_EQ(errno, EISCONN);
    tcpComSocket->sock.sock.status = SOCKET_STATUS_LISTENED;
    EXPECT_EQ(TcpSocketConnect(&tcpComSocket->sock, (const struct sockaddr*)&client_addr, sizeof(client_addr)), HLC_ERR);
    tcpComSocket->sock.sock.status = SOCKET_STATUS_CREATED;
    tcpComSocket->sock.sock.sflag = 0;
    EXPECT_EQ(TcpSocketConnect(&tcpComSocket->sock, (const struct sockaddr*)&client_addr, sizeof(client_addr)), HLC_ERR);
    tcpComSocket = GET_TCP_COM_SOCKET(g_socketMgr.table[fdClient]);
    EXPECT_EQ(tcpComSocket->sock.sock.status, SOCKET_STATUS_CONNECTING);    // connect失败
    stub.reset(UbrTrxConnect);

    stub.set(UbrTrxConnect, UbrTrxConnectFillStub);
    tcpComSocket->sock.sock.status = SOCKET_STATUS_BIND;
    EXPECT_EQ(TcpSocketConnect(&tcpComSocket->sock, (const struct sockaddr*)&client_addr, sizeof(client_addr)), HLC_OK);
    tcpComSocket = GET_TCP_COM_SOCKET(g_socketMgr.table[fdClient]);
    free(tcpComSocket->trx);    // trx资源释放
    tcpComSocket->trx = NULL;
    EXPECT_EQ(tcpComSocket->sock.sock.status, SOCKET_STATUS_CONNECTED); // connect成功
    stub.reset(UbrTrxConnect);
    
    stub.set(UbrTrxConnect, UbrTrxConnectFillStub);
    TcpSocket *tcpSock = &tcpComSocket->sock;
    tcpSock->sock.sflag = SOCK_NONBLOCK;
    tcpSock->sock.status = SOCKET_STATUS_BIND;
    tcpSock->sock.bgErrno = 0;
    EXPECT_EQ(TcpSocketConnect(tcpSock, (const struct sockaddr*)&client_addr, sizeof(client_addr)), HLC_ERR);
    Socket ** s = &(g_socketMgr.table[fdClient]);
    while ( g_socketMgr.table[fdClient] != NULL && g_socketMgr.table[fdClient]->bgErrno == EINPROGRESS); // 等待建链完成
    if (g_socketMgr.table[fdClient] != NULL) {
        printf("connect success\n");
        tcpComSocket = GET_TCP_COM_SOCKET(g_socketMgr.table[fdClient]);
        EXPECT_EQ(g_socketMgr.table[fdClient]->status, SOCKET_STATUS_CONNECTED);
        free(tcpComSocket->trx);    // trx资源释放
        tcpComSocket->trx = NULL;
    }
    stub.reset(UbrTrxConnect);

    free(GET_TCP_SOCKET(g_socketMgr.table[fdClient]));  // socket资源释放
    g_socketMgr.table[fdClient] = NULL;

    free(GET_TCP_SOCKET(g_socketMgr.table[1]));
    g_socketMgr.table[1] = NULL;
}

RETURN_CODE UbrTrxCloseStub(UbrTrx *trx)
{
    if (trx != NULL) {
        FREE_PTR(trx);
        return HLC_OK;
    }
    return HLC_ERR;
}

RETURN_CODE UbrListenerDestroyStub(UbrListener *listener)
{
    if (listener != NULL) {
        FREE_PTR(listener);
        return HLC_OK;
    }
    return HLC_ERR;
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_TCP_CLOSE) {
    Socket *sock = NULL;
    EXPECT_EQ(TcpSocketCreate(&sock, 15, AF_INET, SOCK_NONBLOCK), HLC_OK);   //创建socket
    EXPECT_EQ(sock->status, SOCKET_STATUS_CREATED);
    EXPECT_EQ(sock->sflag, SOCK_NONBLOCK);
    EXPECT_EQ(sock->fd, 15);
    EXPECT_EQ(sock->domain, AF_INET);
    EXPECT_EQ(sock->type, SOCKET_TYPE_TCP);
    g_socketMgr.table[15] = sock;

    struct sockaddr_in server_addr;
    memset_s(&server_addr, sizeof(server_addr), 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET; // IPv4
    server_addr.sin_port = htons(51022); // 端口号 51022
    server_addr.sin_addr.s_addr = inet_addr("127.0.0.1"); // IP地址
    bind(15, (struct sockaddr*)&server_addr, sizeof(server_addr));

    printf("start close test\n");

    TcpSocket *tcpSock = NULL;
    EXPECT_EQ(TcpSocketClose(tcpSock), HLC_ERR);
    printf("case 0 pass\n");
    tcpSock = (TcpSocket *)calloc(1, sizeof(TcpSocket));
    (void)memcpy_s(&tcpSock->sock, sizeof(Socket), sock, sizeof(Socket));
    g_socketMgr.table[15] = &tcpSock->sock;
    tcpSock->sock.type = SOCKET_TYPE_UDP;
    EXPECT_EQ(TcpSocketClose(tcpSock), HLC_ERR);
    printf("case 1 pass\n");

    tcpSock = (TcpSocket *)calloc(1, sizeof(TcpSocket));
    (void)memcpy_s(&tcpSock->sock, sizeof(Socket), sock, sizeof(Socket));
    g_socketMgr.table[15] = &tcpSock->sock;
    tcpSock->sock.type = SOCKET_TYPE_TCP;
    EXPECT_EQ(TcpSocketClose(tcpSock), HLC_OK);
    printf("case 2 pass\n");

    tcpSock = (TcpSocket *)calloc(1, sizeof(TcpSocket));
    (void)memcpy_s(&tcpSock->sock, sizeof(Socket), sock, sizeof(Socket));
    tcpSock->sock.status = SOCKET_STATUS_CONNECTED;
    tcpSock->sock.type = SOCKET_TYPE_TCP_CLIENT;

    TcpComSocket *tcpComSock = (TcpComSocket *)calloc(1, sizeof(TcpComSocket));
    (void)memcpy_s(&tcpComSock->sock, sizeof(TcpSocket), tcpSock, sizeof(TcpSocket));
    g_socketMgr.table[15] = &tcpComSock->sock.sock;

    Stub stub;
    stub.set(UbrTrxClose, UbrTrxCloseStub);
    tcpComSock->trx = (UbrTrx *)calloc(1, sizeof(UbrTrx));
    EXPECT_EQ(TcpSocketClose(&tcpComSock->sock), HLC_OK);
    printf("case 3 pass\n");
    stub.reset(UbrTrxClose);

    (void)memcpy_s(&tcpSock->sock, sizeof(Socket), sock, sizeof(Socket));
    tcpSock->sock.status = SOCKET_STATUS_LISTENED;
    tcpSock->sock.type = SOCKET_TYPE_TCP_LISTEN;

    TcpListenSocket *tcpListenSock = (TcpListenSocket *)calloc(1, sizeof(TcpListenSocket));
    (void)memcpy_s(&tcpListenSock->sock, sizeof(TcpSocket), tcpSock, sizeof(TcpSocket));
    g_socketMgr.table[15] = &tcpListenSock->sock.sock;

    stub.set(UbrListenerDestroy, UbrListenerDestroyStub);
    tcpListenSock->listener = (UbrListener *)calloc(1, sizeof(UbrListener));
    EXPECT_EQ(TcpSocketClose(&tcpListenSock->sock), HLC_OK);
    printf("case 4 pass\n");
    stub.reset(UbrListenerDestroy);

    g_socketMgr.table[15] = NULL;
    FREE_PTR(tcpSock);
    FREE_PTR(sock);
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_TCP_CLOSE_CALLBACK) {
    Socket *sock = NULL;
    EXPECT_EQ(TcpSocketCreate(&sock, 15, AF_INET, SOCK_NONBLOCK), HLC_OK);   //创建socket
    EXPECT_EQ(sock->status, SOCKET_STATUS_CREATED);
    EXPECT_EQ(sock->sflag, SOCK_NONBLOCK);
    EXPECT_EQ(sock->fd, 15);
    EXPECT_EQ(sock->domain, AF_INET);
    EXPECT_EQ(sock->type, SOCKET_TYPE_TCP);
    
    struct sockaddr_in server_addr;
    memset_s(&server_addr, sizeof(server_addr), 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET; // IPv4
    server_addr.sin_port = htons(51022); // 端口号 51022
    server_addr.sin_addr.s_addr = inet_addr("127.0.0.1"); // IP地址
    bind(15, (struct sockaddr*)&server_addr, sizeof(server_addr));

    TcpSocket *tcpSock = (TcpSocket *)calloc(1, sizeof(TcpSocket));
    (void)memcpy_s(&tcpSock->sock, sizeof(Socket), sock, sizeof(Socket));
    TcpComSocket *tcpComSock = (TcpComSocket *)calloc(1, sizeof(TcpComSocket));
    (void)memcpy_s(&tcpComSock->sock, sizeof(TcpSocket), tcpSock, sizeof(TcpSocket));
    tcpComSock->trx = NULL;

    EXPECT_EQ(BeforeSocketClose(NULL), HLC_ERR);
    EXPECT_EQ(BeforeSocketClose(sock), HLC_OK);
    EXPECT_EQ(AfterSocketClose(NULL), HLC_ERR);
    EXPECT_EQ(AfterSocketClose(sock), HLC_OK);

    g_socketMgr.table[15] = NULL;
    FREE_PTR(sock);
    FREE_PTR(tcpSock);
    FREE_PTR(tcpComSock);
}

ssize_t ReturnErr() {
    return -1;
}
TEST_F(TcpMgrTest, TEST_SEND_RECV_BRANCH_COVER) {
    Stub stub;
    TcpComSocket tcpComSock;
    tcpComSock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    UbrTrx trx;
    tcpComSock.trx = &trx;
    tcpComSock.trx->ubrTx.trxState = UBR_STATE_CLOSED;
    tcpComSock.sock.sock.closeType = UBR_CALL_BACK_CLOSE;

    stub.set(UbrTrxSend, ReturnErr);
    stub.set(UbrTrxRecv, ReturnErr);
    tcpComSock.sock.sock.sflag = O_NONBLOCK;
    TcpSend(&tcpComSock, nullptr, 0, 0);
    TcpRecv(&tcpComSock, nullptr, 0, 0);
    tcpComSock.sock.sock.sflag = 0;
    TcpSend(&tcpComSock, nullptr, 0, 0);
    TcpRecv(&tcpComSock, nullptr, 0, 0);
    stub.reset(UbrTrxRecv);
    stub.reset(UbrTrxSend);
}

ssize_t ReturnRetry() {
    return HLC_RETRY;
}
ssize_t ReturnOK() {
    return HLC_OK;
}
TEST_F(TcpMgrTest, TEST_TcpWritev) {
    Stub stub;
    TcpComSocket tcpComSock;
    UbrTrx trx;
    tcpComSock.trx = &trx;
    tcpComSock.trx->ubrTx.trxState = UBR_STATE_CLOSED;
    tcpComSock.sock.sock.closeType = UBR_CALL_BACK_CLOSE;

    tcpComSock.sock.sock.status = SOCKET_STATUS_CLOSING;
    TcpWritev(&tcpComSock, nullptr, 0);

    tcpComSock.sock.sock.status = SOCKET_STATUS_CONNECTING;
    tcpComSock.sock.sock.sflag = O_NONBLOCK;
    TcpWritev(&tcpComSock, nullptr, 0);

    tcpComSock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    stub.set(UbrTrxWritev, ReturnErr);
    tcpComSock.sock.sock.sflag = O_NONBLOCK;
    TcpWritev(&tcpComSock, nullptr, 0);
    tcpComSock.sock.sock.sflag = 0;
    TcpWritev(&tcpComSock, nullptr, 0);
    tcpComSock.sock.sock.closeType = UBR_SEND_CLOSE;
    tcpComSock.sock.sock.sflag = O_NONBLOCK;
    TcpWritev(&tcpComSock, nullptr, 0);
    tcpComSock.sock.sock.sflag = 0;
    TcpWritev(&tcpComSock, nullptr, 0);
    stub.reset(UbrTrxWritev);

    stub.set(UbrTrxWritev, ReturnRetry);
    tcpComSock.sock.sock.sflag = O_NONBLOCK;
    TcpWritev(&tcpComSock, nullptr, 0);
    stub.reset(UbrTrxWritev);

    stub.set(UbrTrxWritev, ReturnOK);
    tcpComSock.sock.sock.sflag = O_NONBLOCK;
    TcpWritev(&tcpComSock, nullptr, 0);
    tcpComSock.sock.sock.sflag = 0;
    TcpWritev(&tcpComSock, nullptr, 0);
    stub.reset(UbrTrxWritev);
}

TEST_F(TcpMgrTest, TEST_TcpReadv) {
    Stub stub;
    TcpComSocket tcpComSock;
    UbrTrx trx;
    tcpComSock.trx = &trx;
    tcpComSock.trx->ubrTx.trxState = UBR_STATE_CLOSED;
    tcpComSock.sock.sock.closeType = UBR_CALL_BACK_CLOSE;

    tcpComSock.sock.sock.status = SOCKET_STATUS_CLOSING;
    TcpReadv(&tcpComSock, nullptr, 0);

    tcpComSock.sock.sock.status = SOCKET_STATUS_CONNECTING;
    tcpComSock.sock.sock.sflag = O_NONBLOCK;
    TcpReadv(&tcpComSock, nullptr, 0);

    tcpComSock.sock.sock.sflag = O_NONBLOCK;
    tcpComSock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    stub.set(UbrTrxReadv, ReturnErr);
    TcpReadv(&tcpComSock, nullptr, 0);
    tcpComSock.sock.sock.closeType = UBR_SEND_CLOSE;
    TcpReadv(&tcpComSock, nullptr, 0);
    stub.reset(UbrTrxReadv);
    stub.set(UbrTrxReadv, ReturnRetry);
    TcpReadv(&tcpComSock, nullptr, 0);
    stub.reset(UbrTrxReadv);
    stub.set(UbrTrxReadv, ReturnOK);
    TcpReadv(&tcpComSock, nullptr, 0);
    stub.reset(UbrTrxReadv);

    tcpComSock.sock.sock.sflag = 0;
    tcpComSock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    tcpComSock.sock.sock.closeType = UBR_CALL_BACK_CLOSE;
    stub.set(UbrTrxReadvBlockMode, ReturnErr);
    TcpReadv(&tcpComSock, nullptr, 0);
    tcpComSock.sock.sock.closeType = UBR_SEND_CLOSE;
    TcpReadv(&tcpComSock, nullptr, 0);
    stub.reset(UbrTrxReadvBlockMode);
    stub.set(UbrTrxReadvBlockMode, ReturnOK);
    TcpReadv(&tcpComSock, nullptr, 0);
    stub.reset(UbrTrxReadvBlockMode);
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_LISTEN_SOCKET_CREATE_FAIL) {
    // tcpSock 为空
    EXPECT_EQ(TcpListenSocketCreate(NULL), HLC_ERR);

    // status > BIND
    TcpSocket tcpSock;
    memset(&tcpSock, 0, sizeof(tcpSock));
    tcpSock.sock.status = SOCKET_STATUS_LISTENED;
    tcpSock.sock.fd = 1;
    EXPECT_EQ(TcpListenSocketCreate(&tcpSock), HLC_ERR);

    tcpSock.sock.status = SOCKET_STATUS_CONNECTED;
    tcpSock.sock.fd = 1;
    EXPECT_EQ(TcpListenSocketCreate(&tcpSock), HLC_ERR);

    // status == BIND，但 localAddr family 非法，FormatIPv4Address 返回 NULL
    TcpSocket tcpSockBadAddr;
    memset(&tcpSockBadAddr, 0, sizeof(tcpSockBadAddr));
    tcpSockBadAddr.sock.status = SOCKET_STATUS_BIND;
    tcpSockBadAddr.sock.fd = 2;
    tcpSockBadAddr.sock.localAddr.sa_family = AF_UNSPEC;
    EXPECT_EQ(TcpListenSocketCreate(&tcpSockBadAddr), HLC_ERR);

    tcpSockBadAddr.sock.localAddr.sa_family = AF_INET6;
    EXPECT_EQ(TcpListenSocketCreate(&tcpSockBadAddr), HLC_ERR);
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_SOCKET_SHUTDOWN_FAIL) {
    // tcpSock 为空
    EXPECT_EQ(TcpSocketShutdown(NULL, SHUT_RDWR), HLC_ERR);

    // 状态 >= CLOSING
    TcpComSocket comSock;
    memset(&comSock, 0, sizeof(comSock));
    comSock.sock.sock.status = SOCKET_STATUS_CLOSING;
    errno = 0;
    EXPECT_EQ(TcpSocketShutdown(&comSock.sock, SHUT_RDWR), HLC_ERR);
    EXPECT_EQ(errno, EBADF);

    // trx 为空
    comSock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    comSock.trx = NULL;
    errno = 0;
    EXPECT_EQ(TcpSocketShutdown(&comSock.sock, SHUT_RDWR), HLC_ERR);
    EXPECT_EQ(errno, ENOTCONN);
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_SENDMSG) {
    TcpComSocket comSock;
    memset(&comSock, 0, sizeof(comSock));

    // sock 为空
    errno = 0;
    EXPECT_EQ(TcpSendmsg(NULL, NULL, 0), -1);
    EXPECT_EQ(errno, EBADF);

    // iovlen 超限
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iovlen = MAX_SUPPORTED_IOVEC_LEN; // 1 + 1024 > 1024
    EXPECT_EQ(TcpSendmsg(&comSock, &msg, 0), -1);

    // 正常路径，stub TcpWritev
    Stub stub;
    stub.set(TcpWritev, ReturnOK);
    struct iovec iov[1];
    iov[0].iov_base = NULL;
    iov[0].iov_len = 0;
    msg.msg_iovlen = 1;
    msg.msg_iov = iov;
    EXPECT_EQ(TcpSendmsg(&comSock, &msg, 0), 0);
    stub.reset(TcpWritev);
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_RECVMSG) {
    TcpComSocket comSock;
    memset(&comSock, 0, sizeof(comSock));

    // sock 为空
    errno = 0;
    EXPECT_EQ(TcpRecvmsg(NULL, NULL, 0), -1);
    EXPECT_EQ(errno, EBADF);

    // 正常路径，stub TcpReadv
    Stub stub;
    stub.set(TcpReadv, ReturnOK);
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    struct iovec iov[1];
    iov[0].iov_base = NULL;
    iov[0].iov_len = 0;
    msg.msg_iovlen = 1;
    msg.msg_iov = iov;
    EXPECT_EQ(TcpRecvmsg(&comSock, &msg, 0), 0);
    stub.reset(TcpReadv);
}
static RETURN_CODE UbrListenerAcceptSuccessBadShmNameStub(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr,
    const UbrTrxType type)
{
    // remoteShm.name无":"分隔符, 触发FillSockAddrAfterAccept内部FillSockAddrByShmName解析失败
    *ubrTrxPtr = (UbrTrx *)calloc(1, sizeof(UbrTrx));
    strcpy((*ubrTrxPtr)->remoteShm.name, "HLC_InvalidNameNoColon_CLIENT");
    return HLC_OK;
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_ACCEPT_FILLADDR_FAIL) {
    // FillSockAddrAfterAccept失败路径(补MpaCloseFd防fd泄漏)
    UbrListener dummyListener;
    memset(&dummyListener, 0, sizeof(dummyListener));
    TcpListenSocket listenSock;
    memset(&listenSock, 0, sizeof(listenSock));
    listenSock.sock.sock.fd = 10;
    listenSock.sock.sock.type = SOCKET_TYPE_TCP_LISTEN;
    listenSock.sock.sock.status = SOCKET_STATUS_LISTENED;
    listenSock.listener = &dummyListener;

    Stub stub;
    stub.set(UbrListenerAccept, UbrListenerAcceptSuccessBadShmNameStub);
    stub.set(UbrTrxClose, UbrTrxCloseStub);
    struct sockaddr addr;
    socklen_t addrLen = sizeof(addr);
    // 对端shmName非法 → 地址填充失败, 关闭新分配fd并返回失败
    EXPECT_EQ(TcpListenSocketAccept(&listenSock, &addr, &addrLen), -1);

    // addr/addrLen均为NULL: 不向应用回填地址, accept仍成功
    stub.set(UbrListenerAccept, UbrListenerAcceptSuccessStub);
    int fdClient = TcpListenSocketAccept(&listenSock, NULL, NULL);
    EXPECT_NE(fdClient, -1);
    TcpComSocket *tcpComSocket = GET_TCP_COM_SOCKET(g_socketMgr.table[fdClient]);
    free(tcpComSocket->trx);
    tcpComSocket->trx = NULL;
    g_socketMgr.table[fdClient] = NULL;
    free(tcpComSocket);
    stub.reset(UbrListenerAccept);
    stub.reset(UbrTrxClose);
}
