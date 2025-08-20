/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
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
#include "gtest/gtest.h"
#include "securec.h"
#include "log.h"
#include "hlc.h"
#include "common.h"
#include "stub.h"
#include "hlc.h"
#include "hlc_config.h"
#include "tcp_mgr.h"

class TcpMgrTest : public ::testing::Test {
public:
    TcpMgrTest() {}

    virtual ~TcpMgrTest() {}

    static void SetUpTestCase()
    {
        HlcInit();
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

int UbrTrxSendSuccess(UbrTrx *trx, const void *buf, uint32_t bufLen) {
    return bufLen;
}

int UbrTrxSendAGAIN(UbrTrx *trx, const void *buf, uint32_t bufLen) {
    return HLC_RETRY;
}

int UbrTrxSendFail(UbrTrx *trx, const void *buf, uint32_t bufLen) {
    return HLC_ERR;
}

TEST_F(TcpMgrTest, TCP_MGR_TEST_OFFSET) {
    EXPECT_EQ(__builtin_offsetof(TcpSocket, sock), 0);
    EXPECT_EQ(__builtin_offsetof(TcpComSocket, sock), 0);
    TcpSocket ts;
    EXPECT_EQ(GET_TCP_SOCKET(&ts.sock), &ts);
    TcpComSocket tcs;
    EXPECT_EQ(GET_TCP_COM_SOCKET(&tcs.sock.sock), &tcs);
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
    EXPECT_EQ(TcpSend(NULL, NULL, 0, 0), HLC_ERR);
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

// TEST_F(TcpMgrTest, TCP_MGR_TEST_SEND_SUCC) {

// }

// TEST_F(TcpMgrTest, TCP_MGR_TEST_RECV_SUCC) {

// }
