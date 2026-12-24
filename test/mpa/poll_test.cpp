/*
 * Copyright (c) 2026 Huawei Technologies Co., Ltd.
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

#include <sys/poll.h>
#include <sys/socket.h>
#include <iostream>
#include <thread>
#include <cstdint>
#include <errno.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include "stub.h"
#include "gtest/gtest.h"
#include "hlc.h"
#include "ubr_wait_util.h"
#include "socket_mgr.h"
#include "shm_mgr.h"
#include "udp_mgr.h"
#include "udp_utils.h"
#include "latency_mgr.h"
#include "tcp_socket_def.h"
#include "mpa_poll.h"
#include "mpa_poll_util.h"

extern char g_listenName[SHM_MAX_NAME_BUFF_LEN];
extern char g_clientName[SHM_MAX_NAME_BUFF_LEN];
extern char g_serverName[SHM_MAX_NAME_BUFF_LEN];

class PollTest : public ::testing::Test{
    void TearDown() override { WaitUbrAsyncClear(); }
public:
    PollTest() {}
 
    virtual ~PollTest() {}

    static void SetUpTestCase()
    {
        HlcInit();
        InitFdStats(0);
        SetShmType(SHM_TYPE_IPC);
        pid_t pid = getpid();
        snprintf_s(g_listenName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
            "%d_%s", pid, SERVER_LISTENER_NAME_SUFFIX);
        snprintf_s(g_clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
            "%d_%s", pid, CLIENT_SHM_NAME_SUFFIX);
        snprintf_s(g_serverName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
            "%d_%s", pid, SERVER_SHM_NAME_SUFFIX);
        g_hlcConfig->connectTimeout = 30;
        g_hlcConfig->flyingIoTimeOut = 1;
    }

    static void TearDownTestCase()
    {
        HlcFini();
    }
};


#define BUFFER_SIZE 256
#define SYS_SERVER_LISTEN_PORT 34288
#define HLC_SERVER_LISTEN_PORT 50200
#define SYS_IO_NUM 3


void PollServer(int listenFd, int pollTimeout)
{
    struct sockaddr_in remoteAddr;
    socklen_t addrLen = (socklen_t)sizeof(struct sockaddr_in);
    struct pollfd fds[10];
    uint32_t validIdx = 0;
    fds[validIdx].fd = listenFd;
    fds[validIdx].events = POLLIN;
    int ioNum = 0;
    while (1) {
        int rdCnt = poll(fds, validIdx + 1, pollTimeout);
        ASSERT_NE(rdCnt, -1);
        for (uint32_t i = 0; i < validIdx + 1; ++i) {
            if (fds[i].revents & POLLIN) {
                int fd = fds[i].fd;
                if (fd == listenFd) {
                    printf("[Server] start accept. listenFd=%d\n", listenFd);
                    int serverFd = accept(listenFd, (struct sockaddr*)&remoteAddr, &addrLen);
                    ASSERT_NE(serverFd, -1);
                    printf("[Server] accept succ. serverFd=%d\n", serverFd);

                    // 将通信的fd添加到poll中
                    ++validIdx;
                    fds[validIdx].fd = serverFd;
                    fds[validIdx].events = POLLIN;
                } else {
                    char recvBuf[BUFFER_SIZE] = {0};
                    int recvLen = recv(fd, recvBuf, BUFFER_SIZE, 0);
                    ++ioNum;
                    if (ioNum >= SYS_IO_NUM) {
                        printf("[Server] recv total end.\n");
                        close(fd);
                        return;
                    }
                }
            }
        }
    }
}

void PollClient(int listenPort)
{
    int clientFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(clientFd, -1);
    struct sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(listenPort);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    ASSERT_NE(connect(clientFd, (struct sockaddr*)&serverAddr, sizeof(struct sockaddr_in)), -1);
    char sendBuf[BUFFER_SIZE] = {0};
    for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
        sendBuf[i] = i;
    }
    for (uint32_t i = 0; i < SYS_IO_NUM; ++i) {
        int sendLen = send(clientFd, sendBuf, BUFFER_SIZE, 0);
        printf("[Client] send end. sendLen=%d, errno=%d\n", sendLen, errno);
        ASSERT_EQ(sendLen, BUFFER_SIZE);
        usleep(1000);
    }
    close(clientFd);
}

TEST_F(PollTest, TEST_SYS_POLL_TCP) {
    // server
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    int opt = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));  // 设置地址重用
    struct sockaddr_in localAddr;
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(SYS_SERVER_LISTEN_PORT);
    inet_pton(AF_INET, "127.0.0.1", &localAddr.sin_addr);
    socklen_t addrLen = (socklen_t)sizeof(struct sockaddr_in);
    int rc = bind(listenFd, (struct sockaddr*)&localAddr, sizeof(struct sockaddr_in));
    if(rc == -1) {
        printf("bind failed, errno=%d\n", errno);
        ASSERT_NE(rc, -1);
    }
    rc = listen(listenFd, 10);
    if(rc == -1) {
        printf("listen failed, errno=%d\n", errno);
        ASSERT_NE(rc, -1);
    }

    std::thread serverTh1(PollServer, listenFd, 0);   // 非阻塞模式
    std::thread clientTh1(PollClient, SYS_SERVER_LISTEN_PORT);
    clientTh1.join();
    serverTh1.join();
    usleep(1000);
    printf("======== sysepoll non-block mode end ========\n");

    std::thread serverTh2(PollServer, listenFd, 50);   // timeout模式
    std::thread clientTh2(PollClient, SYS_SERVER_LISTEN_PORT);
    clientTh2.join();
    serverTh2.join();
    usleep(1000);
    printf("======== sysepoll timeout mode end ========\n");

    std::thread serverTh3(PollServer, listenFd, -1);   // 阻塞模式
    std::thread clientTh3(PollClient, SYS_SERVER_LISTEN_PORT);
    clientTh3.join();
    serverTh3.join();
    usleep(1000);
    printf("======== sysepoll block mode end ========\n");
    close(listenFd);
}

TEST_F(PollTest, TEST_HLC_POLL_TCP) {
    // server
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    int opt = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));  // 设置地址重用
    struct sockaddr_in localAddr;
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(HLC_SERVER_LISTEN_PORT);
    inet_pton(AF_INET, "127.0.0.1", &localAddr.sin_addr);
    socklen_t addrLen = (socklen_t)sizeof(struct sockaddr_in);
    int rc = bind(listenFd, (struct sockaddr*)&localAddr, sizeof(struct sockaddr_in));
    if(rc == -1) {
        printf("bind failed, errno=%d\n", errno);
        ASSERT_NE(rc, -1);
    }
    rc = listen(listenFd, 10);
    if(rc == -1) {
        printf("listen failed, errno=%d\n", errno);
        ASSERT_NE(rc, -1);
    }

    std::thread serverTh1(PollServer, listenFd, 0);   // 非阻塞模式
    std::thread clientTh1(PollClient, HLC_SERVER_LISTEN_PORT);
    clientTh1.join();
    serverTh1.join();
    usleep(1000);
    printf("======== sysepoll non-block mode end ========\n");

    std::thread serverTh2(PollServer, listenFd, 50);   // timeout模式
    std::thread clientTh2(PollClient, HLC_SERVER_LISTEN_PORT);
    clientTh2.join();
    serverTh2.join();
    usleep(1000);
    printf("======== sysepoll timeout mode end ========\n");

    std::thread serverTh3(PollServer, listenFd, -1);   // 阻塞模式
    std::thread clientTh3(PollClient, HLC_SERVER_LISTEN_PORT);
    clientTh3.join();
    serverTh3.join();
    usleep(1000);
    printf("======== sysepoll block mode end ========\n");
    close(listenFd);
}

void PollEventProcessStub(struct pollfd *fds, nfds_t nfds, int *rdCnt, const sigset_t *sigmask) {
    (void)fds;
    (void)nfds;
    (void)sigmask;
    *rdCnt = -1;
}
TEST_F(PollTest, TEST_Poll) {
    Stub stub;
    uint32_t muxerMaxUsleep = g_hlcConfig->muxerMaxUsleep;
    g_hlcConfig->muxerMaxUsleep = 8;
    // 保证fds中存在加速fd, 使Poll走加速路径从而触发PollEventProcess
    Socket socket;
    socket.type = SOCKET_TYPE_TCP;
    int fd = 2;
    struct pollfd fds[1];
    fds[0].fd = fd;
    fds[0].events = POLLIN;
    g_socketMgr.table[fd] = &socket;
    stub.set(PollEventProcess, PollEventProcessStub);
    int ret = Poll(fds, 1, nullptr, nullptr); // ptimeout为NULL, 阻塞模式
    EXPECT_EQ(ret, HLC_ERR);
    stub.reset(PollEventProcess);
    g_socketMgr.table[fd] = nullptr;
    g_hlcConfig->muxerMaxUsleep = muxerMaxUsleep;
}

RETURN_CODE ReturnError();
RETURN_CODE ReturnOk();
TEST_F(PollTest, TEST_PollEventProcess) {
    Stub stub;
    struct pollfd fds[1];
    fds[0].fd = -1;
    fds[0].events = POLLIN;
    int rdCnt = 0;
    PollEventProcess(fds, 1, &rdCnt, nullptr);

    int fd = 1;
    fds[0].fd = fd;
    stub.set(sys_poll, ReturnError);
    PollEventProcess(fds, 1, &rdCnt, nullptr);
    stub.reset(sys_poll);

    Socket socket;
    g_socketMgr.table[fd] = &socket;
    stub.set(PollInEventProcess, ReturnError);
    PollEventProcess(fds, 1, &rdCnt, nullptr);
    stub.reset(PollInEventProcess);
    g_socketMgr.table[fd] = nullptr;
}

TEST_F(PollTest, TEST_PollInEventProcess) {
    Stub stub;
    Socket socket;
    socket.type = SOCKET_TYPE_TCP;
    int ret = PollInEventProcess(&socket);
    EXPECT_EQ(ret, HLC_RETRY);
    socket.type = SOCKET_TYPE_UDP;
    stub.set(UdpSocketInEventReady, ReturnOk);
    ret = PollInEventProcess(&socket);
    EXPECT_EQ(ret, HLC_OK);
    stub.reset(UdpSocketInEventReady);
}

TEST_F(PollTest, TEST_TcpListenPollInProcess) {
    Socket socket;
    socket.status = SOCKET_STATUS_CLOSED;
    int ret = TcpListenPollInProcess(&socket);
    EXPECT_EQ(ret, HLC_ERR);
}

TEST_F(PollTest, TEST_TcpCommPollInProcess) {
    Socket socket;
    socket.status = SOCKET_STATUS_CLOSED;
    socket.closeType = UBR_CALL_BACK_CLOSE;
    int ret = TcpCommPollInProcess(&socket);
    EXPECT_EQ(ret, HLC_OK);
    socket.closeType = UBR_SEND_CLOSE;
    ret = TcpCommPollInProcess(&socket);
    EXPECT_EQ(ret, HLC_ERR);
}

RETURN_CODE ReturnOk();

// IsUbrTrxWriteable 的桩：返回 MPA_MUXER_NOT_READY，用于覆盖“不可写”分支
RETURN_CODE ReturnNotReady() {
    return MPA_MUXER_NOT_READY;
}

TEST_F(PollTest, TEST_TcpCommPollOutProcess_CallBackClose) {
    // 场景1：status=CLOSED 且 closeType=UBR_CALL_BACK_CLOSE，命中 L57 首个条件分支
    Socket s{};
    s.status = SOCKET_STATUS_CLOSED;
    s.closeType = UBR_CALL_BACK_CLOSE;
    EXPECT_EQ(TcpCommPollOutProcess(&s), HLC_OK);

    // 场景2：status=CLOSING 且 closeType=UBR_CALL_BACK_CLOSE，命中 L57 的 status>=CLOSING 边界
    s.status = SOCKET_STATUS_CLOSING;
    EXPECT_EQ(TcpCommPollOutProcess(&s), HLC_OK);

    // 场景3：status=CLOSED 但 closeType=UBR_SEND_CLOSE，L57 短路不成立，落到 L68 返回 HLC_ERR
    s.status = SOCKET_STATUS_CLOSED;
    s.closeType = UBR_SEND_CLOSE;
    EXPECT_EQ(TcpCommPollOutProcess(&s), HLC_ERR);
}

TEST_F(PollTest, TEST_TcpCommPollOutProcess_Connecting) {
    // 场景1：CONNECTING 且 bgErrno=EINPROGRESS，连接未结束，命中 L61 假分支后 L66 返回 NOT_READY
    Socket s{};
    s.status = SOCKET_STATUS_CONNECTING;
    s.closeType = UBR_NOT_CLOSE;
    s.bgErrno = EINPROGRESS;
    EXPECT_EQ(TcpCommPollOutProcess(&s), MPA_MUXER_NOT_READY);

    // 场景2：CONNECTING 且 bgErrno=ECONNREFUSED，连接已失败，命中 L61 真分支返回 HLC_OK
    s.bgErrno = ECONNREFUSED;
    EXPECT_EQ(TcpCommPollOutProcess(&s), HLC_OK);

    // 场景3：CONNECTING 且 bgErrno=0，同样命中 L61 真分支返回 HLC_OK
    s.bgErrno = 0;
    EXPECT_EQ(TcpCommPollOutProcess(&s), HLC_OK);
}

TEST_F(PollTest, TEST_TcpCommPollOutProcess_NotConnected) {
    // 场景：status=CREATED（非 CONNECTING/CONNECTED），命中 L68 返回 HLC_ERR
    Socket s{};
    s.status = SOCKET_STATUS_CREATED;
    s.closeType = UBR_NOT_CLOSE;
    EXPECT_EQ(TcpCommPollOutProcess(&s), HLC_ERR);
}

TEST_F(PollTest, TEST_TcpCommPollOutProcess_Connected) {
    // 场景：status=CONNECTED，命中 L72-73，按 IsUbrTrxWriteable 返回值分流
    Stub stub;
    TcpComSocket tcs{};
    tcs.sock.sock.status = SOCKET_STATUS_CONNECTED;
    tcs.sock.sock.closeType = UBR_NOT_CLOSE;

    // 分支0：trx 尚未发布（NULL）时不应报告可写
    tcs.trx = nullptr;
    EXPECT_EQ(TcpCommPollOutProcess(&tcs.sock.sock), MPA_MUXER_NOT_READY);

    // trx 已发布后按 IsUbrTrxWriteable 返回值分流
    tcs.trx = (UbrTrx *)&tcs;

    // 分支1：trx 可写返回 HLC_OK
    stub.set(IsUbrTrxWriteable, ReturnOk);
    EXPECT_EQ(TcpCommPollOutProcess(&tcs.sock.sock), HLC_OK);
    stub.reset(IsUbrTrxWriteable);

    // 分支2：trx 不可写返回 MPA_MUXER_NOT_READY
    stub.set(IsUbrTrxWriteable, ReturnNotReady);
    EXPECT_EQ(TcpCommPollOutProcess(&tcs.sock.sock), MPA_MUXER_NOT_READY);
    stub.reset(IsUbrTrxWriteable);

    // 分支3：trx 校验失败返回 HLC_ERR
    stub.set(IsUbrTrxWriteable, ReturnError);
    EXPECT_EQ(TcpCommPollOutProcess(&tcs.sock.sock), HLC_ERR);
    stub.reset(IsUbrTrxWriteable);
}

TEST_F(PollTest, TEST_UdpPollOutProcess) {
    // 场景1：status=CLOSING，命中 L78 前半条件返回 HLC_ERR
    Socket s{};
    s.status = SOCKET_STATUS_CLOSING;
    EXPECT_EQ(UdpPollOutProcess(&s), HLC_ERR);

    // 场景2：status=CLOSED，命中 L78 后半条件返回 HLC_ERR
    s.status = SOCKET_STATUS_CLOSED;
    EXPECT_EQ(UdpPollOutProcess(&s), HLC_ERR);

    // 场景3：status=CONNECTED，不命中 L78，落到 L82 返回 HLC_OK
    s.status = SOCKET_STATUS_CONNECTED;
    EXPECT_EQ(UdpPollOutProcess(&s), HLC_OK);

    // 场景4：status=CREATED，不命中 L78，落到 L82 返回 HLC_OK
    s.status = SOCKET_STATUS_CREATED;
    EXPECT_EQ(UdpPollOutProcess(&s), HLC_OK);
}

TEST_F(PollTest, TEST_PPoll) {
    Stub stub;
    struct pollfd fds[1];
    fds[0].fd = 2;
    fds[0].events = POLLIN;
    stub.set(Poll, ReturnOk);
    int ret = ppoll(nullptr, 1, nullptr, nullptr);
    EXPECT_EQ(ret, -1);
    struct timespec timeout = {.tv_sec = 0, .tv_nsec = 0};
    ret = ppoll(fds, 1, &timeout, nullptr);
    EXPECT_EQ(ret, 0);
    stub.reset(Poll);
}

/* 直接覆盖 poll 事件分发/出事件处理的类型与 revents 分支（UT 下 STATIC 展开为外部符号）。 */
extern "C" {
int PollOutEventProcess(Socket *socket);
int PollInEventProcess(Socket *socket);
int PollProcessOutEvent(Socket *socket, struct pollfd *pfd, int *rdCnt);
int PollProcessInEvent(Socket *socket, struct pollfd *pfd, int *rdCnt);
}

TEST_F(PollTest, POLL_OUT_EVENT_PROCESS_TYPES) {
    Socket socket;
    (void)memset(&socket, 0, sizeof(socket));

    socket.type = SOCKET_TYPE_UDP;
    socket.status = SOCKET_STATUS_CLOSED;
    EXPECT_EQ(PollOutEventProcess(&socket), HLC_ERR);

    socket.status = SOCKET_STATUS_CREATED;
    EXPECT_EQ(PollOutEventProcess(&socket), HLC_OK);

    socket.type = SOCKET_TYPE_TCP;
    EXPECT_EQ(PollOutEventProcess(&socket), HLC_RETRY);

    socket.type = (SOCKET_TYPE)0xFFFF;
    EXPECT_EQ(PollOutEventProcess(&socket), HLC_ERR);
}

TEST_F(PollTest, POLL_PROCESS_OUT_EVENT_BRANCHES) {
    Socket socket;
    (void)memset(&socket, 0, sizeof(socket));
    struct pollfd pfd;
    (void)memset(&pfd, 0, sizeof(pfd));
    int rdCnt = 0;

    pfd.events = POLLIN;
    EXPECT_EQ(PollProcessOutEvent(&socket, &pfd, &rdCnt), HLC_OK);
    EXPECT_EQ(rdCnt, 0);

    socket.type = SOCKET_TYPE_UDP;
    socket.status = SOCKET_STATUS_CREATED;
    pfd.events = POLLOUT;
    pfd.revents = 0;
    EXPECT_EQ(PollProcessOutEvent(&socket, &pfd, &rdCnt), HLC_OK);
    EXPECT_EQ(rdCnt, 1);
    EXPECT_NE(pfd.revents & POLLOUT, 0);

    socket.type = SOCKET_TYPE_TCP;
    pfd.events = POLLOUT;
    pfd.revents = POLLOUT;
    EXPECT_EQ(PollProcessOutEvent(&socket, &pfd, &rdCnt), HLC_OK);
    EXPECT_EQ(pfd.revents & POLLOUT, 0);

    socket.type = (SOCKET_TYPE)0xFFFF;
    pfd.events = POLLOUT;
    EXPECT_EQ(PollProcessOutEvent(&socket, &pfd, &rdCnt), HLC_ERR);
}

TEST_F(PollTest, POLL_IN_EVENT_PROCESS_TYPES) {
    Socket socket;
    (void)memset(&socket, 0, sizeof(socket));
    struct pollfd pfd;
    (void)memset(&pfd, 0, sizeof(pfd));
    int rdCnt = 0;

    pfd.events = POLLOUT;
    EXPECT_EQ(PollProcessInEvent(&socket, &pfd, &rdCnt), HLC_OK);
    EXPECT_EQ(rdCnt, 0);

    socket.type = (SOCKET_TYPE)0xFFFF;
    pfd.events = POLLIN;
    EXPECT_EQ(PollProcessInEvent(&socket, &pfd, &rdCnt), HLC_ERR);

    socket.type = SOCKET_TYPE_TCP;
    EXPECT_EQ(PollInEventProcess(&socket), HLC_RETRY);
}
