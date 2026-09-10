/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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

void PollEventProcessStub(struct pollfd *fds, nfds_t nfds, int *rdCnt) {
    *rdCnt = -1;
}
TEST_F(PollTest, TEST_Poll) {
    Stub stub;
    uint32_t muxerMaxUsleep = g_hlcConfig->muxerMaxUsleep;
    g_hlcConfig->muxerMaxUsleep = 8;
    struct pollfd fds[1];
    fds[0].fd = 2;
    fds[0].events = POLLIN;
    stub.set(PollEventProcess, PollEventProcessStub);
    int ret = Poll(fds, 1, -1, MSEC_TO_NSEC, nullptr);
    EXPECT_EQ(ret, HLC_ERR);
    stub.reset(PollEventProcess);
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
