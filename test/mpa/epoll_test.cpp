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

#include <sys/epoll.h>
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
#include "latency_mgr.h"
#include "tcp_socket_def.h"
#include "mpa_epoll_util.h"

extern char g_listenName[SHM_MAX_NAME_BUFF_LEN];
extern char g_clientName[SHM_MAX_NAME_BUFF_LEN];
extern char g_serverName[SHM_MAX_NAME_BUFF_LEN];

class EpollTest : public ::testing::Test{
    void TearDown() override { WaitUbrAsyncClear(); }
public:
    EpollTest() {}
 
    virtual ~EpollTest() {}

    static void SetUpTestCase()
    {
        HlcInit();
        WaitUbrAsyncClear();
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
#define SERVER_LISTEN_PORT 34256
#define SYS_IO_NUM 3

namespace {
class ScopedEpollTestTableEntry {
public:
    explicit ScopedEpollTestTableEntry(int fd) : fd_(fd)
    {
        pthread_mutex_lock(&g_socketMgr.lock);
        saved_ = g_socketMgr.table[fd_];
        pthread_mutex_unlock(&g_socketMgr.lock);
    }

    ~ScopedEpollTestTableEntry()
    {
        pthread_mutex_lock(&g_socketMgr.lock);
        g_socketMgr.table[fd_] = saved_;
        pthread_mutex_unlock(&g_socketMgr.lock);
    }

    ScopedEpollTestTableEntry(const ScopedEpollTestTableEntry &) = delete;
    ScopedEpollTestTableEntry &operator=(const ScopedEpollTestTableEntry &) = delete;

private:
    int fd_;
    Socket *saved_ = nullptr;
};
} // namespace

void SysServer(int listenFd, int epTimeout)
{
    int epfd = epoll_create(1);
    ASSERT_NE(epfd, -1);
    struct sockaddr_in remoteAddr{};
    socklen_t addrLen = (socklen_t)sizeof(struct sockaddr_in);
    struct epoll_event event{};
    event.events = EPOLLIN;
    event.data.fd = listenFd;
    ASSERT_NE(epoll_ctl(epfd, EPOLL_CTL_ADD, listenFd, &event), -1);
    struct epoll_event events[1024];
    int ioNum = 0;
    while (1) {
        int rdCnt = epoll_wait(epfd, events, 1024, epTimeout);
        ASSERT_NE(rdCnt, -1);
        for (uint32_t i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            if (fd == listenFd) {
                printf("[Server] start accept. listenFd=%d\n", listenFd);
                int cfd = accept(listenFd, (struct sockaddr*)&remoteAddr, &addrLen);
                ASSERT_NE(cfd, -1);
                printf("[Server] accept succ. cfd: %d\n", cfd);

                // 将通信的fd添加到epoll实例中
                int flags = fcntl(cfd, F_GETFL);
                flags |= O_NONBLOCK;
                fcntl(cfd, F_SETFL, flags);
                event.events = EPOLLIN | EPOLLET; // 边缘触发模式
                event.data.fd = cfd;
                if (epoll_ctl(epfd, EPOLL_CTL_ADD, cfd, &event) == -1) {
                    printf("[Server] epoll_ctl add client failed. errno=%d\n", errno);
                    close(cfd);
                    ASSERT_EQ(0, -1);
                }
            } else {
                char recvBuf[BUFFER_SIZE] = {0};
                int recvLen = recv(fd, recvBuf, BUFFER_SIZE, 0);
                // 数据校验
                for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
                    if (recvBuf[i] != i) {
                        printf("[Server] Data check failed. recvBuf[%d]=%d, realvalue=%d\n", i, recvBuf[i], i);
                        close(fd);
                        ASSERT_EQ(0, -1);
                    }
                }
                printf("[Server] Data check success.\n");
                ++ioNum;
                if (ioNum >= SYS_IO_NUM) {
                    printf("[Server] recv total end.\n");
                    return;
                }
            }
        }
    }
}

void SysClient()
{
    int cfd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(cfd, -1);
    struct sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(SERVER_LISTEN_PORT);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    ASSERT_NE(connect(cfd, (struct sockaddr*)&serverAddr, sizeof(struct sockaddr_in)), -1);
    char sendBuf[BUFFER_SIZE] = {0};
    for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
        sendBuf[i] = i;
    }
    for (uint32_t i = 0; i < SYS_IO_NUM; ++i) {
        int sendLen = send(cfd, sendBuf, BUFFER_SIZE, 0);
        printf("[Client] send end. sendLen=%d, errno=%d\n", sendLen, errno);
        ASSERT_EQ(sendLen, BUFFER_SIZE);
        usleep(100);
    }
}


TEST_F(EpollTest, TEST_SYS_EPOLL_TCP) {
    // server
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    int opt = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));  // 设置地址重用
    struct sockaddr_in localAddr{};
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(SERVER_LISTEN_PORT);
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

    std::thread serverTh1(SysServer, listenFd, 0);   // 非阻塞模式
    std::thread clientTh1(SysClient);
    clientTh1.join();
    serverTh1.join();
    usleep(1000);
    printf("======== sysepoll non-block mode end ========\n");

    std::thread serverTh2(SysServer, listenFd, 50);   // timeout模式
    std::thread clientTh2(SysClient);
    clientTh2.join();
    serverTh2.join();
    usleep(1000);
    printf("======== sysepoll timeout mode end ========\n");

    std::thread serverTh3(SysServer, listenFd, -1);   // 阻塞模式
    std::thread clientTh3(SysClient);
    clientTh3.join();
    serverTh3.join();
    usleep(1000);
    printf("======== sysepoll block mode end ========\n");
    close(listenFd);
}

TEST_F(EpollTest, TEST_EPOLL_PARAMS_CHECK) {
    ASSERT_EQ(epoll_create(-1), -1);
    ASSERT_EQ(epoll_ctl(-1, EPOLL_CTL_ADD, -1, nullptr), -1);
    ASSERT_EQ(epoll_ctl(0, EPOLL_CTL_ADD, -1, nullptr), -1);
    ASSERT_EQ(epoll_ctl(0, EPOLL_CTL_ADD, 0, nullptr), -1);
    ASSERT_EQ(epoll_wait(-1, nullptr, 0, -2), -1);
    ASSERT_EQ(epoll_wait(0, nullptr, 0, -2), -1);
    struct epoll_event events{};
    ASSERT_EQ(epoll_wait(0, &events, 0, -2), -1);
    ASSERT_EQ(epoll_wait(0, &events, 1, -2), -1);
}

void* ReturnNullptr() {
    return nullptr;
}

RETURN_CODE ReturnError() {
    return HLC_ERR;
}

RETURN_CODE ReturnOk() {
    return HLC_OK;
}

TEST_F(EpollTest, TEST_EPOLL_CREATE_FAILED) {
    Stub stub;
    stub.set(malloc, ReturnNullptr);
    ASSERT_EQ(epoll_create(1), -1);
    stub.reset(malloc);

    stub.set(EpollListInit, ReturnNullptr);
    ASSERT_EQ(epoll_create(1), -1);
    stub.reset(EpollListInit);
}

TEST_F(EpollTest, TEST_EPOLL_CTL) {
    int epfd = epoll_create(1);
    ASSERT_NE(epfd, -1);
    g_socketMgr.table[epfd]->type = SOCKET_TYPE_TCP_LISTEN;
    int testFd = 1000;
    ScopedEpollTestTableEntry targetEntry(testFd);
    TcpComSocket *commSock = (TcpComSocket *)calloc(1, sizeof(TcpComSocket));
    ASSERT_NE(commSock, nullptr);
    commSock->sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    commSock->sock.sock.fd = testFd;
    commSock->sock.sock.refCount = 1;
    ATOMIC_INIT(commSock->sock.sock.epInUse, 0);
    ATOMIC_INIT(commSock->closingCnt, 0);
    ASSERT_EQ(pthread_mutex_init(&commSock->sock.sock.lock, nullptr), 0);
    g_socketMgr.table[testFd] = (Socket *)commSock;
    struct epoll_event event{};
    event.events = EPOLLIN;
    event.data.fd = testFd;
    ASSERT_EQ(epoll_ctl(epfd, EPOLL_CTL_ADD, testFd, &event), -1);
    g_socketMgr.table[epfd]->type = SOCKET_TYPE_EPOLL;
    ASSERT_EQ(epoll_ctl(epfd, EPOLL_CTL_ADD, testFd, &event), 0);
    ASSERT_EQ(epoll_ctl(epfd, EPOLL_CTL_MOD, testFd, &event), 0);
    ASSERT_EQ(epoll_ctl(epfd, EPOLL_CTL_DEL, testFd, &event), 0);

    Stub stub;
    stub.set(EpollListInsert, ReturnError);
    ASSERT_EQ(epoll_ctl(epfd, EPOLL_CTL_ADD, testFd, &event), -1);
    stub.reset(EpollListInsert);

    stub.set(EpollListReplace, ReturnError);
    ASSERT_EQ(epoll_ctl(epfd, EPOLL_CTL_MOD, testFd, &event), -1);
    stub.reset(EpollListReplace);
    ASSERT_EQ(epoll_ctl(epfd, -1, testFd, &event), -1);

    stub.set(IsExistInEpollList, ReturnOk);
    ASSERT_EQ(epoll_ctl(epfd, EPOLL_CTL_ADD, testFd, &event), -1);
    stub.reset(IsExistInEpollList);
    g_socketMgr.table[testFd] = nullptr;
    pthread_mutex_destroy(&commSock->sock.sock.lock);
    free(commSock);
    EXPECT_EQ(close(epfd), HLC_OK);
}

/**************** hlc epoll test ****************/
void HlcServer(int listenFd, int epTimeout, uint8_t isEtMode, uint8_t needRecv, uint8_t times)
{
    int epfd = epoll_create(1);
    ASSERT_NE(epfd, -1);
    printf("Hlc epoll test, epfd: %d\n", epfd);
    struct epoll_event event{};
    if (isEtMode) {
        event.events = EPOLLIN | EPOLLET;
    } else {
        event.events = EPOLLIN;
    }
    event.data.fd = listenFd;
    ASSERT_NE(epoll_ctl(epfd, EPOLL_CTL_ADD, listenFd, &event), -1);
    struct epoll_event events[1024];
    int ioNum = 0;
    while (1) {
        int rdCnt = epoll_wait(epfd, events, 1024, epTimeout);
        ASSERT_NE(rdCnt, -1);
        for (uint32_t i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            if (fd == listenFd) {
                printf("[Server] start accept. listenFd=%d\n", listenFd);
                Socket *sock = g_socketMgr.table[listenFd];
                if (sock->type != SOCKET_TYPE_TCP_LISTEN) {
                    printf("[Server] get socket is not SOCKET_TYPE_TCP_LISTEN.\n");
                    return;
                }
                TcpListenSocket *lisSock = (TcpListenSocket *)sock;
                TcpComSocket *commSock = (TcpComSocket *)calloc(1, sizeof(TcpComSocket));
                ASSERT_NE(commSock, nullptr);
                commSock->sock.sock.refCount = 1;
                ATOMIC_INIT(commSock->sock.sock.epInUse, 0);
                ATOMIC_INIT(commSock->closingCnt, 0);
                ASSERT_EQ(pthread_mutex_init(&commSock->sock.sock.lock, nullptr), 0);
                commSock->sock.sock.type = SOCKET_TYPE_TCP_SERVER;
                int cfd = socket(AF_INET, SOCK_STREAM, 0);
                ASSERT_NE(cfd, -1);
                commSock->sock.sock.fd = cfd;
                RETURN_CODE rc = UbrListenerAccept(lisSock->listener, commSock->sock.sock.fd, &commSock->trx, TCP_TRX);
                if (rc != HLC_OK) {
                    printf("Ubr accept failed, rc=%d\n", rc);
                    ASSERT_NE(rc, HLC_OK);
                    return;
                }
                commSock->sock.sock.status = SOCKET_STATUS_CONNECTED;
                g_socketMgr.table[cfd] = (Socket *)commSock;
                // 将通信的fd添加到epoll实例中
                int flags = fcntl(commSock->sock.sock.fd, F_GETFL);
                flags |= O_NONBLOCK;
                fcntl(commSock->sock.sock.fd, F_SETFL, flags);
                if (isEtMode) {
                    event.events = EPOLLIN | EPOLLET;
                } else {
                    event.events = EPOLLIN;
                }
                event.data.fd = commSock->sock.sock.fd;
                if (epoll_ctl(epfd, EPOLL_CTL_ADD, commSock->sock.sock.fd, &event) == -1) {
                    printf("[Server] epoll_ctl add client failed. errno=%d\n", errno);
                    ASSERT_EQ(0, -1);
                }
            } else {
                Socket *sock = g_socketMgr.table[fd];
                if (sock->type != SOCKET_TYPE_TCP_SERVER) {
                    printf("[Server] get socket is not SOCKET_TYPE_TCP_SERVER.\n");
                    return;
                }
                TcpComSocket *commSock = (TcpComSocket *)sock;
                if (needRecv) {
                    if (isEtMode) {
                        // ET语义: 一次边沿事件须把接收队列收干. IsUbrTrxReadable 的 ET 分支会一次性
                        // 推进 epEofPos 掠过当前所有可见消息(仅上报一次), 若像 LT 一样一事件只收
                        // 一条, 多条消息挤在同一批到达时后续消息永远等不到新边沿, ioNum 凑不满
                        // times 导致忙等卡死. 故事件内循环 recv 到收满为止(暂无数据时小睡重试).
                        uint32_t got = 0;
                        while (got < times) {
                            char recvBuf[BUFFER_SIZE] = {0};
                            int recvLen = UbrTrxRecv(commSock->trx, recvBuf, BUFFER_SIZE);
                            if (recvLen <= 0) {
                                usleep(100);
                                continue;
                            }
                            // 数据校验
                            for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
                                if (recvBuf[i] != i) {
                                    printf("[Server] Data check failed. recvBuf[%d]=%d, realvalue=%d\n", i, recvBuf[i], i);
                                    ASSERT_EQ(recvBuf[i], i);
                                }
                            }
                            printf("[Server] Data check success.\n");
                            ++got;
                        }
                        printf("[Server] recv total end (et drain).\n");
                        UbrTrxClose(commSock->trx);
                        return;
                    }
                    char recvBuf[BUFFER_SIZE] = {0};
                    int recvLen = UbrTrxRecv(commSock->trx, recvBuf, BUFFER_SIZE);
                    // 数据校验
                    for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
                        if (recvBuf[i] != i) {
                            printf("[Server] Data check failed. recvBuf[%d]=%d, realvalue=%d\n", i, recvBuf[i], i);
                            ASSERT_EQ(recvBuf[i], i);
                        }
                    }
                    printf("[Server] Data check success.\n");
                    ++ioNum;
                    if (ioNum >= times) {
                        printf("[Server] recv total end.\n");
                        EXPECT_EQ(close(epfd), HLC_OK);
                        EXPECT_EQ(close(fd), HLC_OK);
                        return;
                    }
                } else {
                    if (isEtMode) {
                        ++ioNum;
                        printf("IsEtMode=%d, ioNum=%d\n", isEtMode, ioNum);
                        if (ioNum >= times) {
                            // 数据校验
                            for (uint32_t i = 0; i <times; ++i) {
                                char recvBuf[BUFFER_SIZE] = {0};
                                int recvLen = UbrTrxRecv(commSock->trx, recvBuf, BUFFER_SIZE);
                                for (uint32_t j = 0; j < BUFFER_SIZE - 1; ++j) {
                                    if (recvBuf[j] != j) {
                                        printf("[Server] Data check failed. recvBuf[%d]=%d, realvalue=%d\n", j, recvBuf[j], j);
                                        ASSERT_EQ(recvBuf[j], j);
                                    }
                                }
                            }
                            printf("[Server] Data check success.\n");
                            char recvBuf[BUFFER_SIZE] = {0};
                            int recvLen = UbrTrxRecv(commSock->trx, recvBuf, sizeof(recvBuf));
                            ASSERT_EQ(recvLen, -2);
                            EXPECT_EQ(close(epfd), HLC_OK);
                            EXPECT_EQ(close(fd), HLC_OK);
                            return;
                        }
                    } else {
                        ++ioNum;
                        printf("IsEtMode=%d, ioNum=%d\n", isEtMode, ioNum);
                        if (ioNum >= times) {
                            EXPECT_EQ(close(epfd), HLC_OK);
                            EXPECT_EQ(close(fd), HLC_OK);
                            return;
                        }
                    }
                }
            }
        }
    }
}

void HlcClient(uint32_t times)
{
    int cfd = socket(AF_INET, SOCK_STREAM, 0);
    UbrTrx *trx = nullptr;
    RETURN_CODE rc = UbrTrxConnect(g_listenName, g_clientName, cfd, &trx, UBR_TRX, 0);
    if (rc != HLC_OK) {
        printf("Ubr connect failed, rc=%d\n", rc);
        ASSERT_NE(rc, HLC_OK);
        return;
    }
    char sendBuf[BUFFER_SIZE] = {0};
    for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
        sendBuf[i] = i;
    }
    for (uint32_t i = 0; i < times; ++i) {
        int sendLen = UbrTrxSend(trx, sendBuf, BUFFER_SIZE);
        printf("[Client] send end. sendLen=%d\n", sendLen);
        ASSERT_EQ(sendLen, BUFFER_SIZE);
        usleep(1);
    }
}

TEST_F(EpollTest, TEST_HLC_EPOLL_TCP) {
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    UbrListener *listener = UbrListenerCreate(g_listenName, listenFd);
    ASSERT_NE(listener, nullptr);
    TcpListenSocket *lisSock = (TcpListenSocket *)calloc(1, sizeof(TcpListenSocket));
    ASSERT_NE(lisSock, nullptr);
    lisSock->sock.sock.refCount = 1;
    ATOMIC_INIT(lisSock->sock.sock.epInUse, 0);
    ASSERT_EQ(pthread_mutex_init(&lisSock->sock.sock.lock, nullptr), 0);
    lisSock->listener = listener;
    lisSock->sock.sock.type = SOCKET_TYPE_TCP_LISTEN;
    lisSock->sock.sock.status = SOCKET_STATUS_LISTENED;
    lisSock->sock.sock.fd = listenFd;
    g_socketMgr.table[listenFd] = &lisSock->sock.sock;

    std::thread serverTh1(HlcServer, listenFd, 0, 0, 1, SYS_IO_NUM);   // 非阻塞模式
    std::thread clientTh1(HlcClient, SYS_IO_NUM);
    clientTh1.join();
    serverTh1.join();
    usleep(1000);
    WaitUbrAsyncClear();
    printf("======== hlcepoll non-block mode end ========\n");

    std::thread serverTh2(HlcServer, listenFd, 50, 0, 1, SYS_IO_NUM);   // timeout模式
    std::thread clientTh2(HlcClient, SYS_IO_NUM);
    clientTh2.join();
    serverTh2.join();
    usleep(1000);
    WaitUbrAsyncClear();
    printf("======== hlcepoll timeout mode end ========\n");

    std::thread serverTh3(HlcServer, listenFd, -1, 0, 1, SYS_IO_NUM);   // 阻塞模式
    std::thread clientTh3(HlcClient, SYS_IO_NUM);
    clientTh3.join();
    serverTh3.join();
    WaitUbrAsyncClear();
    printf("======== hlcepoll block mode end ========\n");
    EXPECT_EQ(close(listenFd), HLC_OK);
}

void HlcEpollSpin(int listenFd, int epfd, int epTimeout)
{
    struct epoll_event event{};
    event.events = EPOLLIN;
    event.data.fd = listenFd;
    int ret = epoll_ctl(epfd, EPOLL_CTL_ADD, listenFd, &event);
    if (ret == -1) {
        printf("Epoll ctl stop. errno=%d\n", errno);
        return;
    }
    struct epoll_event events[1024];
    while (1) {
        int rdCnt = epoll_wait(epfd, events, 1024, epTimeout);
        if (rdCnt == -1) {
            printf("Epoll wait stop. errno=%d\n", errno);
            break;
        }
    }
}

TEST_F(EpollTest, TEST_HLC_EPOLL_CLOSE) {
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    UbrListener *listener = UbrListenerCreate(g_listenName, listenFd);
    ASSERT_NE(listener, nullptr);
    TcpListenSocket *lisSock = (TcpListenSocket *)calloc(1, sizeof(TcpListenSocket));
    ASSERT_NE(lisSock, nullptr);
    lisSock->sock.sock.refCount = 1;
    ATOMIC_INIT(lisSock->sock.sock.epInUse, 0);
    ASSERT_EQ(pthread_mutex_init(&lisSock->sock.sock.lock, nullptr), 0);
    lisSock->listener = listener;
    lisSock->sock.sock.type = SOCKET_TYPE_TCP_LISTEN;
    lisSock->sock.sock.status = SOCKET_STATUS_LISTENED;
    lisSock->sock.sock.fd = listenFd;
    g_socketMgr.table[listenFd] = &lisSock->sock.sock;

    int epfd = epoll_create(1);
    ASSERT_NE(epfd, -1);
    printf("Hlc epoll test, epfd: %d\n", epfd);

    std::thread serverTh1(HlcEpollSpin, listenFd, epfd, 0);   // 非阻塞模式

    int ret = close(epfd);  // 在epoll运行过程中close epfd保证内存安全
    printf("close epfd ret=%d\n", ret);
    ASSERT_EQ(ret, HLC_OK);

    serverTh1.join();
    EXPECT_EQ(close(listenFd), HLC_OK);
}

TEST_F(EpollTest, TEST_HLC_EPOLL_ET) {
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    UbrListener *listener = UbrListenerCreate(g_listenName, listenFd);
    ASSERT_NE(listener, nullptr);
    TcpListenSocket *lisSock = (TcpListenSocket *)calloc(1, sizeof(TcpListenSocket));
    ASSERT_NE(lisSock, nullptr);
    lisSock->sock.sock.refCount = 1;
    ATOMIC_INIT(lisSock->sock.sock.epInUse, 0);
    ASSERT_EQ(pthread_mutex_init(&lisSock->sock.sock.lock, nullptr), 0);
    lisSock->listener = listener;
    lisSock->sock.sock.type = SOCKET_TYPE_TCP_LISTEN;
    lisSock->sock.sock.status = SOCKET_STATUS_LISTENED;
    lisSock->sock.sock.fd = listenFd;
    g_socketMgr.table[listenFd] = &lisSock->sock.sock;

    std::thread serverTh1(HlcServer, listenFd, 0, 1, 1, SYS_IO_NUM);   // 非阻塞模式
    std::thread clientTh1(HlcClient, SYS_IO_NUM);
    clientTh1.join();
    serverTh1.join();
    WaitUbrAsyncClear();
    printf("======== hlcepoll et mode end ========\n");
    EXPECT_EQ(close(listenFd), HLC_OK);
}

TEST_F(EpollTest, TEST_HLC_EPOLL_MODE) {
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    UbrListener *listener = UbrListenerCreate(g_listenName, listenFd);
    ASSERT_NE(listener, nullptr);
    TcpListenSocket *lisSock = (TcpListenSocket *)calloc(1, sizeof(TcpListenSocket));
    ASSERT_NE(lisSock, nullptr);
    lisSock->sock.sock.refCount = 1;
    ATOMIC_INIT(lisSock->sock.sock.epInUse, 0);
    ASSERT_EQ(pthread_mutex_init(&lisSock->sock.sock.lock, nullptr), 0);
    lisSock->listener = listener;
    lisSock->sock.sock.type = SOCKET_TYPE_TCP_LISTEN;
    lisSock->sock.sock.status = SOCKET_STATUS_LISTENED;
    lisSock->sock.sock.fd = listenFd;
    g_socketMgr.table[listenFd] = &lisSock->sock.sock;

    std::thread serverTh1(HlcServer, listenFd, 0, 0, 0, 10);
    std::thread clientTh1(HlcClient, 1);
    clientTh1.join();
    serverTh1.join();
    usleep(1000);
    WaitUbrAsyncClear();
    printf("======== hlcepoll lt mode end ========\n");

    std::thread serverTh2(HlcServer, listenFd, 0, 1, 0, 3);
    std::thread clientTh2(HlcClient, 3);
    clientTh2.join();
    serverTh2.join();
    usleep(1000);
    WaitUbrAsyncClear();
    printf("======== hlcepoll et mode end ========\n");
    EXPECT_EQ(close(listenFd), HLC_OK);
}

void ReturnVoid() {return;}

TEST_F(EpollTest, TEST_HLC_EPOLL_COVER) {
    EventPoll eventPoll = {};
    EpItem epItem = {};
    TcpListenSocket listenSocket{};
    Socket &socket = listenSocket.sock.sock;
    TcpComSocket tcpComSock{};
    Socket &commSocket = tcpComSock.sock.sock;
    Stub stub;
    // 使用EpollListInit构造合法列表：AddEventIntoRdList/EpollEventProcess会对rdllist持spinLock，
    // 栈上手工EpList的spinLock未初始化或NULL rdllist会导致死锁/段错误，故统一使用已初始化列表
    EpList *epList = EpollListInit();
    ASSERT_NE(epList, nullptr);
    eventPoll.waitList = epList;
    eventPoll.rdllist = epList;

    socket.type = SOCKET_TYPE_EPOLL;
    ASSERT_EQ(EpInEventProcess(&eventPoll, epItem, &socket), HLC_ERR);

    socket.type = SOCKET_TYPE_TCP_LISTEN;
    ASSERT_EQ(EpInEventProcess(&eventPoll, epItem, &socket), HLC_ERR);

    socket.type = SOCKET_TYPE_TCP_LISTEN;
    socket.status = SOCKET_STATUS_LISTENED;
    stub.set(IsUbrListenerNeedProcess, ReturnOk);
    stub.set(IsExistInEpollList, ReturnOk);
    stub.set(EpollListModify, ReturnVoid);
    ASSERT_EQ(EpInEventProcess(&eventPoll, epItem, &socket), HLC_OK);
    stub.reset(EpollListModify);
    stub.reset(IsExistInEpollList);
    stub.reset(IsUbrListenerNeedProcess);

    stub.set(IsUbrListenerNeedProcess, ReturnOk);
    stub.set(IsExistInEpollList, ReturnError);
    stub.set(EpollListInsert, ReturnError);
    ASSERT_EQ(EpInEventProcess(&eventPoll, epItem, &socket), HLC_ERR);
    stub.reset(EpollListInsert);
    stub.reset(IsExistInEpollList);
    stub.reset(IsUbrListenerNeedProcess);

    commSocket.type = SOCKET_TYPE_TCP_SERVER;
    commSocket.status = SOCKET_STATUS_LISTENED;
    ASSERT_EQ(EpInEventProcess(&eventPoll, epItem, &commSocket), HLC_ERR);

    commSocket.type = SOCKET_TYPE_TCP_SERVER;
    commSocket.status = SOCKET_STATUS_CONNECTED;
    stub.set(IsUbrTrxReadable, ReturnOk);
    stub.set(IsExistInEpollList, ReturnOk);
    stub.set(EpollListModify, ReturnVoid);
    ASSERT_EQ(EpInEventProcess(&eventPoll, epItem, &commSocket), HLC_OK);
    stub.reset(EpollListModify);
    stub.reset(IsExistInEpollList);
    stub.reset(IsUbrTrxReadable);

    stub.set(IsUbrTrxReadable, ReturnOk);
    stub.set(IsExistInEpollList, ReturnError);
    stub.set(EpollListInsert, ReturnError);
    ASSERT_EQ(EpInEventProcess(&eventPoll, epItem, &commSocket), HLC_ERR);
    stub.reset(EpollListInsert);
    stub.reset(IsExistInEpollList);
    stub.reset(IsUbrTrxReadable);

    struct epoll_event events[2];
    int rdCnt = 0;
    EpollEventProcess(&eventPoll, events, 2, &rdCnt, NULL);
    EpollListDestroy(epList);
}

TEST_F(EpollTest, TEST_HLC_EPOLL_LIST_FAILED) {
    Stub stub;
    stub.set(malloc, ReturnNullptr);
    EpollListInit();
    stub.reset(malloc);

    stub.set(pthread_spin_init, ReturnError);
    EpollListInit();
    stub.reset(pthread_spin_init);

    EpList *epList = EpollListInit();
    EpItem epItem1 = {.fd = 1, .event = {0}};

    EpollListInsert(nullptr, epItem1);
    stub.set(malloc, ReturnNullptr);
    EpollListInsert(epList, epItem1);
    stub.reset(malloc);

    EpItem epItem2 = {.fd = 2, .event = {0}};
    EpollListInsert(epList, epItem1);
    EpollListInsert(epList, epItem2);

    EpollListRemove(nullptr, 1);
    EpollListRemove(epList, 2);
    EpollListRemove(epList, 3);

    EpollListInsert(epList, epItem2);
    EpollListInsert(epList, epItem1);
    EpollListReplace(nullptr, epItem1);
    EpollListReplace(epList, epItem1);
    EpItem epItem3 = {.fd = 3, .event = {0}};
    EpollListReplace(epList, epItem3);

    EpollListModify(nullptr, 1, 2);
    EpollListInsert(epList, epItem3);
    EpollListModify(epList, 2, 2);

    IsExistInEpollList(nullptr, 1, nullptr);
    IsExistInEpollList(epList, 2, nullptr);

    EpollListInsert(epList, epItem1);
    EpollListInsert(epList, epItem2);
    EpollListDestroy(epList);
}

void HlcServerUdp(int serverFd, int epTimeout, uint8_t isEtMode, uint8_t times)
{
    struct epoll_event ev{};
    if (isEtMode) {
        ev.events = EPOLLIN | EPOLLET;
    } else {
        ev.events = EPOLLIN;
    }
    ev.data.fd = serverFd;
    int epfd = epoll_create(1);
    ASSERT_NE(epfd, -1);
    int rc = epoll_ctl(epfd, EPOLL_CTL_ADD, serverFd, &ev);
    if (rc < 0) {
        printf("[Server] epoll ctl add failed, errno=%d\n", errno);
        ASSERT_NE(rc, -1);
        close(epfd);
        return;
    }
    struct sockaddr_in clientAddr{};
    socklen_t addrLen = (socklen_t)sizeof(struct sockaddr_in);
    struct epoll_event events[1024];
    int ioNum = 0;
    while (1) {
        int rdCnt = epoll_wait(epfd, events, 1024, epTimeout);
        ASSERT_NE(rdCnt, -1);
        for (uint32_t i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            if (fd == serverFd) {
                char recvBuf[BUFFER_SIZE] = {0};
                int recvLen = recvfrom(fd, recvBuf, BUFFER_SIZE, 0, (struct sockaddr*)&clientAddr, &addrLen);
                printf("[Server] recvLen=%d\n", recvLen);
                if (recvLen < 0) {
                    printf("[Server] recvfrom failed. errno=%d\n", errno);
                    close(epfd);
                    return;
                }
                // 数据校验
                for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
                    if (recvBuf[i] != i) {
                        printf("[Server] Data check failed. recvBuf[%d]=%d, realvalue=%d\n", i, recvBuf[i], i);
                        ASSERT_EQ(recvBuf[i], i);
                    }
                }
                printf("[Server] Data check success.\n");
                ++ioNum;
                if (ioNum >= times) {
                    printf("[Server] recv total end.\n");
                    close(epfd);
                    return;
                }
            }
        }
    }
}

void HlcClientUdp(int cfd, uint32_t times, uint16_t serverPort)
{
    struct sockaddr_in serverAddr{};
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(serverPort);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    char sendBuf[BUFFER_SIZE] = {0};
    for (uint32_t i = 0; i < BUFFER_SIZE; ++i) {
        sendBuf[i] = i;
    }
    for (uint32_t i = 0; i < times; ++i) {
        int sendLen = sendto(cfd, sendBuf, BUFFER_SIZE, 0, (struct sockaddr*)&serverAddr, sizeof(serverAddr));
        printf("[Client] sendto end. sendLen=%d, errno=%d\n", sendLen, errno);
        if (sendLen < 0) {
            printf("[Client] sendto failed. errno=%d\n", errno);
            ASSERT_GE(sendLen, 0);
            return;
        }
        usleep(1);
    }
}

TEST_F(EpollTest, TEST_SYS_EPOLL_UDP) {
    uint16_t clientPort = 22532;
    uint16_t serverPort = 32356;

    int cfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (cfd < 0) {
        printf("[Client] create socket failed. errno=%d\n", errno);
        ASSERT_NE(cfd, -1);
        return;
    }
    struct sockaddr_in clientAddr{};
    clientAddr.sin_family = AF_INET;
    clientAddr.sin_port = htons(clientPort);
    inet_pton(AF_INET, "127.0.0.1", &clientAddr.sin_addr.s_addr);
    int rc = bind(cfd, (struct sockaddr*)&clientAddr, sizeof(clientAddr));
    if (rc == -1) {
        printf("[Client] bind failed. errno=%d\n", errno);
        return;
    }

    int serverFd = socket(AF_INET, SOCK_DGRAM, 0);
    if (serverFd < 0) {
        printf("[Server] create socket failed. errno=%d\n", errno);
        ASSERT_NE(serverFd, -1);
        return;
    }
    struct sockaddr_in serverAddr{};
    int flags = fcntl(serverFd, F_GETFL);
    fcntl(serverFd, F_SETFL, flags | O_NONBLOCK);    // 设置非阻塞模式
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(serverPort);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    rc = bind(serverFd, (struct sockaddr*)&serverAddr, sizeof(serverAddr));
    if (rc == -1) {
        printf("[Server] bind failed. errno=%d\n", errno);
        return;
    }
    std::thread serverTh1(HlcServerUdp, serverFd, 0, 0, SYS_IO_NUM);   // 非阻塞模式
    std::thread clientTh1(HlcClientUdp, cfd, SYS_IO_NUM, serverPort);
    clientTh1.join();
    serverTh1.join();
    usleep(1000);
    WaitUbrAsyncClear();
    printf("======== hlcepoll non-block mode end ========\n");

    std::thread serverTh2(HlcServerUdp, serverFd, 50, 0, SYS_IO_NUM);   // timeout模式
    std::thread clientTh2(HlcClientUdp, cfd, SYS_IO_NUM, serverPort);
    clientTh2.join();
    serverTh2.join();
    usleep(1000);
    WaitUbrAsyncClear();
    printf("======== hlcepoll timeout mode end ========\n");

    std::thread serverTh3(HlcServerUdp, serverFd, -1, 0, SYS_IO_NUM);   // 阻塞模式
    std::thread clientTh3(HlcClientUdp, cfd, SYS_IO_NUM, serverPort);
    clientTh3.join();
    serverTh3.join();
    usleep(1000);
    WaitUbrAsyncClear();
    printf("======== hlcepoll block mode end ========\n");
    close(cfd);
    close(serverFd);
}

TEST_F(EpollTest, TEST_HLC_EPOLL_UDP) {
    uint16_t clientPort = 51500;
    uint16_t serverPort = 51501;

    int cfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (cfd < 0) {
        printf("[Client] create socket failed. errno=%d\n", errno);
        ASSERT_NE(cfd, -1);
        return;
    }
    struct sockaddr_in clientAddr{};
    clientAddr.sin_family = AF_INET;
    clientAddr.sin_port = htons(clientPort);
    inet_pton(AF_INET, "127.0.0.1", &clientAddr.sin_addr.s_addr);
    int rc = bind(cfd, (struct sockaddr*)&clientAddr, sizeof(clientAddr));
    if (rc == -1) {
        printf("[Client] bind failed. errno=%d\n", errno);
        return;
    }

    int serverFd = socket(AF_INET, SOCK_DGRAM, 0);
    if (serverFd < 0) {
        printf("[Server] create socket failed. errno=%d\n", errno);
        ASSERT_NE(serverFd, -1);
        return;
    }
    struct sockaddr_in serverAddr{};
    int flags = fcntl(serverFd, F_GETFL);
    fcntl(serverFd, F_SETFL, flags | O_NONBLOCK);    // 设置非阻塞模式
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(serverPort);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    rc = bind(serverFd, (struct sockaddr*)&serverAddr, sizeof(serverAddr));
    if (rc == -1) {
        printf("[Server] bind failed. errno=%d\n", errno);
        return;
    }

    std::thread serverTh1(HlcServerUdp, serverFd, 0, 0, SYS_IO_NUM);   // 非阻塞模式
    sleep(1);
    std::thread clientTh1(HlcClientUdp, cfd, SYS_IO_NUM, serverPort);
    clientTh1.join();
    serverTh1.join();
    usleep(1000);
    WaitUbrAsyncClear();
    printf("======== hlcepoll non-block mode end ========\n");
    close(serverFd);
    close(cfd);
    sleep(1);
}

void HlcServerEpollout(int listenFd, int &cfd)
{
    struct sockaddr_in remoteAddr{};
    socklen_t addrLen = (socklen_t)sizeof(struct sockaddr_in);
    cfd = accept(listenFd, (struct sockaddr*)&remoteAddr, &addrLen);
    ASSERT_NE(cfd, -1);
}

void HlcClientEpollout(uint8_t isEtMode, uint32_t &triggerCnt)
{
    int cfd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(cfd, -1);
    struct sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    serverAddr.sin_port = htons(50323);
    int rc = connect(cfd, (struct sockaddr*)&serverAddr, sizeof(struct sockaddr_in));
    ASSERT_NE(rc, -1);
    int epfd = epoll_create(1);
    struct epoll_event ev{};
    ev.data.fd = cfd;
    if (isEtMode) {
        ev.events = EPOLLOUT | EPOLLET;
    } else {
        ev.events = EPOLLOUT;
    }
    rc = epoll_ctl(epfd, EPOLL_CTL_ADD, cfd, &ev);
    struct epoll_event events[10];
    for (;;) {
        int nfds = epoll_wait(epfd, events, 10, 0);
        ASSERT_NE(nfds, -1);
        for (int i = 0; i < nfds; ++i) {
            if (events[i].data.fd == cfd) {
                ++triggerCnt;
            }
        }
        if (nfds == 0 || (!isEtMode && triggerCnt >= 10)) {
            break;
        }
    }
    close(cfd);
}

TEST_F(EpollTest, TEST_HLC_EPOLLOUT) {
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    struct sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    serverAddr.sin_port = htons(50323);

    int rc = bind(listenFd, (struct sockaddr*)&serverAddr, sizeof(serverAddr));
    ASSERT_NE(rc, -1);
    rc = listen(listenFd, 10);
    ASSERT_NE(rc, -1);

    int serverFd = -1;
    std::thread serverTh1(HlcServerEpollout, listenFd, std::ref(serverFd));   // 非阻塞模式
    uint32_t triggerCnt = 0;
    std::thread clientTh1(HlcClientEpollout, 1, std::ref(triggerCnt));
    clientTh1.join();
    serverTh1.join();
    WaitUbrAsyncClear();
    close(serverFd);
    ASSERT_EQ(triggerCnt, 1);

    serverFd = -1;
    std::thread serverTh2(HlcServerEpollout, listenFd, std::ref(serverFd));   // 非阻塞模式
    triggerCnt = 0;
    std::thread clientTh2(HlcClientEpollout, 0, std::ref(triggerCnt));
    clientTh2.join();
    serverTh2.join();
    WaitUbrAsyncClear();
    close(listenFd);
    close(serverFd);
    ASSERT_EQ(triggerCnt, 10);
}

STATIC void EpollEventProcessStub(EventPoll *eventPoll, struct epoll_event *events, int maxevents, int *rdCnt,
    const sigset_t *sigmask) {
    *rdCnt = 1;
}

RETURN_CODE UdpSocketInEventReady(UdpSocket *udpSocket, uint32_t epEvent);
TEST_F(EpollTest, TEST_HLC_EPOLL_STUB) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_NE(fd, -1);
    Socket *socket = g_socketMgr.table[fd];
    const auto savedType = socket->type;
    const auto savedStatus = socket->status;
    const auto savedCloseType = socket->closeType;
    const auto savedCloseFlag = socket->closeFlag;
    const auto savedMaxUsleep = g_hlcConfig->muxerMaxUsleep;
    EventPoll eventP{};
    eventP.rdllist = nullptr;
    eventP.waitList = nullptr;
    EpItem epItem = {.fd = fd, .event = {.events = EPOLLIN | EPOLLET, .data = {.fd = fd}}};
    socket->type = SOCKET_TYPE_TCP_SERVER;
    socket->status = SOCKET_STATUS_CLOSED;
    socket->closeType = UBR_CALL_BACK_CLOSE;
    socket->closeFlag = 0;
    EpInEventProcess(&eventP, epItem, socket);
    EpInEventProcess(&eventP, epItem, socket);
    epItem = {.fd = fd, .event = {.events = EPOLLIN, .data = {.fd = fd}}};
    EpInEventProcess(&eventP, epItem, socket);

    socket->type = SOCKET_TYPE_UDP;
    EpInEventProcess(&eventP, epItem, socket);

    Stub stub;
    stub.set(UdpSocketInEventReady, ReturnOk);
    socket->status = SOCKET_STATUS_CONNECTED;
    EpInEventProcess(&eventP, epItem, socket);
    stub.reset(UdpSocketInEventReady);

    EpOutEventProcess(&eventP, epItem, socket);
    socket->type = SOCKET_TYPE_TCP_CLIENT;
    socket->status = SOCKET_STATUS_CLOSED;
    EpOutEventProcess(&eventP, epItem, socket);

    int epfd = 100;
    ScopedEpollTestTableEntry epollEntry(epfd);
    EpollSocket epSocket{};
    g_socketMgr.table[epfd] = (Socket*)&epSocket;
    ATOMIC_STORE(epSocket.ep.quit, 1);
    struct epoll_event events[10]{};
    EXPECT_EQ(EpollWait(epfd, events, 10, -1, NULL), HLC_ERR);
    EXPECT_EQ(EpollWait(epfd, events, 10, 0, NULL), HLC_ERR);

    ATOMIC_STORE(epSocket.ep.quit, 0);
    g_hlcConfig->muxerMaxUsleep = 1;
    stub.set(EpollEventProcess, EpollEventProcessStub);
    EXPECT_EQ(EpollWait(epfd, events, 10, -1, NULL), 1);
    stub.reset(EpollEventProcess);
    g_socketMgr.table[epfd] = NULL;
    socket->type = savedType;
    socket->status = savedStatus;
    socket->closeType = savedCloseType;
    socket->closeFlag = savedCloseFlag;
    g_hlcConfig->muxerMaxUsleep = savedMaxUsleep;
    EXPECT_EQ(close(fd), HLC_OK);
}

TEST_F(EpollTest, TEST_HLC_MUXER_STUB) {
    const auto savedMaxUsleep = g_hlcConfig->muxerMaxUsleep;
    g_hlcConfig->muxerMaxUsleep = 0;
    EXPECT_EQ(GetMuxerBlockState(), MUXER_POLLING);
    g_hlcConfig->muxerMaxUsleep = 1;
    EXPECT_EQ(GetMuxerBlockState(), MUXER_SPINNING);
    g_hlcConfig->muxerMaxUsleep = savedMaxUsleep;
}

TEST_F(EpollTest, TEST_EPOLL_BRANCH_COVER) {
    Stub stub;
    const int epfd = 0;
    const int fd = 1;
    ScopedEpollTestTableEntry epollEntry(epfd);
    ScopedEpollTestTableEntry targetEntry(fd);
    ScopedEpollTestTableEntry entry2(fd + 1);
    ScopedEpollTestTableEntry entry3(fd + 2);
    ScopedEpollTestTableEntry entry4(fd + 3);
    ScopedEpollTestTableEntry entry5(fd + 4);
    g_socketMgr.table[epfd] = nullptr;
    g_socketMgr.table[fd] = nullptr;
    EXPECT_EQ(EpollCtl(epfd, 0, fd, nullptr, nullptr), HLC_ERR);

    EpList *epList = EpollListInit();
    ASSERT_NE(epList, nullptr);
    EpollSocket epSocket{};
    epSocket.sock.type = SOCKET_TYPE_EPOLL;
    epSocket.ep.epfd = epfd;
    epSocket.ep.waitList = epList;
    epSocket.ep.rdllist = epList;
    ATOMIC_INIT(epSocket.ep.cnt, 0);
    ATOMIC_INIT(epSocket.ep.quit, false);
    ATOMIC_INIT(epSocket.ep.sysFdCnt, 0);
    ATOMIC_INIT(epSocket.sock.epInUse, 0);
    g_socketMgr.table[epfd] = &epSocket.sock;

    TcpComSocket tcpComSock{};
    tcpComSock.sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    UbrTrx trx{};
    tcpComSock.trx = &trx;
    g_socketMgr.table[fd] = &tcpComSock.sock.sock;
    struct epoll_event event{};
    stub.set(EpollListReplace, ReturnOk);
    EXPECT_EQ(EpollCtl(epfd, EPOLL_CTL_MOD, fd, &tcpComSock.sock.sock, &event), HLC_OK);
    stub.reset(EpollListReplace);

    EpItem epItem{};
    TcpComSocket tcpComm{};
    tcpComm.trx = &trx;
    Socket &socket = tcpComm.sock.sock;
    socket.status = SOCKET_STATUS_CREATED;
    socket.closeType = UBR_SEND_CLOSE;
    EventPoll eventPoll{};
    int ret = TcpListenEpInProcess(&eventPoll, epItem, &socket);
    EXPECT_EQ(ret, MPA_MUXER_DEL_CURNODE);
    ret = TcpCommEpInProcess(&eventPoll, epItem, &socket);
    EXPECT_EQ(ret, MPA_MUXER_DEL_CURNODE);
    socket.status = SOCKET_STATUS_CLOSED;
    ret = UdpEpInProcess(&eventPoll, epItem, &socket);
    EXPECT_EQ(ret, MPA_MUXER_DEL_CURNODE);
    ret = TcpCommEpOutProcess(&eventPoll, epItem, &socket);
    EXPECT_EQ(ret, MPA_MUXER_DEL_CURNODE);

    UdpSocket udpSock{};
    udpSock.sock.type = SOCKET_TYPE_UDP;
    udpSock.sock.status = SOCKET_STATUS_CREATED;
    stub.set(UdpSocketInEventReady, ReturnError);
    EXPECT_EQ(UdpEpInProcess(&eventPoll, epItem, &udpSock.sock), HLC_ERR);
    stub.reset(UdpSocketInEventReady);

    socket.type = SOCKET_TYPE_TCP;
    EXPECT_EQ(EpInEventProcess(nullptr, epItem, &socket), HLC_RETRY);
    EXPECT_EQ(EpOutEventProcess(nullptr, epItem, &socket), HLC_RETRY);

    tcpComSock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    stub.set(IsUbrTrxWriteable, ReturnOk);
    stub.set(AddEventIntoRdList, ReturnError);
    EXPECT_EQ(TcpCommEpOutProcess(&eventPoll, epItem, &tcpComSock.sock.sock), HLC_ERR);
    stub.reset(AddEventIntoRdList);
    stub.reset(IsUbrTrxWriteable);

    eventPoll.waitList = EpollListInit();
    if (eventPoll.waitList != nullptr) {
        eventPoll.epfd = epfd;
        EpItem epItem1 = {.fd = fd, .event = {0}};
        if (EpollListInsert(eventPoll.waitList, epItem1) == HLC_OK) {
            eventPoll.waitList->head->next->status = EPOLL_NODE_FREE;
        } else {
            ADD_FAILURE() << "Failed to insert free epoll node";
        }
        EpItem epItem2 = {.fd = fd + 1, .event = {0}};
        g_socketMgr.table[epItem2.fd] = nullptr;
        EXPECT_EQ(EpollListInsert(eventPoll.waitList, epItem2), HLC_OK);
        EpItem epItem3 = {.fd = fd + 2, .event = {EPOLLIN}};
        g_socketMgr.table[epItem3.fd] = &socket;
        EXPECT_EQ(EpollListInsert(eventPoll.waitList, epItem3), HLC_OK);
        EpItem epItem4 = {.fd = fd + 3, .event = {EPOLLOUT}};
        g_socketMgr.table[epItem4.fd] = &socket;
        EXPECT_EQ(EpollListInsert(eventPoll.waitList, epItem4), HLC_OK);
        EpItem epItem5 = {.fd = fd + 4, .event = {EPOLLHUP}};
        g_socketMgr.table[epItem5.fd] = &socket;
        EXPECT_EQ(EpollListInsert(eventPoll.waitList, epItem5), HLC_OK);
        stub.set(EpInEventProcess, ReturnError);
        stub.set(EpOutEventProcess, ReturnError);
        HlcEpollProcess(&eventPoll);
        stub.reset(EpInEventProcess);
        stub.reset(EpOutEventProcess);
        EpollListDestroy(eventPoll.waitList);
    } else {
        ADD_FAILURE() << "Failed to initialize epoll wait list";
    }

    g_socketMgr.table[epfd] = nullptr;
    g_socketMgr.table[fd] = nullptr;
    g_socketMgr.table[fd + 1] = nullptr;
    g_socketMgr.table[fd + 2] = nullptr;
    g_socketMgr.table[fd + 3] = nullptr;
    g_socketMgr.table[fd + 4] = nullptr;
    EpollListDestroy(epList);
}

TEST_F(EpollTest, TEST_EpollCtlSysFd) {
    const int epfd = 1;
    ScopedEpollTestTableEntry epollEntry(epfd);
    g_socketMgr.table[epfd] = nullptr;
    EXPECT_EQ(EpollCtlSysFd(epfd, 0), HLC_ERR);

    EpollSocket epSocket{};
    epSocket.sock.type = SOCKET_TYPE_EPOLL;
    epSocket.ep.epfd = epfd;
    ATOMIC_INIT(epSocket.ep.sysFdCnt, 0);
    epSocket.ep.waitList = EpollListInit();
    ASSERT_NE(epSocket.ep.waitList, nullptr);
    g_socketMgr.table[epfd] = &epSocket.sock;
    EXPECT_EQ(EpollCtlSysFd(epfd, EPOLL_CTL_DEL), HLC_OK);

    g_socketMgr.table[epfd] = nullptr;
    EpollListDestroy(epSocket.ep.waitList);
}
