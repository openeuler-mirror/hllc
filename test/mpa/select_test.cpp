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
#include <unistd.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <thread>
#include <fcntl.h>
#include <arpa/inet.h>
#include <errno.h>
#include "gtest/gtest.h"
#include "stub.h"
#include "hlc.h"
#include "ubr_wait_util.h"
#include "hlc_runtime.h"
#include "latency_mgr.h"
#include "shm_mgr.h"
#include "ubr_listener.h"
#include "socket_def.h"
#include "socket_mgr.h"
#include "tcp/tcp_socket_def.h"
#include "mpa_select_util.h"

#define BUFFER_SIZE 256
#define SYS_IO_NUM 3
#define SERVER_LISTEN_PORT 34157
extern char g_listenName[SHM_MAX_NAME_BUFF_LEN];
extern char g_clientName[SHM_MAX_NAME_BUFF_LEN];
extern char g_serverName[SHM_MAX_NAME_BUFF_LEN];

class SelectTest : public ::testing::Test{
    void TearDown() override { WaitUbrAsyncClear(); }
public:
    SelectTest() {}

    virtual ~SelectTest() {}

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
    }

    static void TearDownTestCase()
    {
        HlcFini();
    }
};

void SelectServer(int listenFd, int selectTimeout)
{
    fd_set readfds;
    int maxFd = listenFd;
    std::vector<int> clientFds;

    struct timeval timeout;
    int ioNum = 0;

    while (1) {
        FD_ZERO(&readfds);
        FD_SET(listenFd, &readfds);
        maxFd = listenFd;

        // 添加所有客户端fd到select集合
        for (int fd : clientFds) {
            FD_SET(fd, &readfds);
            if (fd > maxFd) {
                maxFd = fd;
            }
        }

        // 设置超时
        if (selectTimeout >= 0) {
            timeout.tv_sec = selectTimeout / 1000;
            timeout.tv_usec = (selectTimeout % 1000) * 1000;
        }

        // 调用select
        int activity = select(maxFd + 1, &readfds, NULL, NULL,
                             (selectTimeout < 0) ? NULL : &timeout);

        ASSERT_NE(activity, -1);

        if (activity == 0) {
            // 超时，继续等待
            continue;
        }

        // 检查监听socket是否有新连接
        if (FD_ISSET(listenFd, &readfds)) {
            printf("[SelectServer] start accept. listenFd=%d\n", listenFd);
            struct sockaddr_in remoteAddr;
            socklen_t addrLen = sizeof(remoteAddr);
            int cfd = accept(listenFd, (struct sockaddr*)&remoteAddr, &addrLen);
            ASSERT_NE(cfd, -1);
            printf("[SelectServer] accept succ. cfd: %d\n", cfd);

            // 设置为非阻塞模式
            int flags = fcntl(cfd, F_GETFL);
            flags |= O_NONBLOCK;
            fcntl(cfd, F_SETFL, flags);

            // 添加到客户端列表
            clientFds.push_back(cfd);
        }

        // 检查所有客户端socket是否有数据可读
        for (auto it = clientFds.begin(); it != clientFds.end(); ) {
            int fd = *it;
            if (FD_ISSET(fd, &readfds)) {
                char recvBuf[BUFFER_SIZE] = {0};
                int recvLen = recv(fd, recvBuf, BUFFER_SIZE, 0);

                if (recvLen <= 0) {
                    // 连接关闭或错误
                    if (recvLen == 0) {
                        printf("[SelectServer] client fd=%d closed connection.\n", fd);
                    } else {
                        printf("[SelectServer] recv error on fd=%d, errno=%d\n", fd, errno);
                    }
                    close(fd);
                    it = clientFds.erase(it);
                    continue;
                }

                // 数据校验
                for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
                    if (recvBuf[i] != i) {
                        printf("[SelectServer] Data check failed. recvBuf[%d]=%d, realvalue=%d\n",
                               i, recvBuf[i], i);
                        close(fd);
                        it = clientFds.erase(it);
                        ASSERT_EQ(0, -1);
                    }
                }
                printf("[SelectServer] Data check success.\n");
                ++ioNum;

                if (ioNum >= SYS_IO_NUM) {
                    printf("[SelectServer] recv total end.\n");
                    // 关闭所有客户端连接
                    for (int clientFd : clientFds) {
                        close(clientFd);
                    }
                    return;
                }
            }
            ++it;
        }
    }
}

void SelectClient()
{
    int cfd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(cfd, -1);
    struct sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(SERVER_LISTEN_PORT);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr);
    ASSERT_NE(connect(cfd, (struct sockaddr*)&serverAddr, sizeof(struct sockaddr_in)), -1);

    char sendBuf[BUFFER_SIZE] = {0};
    for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
        sendBuf[i] = i;
    }

    for (uint32_t i = 0; i < SYS_IO_NUM; ++i) {
        int sendLen = send(cfd, sendBuf, BUFFER_SIZE, 0);
        printf("[SelectClient] send end. sendLen=%d, errno=%d\n", sendLen, errno);
        ASSERT_EQ(sendLen, BUFFER_SIZE);
        usleep(1);
    }

    close(cfd);
}

TEST_F(SelectTest, TEST_SYS_SELECT_TCP) {
    // server
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    int opt = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));  // 设置地址重用
    struct sockaddr_in localAddr;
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

    std::thread serverTh1(SelectServer, listenFd, 0);   // 非阻塞模式
    std::thread clientTh1(SelectClient);
    clientTh1.join();
    serverTh1.join();
    printf("======== select non-block mode end ========\n");

    std::thread serverTh2(SelectServer, listenFd, 50);   // timeout模式
    std::thread clientTh2(SelectClient);
    clientTh2.join();
    serverTh2.join();
    printf("======== select timeout mode end ========\n");

    std::thread serverTh3(SelectServer, listenFd, -1);   // 阻塞模式
    std::thread clientTh3(SelectClient);
    clientTh3.join();
    serverTh3.join();
    printf("======== select block mode end ========\n");
    close(listenFd);
}

TEST_F(SelectTest, TEST_SELECT_PARAMS_CHECK)
{

    ASSERT_EQ(select(-1, NULL, NULL, NULL, NULL), -1);

    struct timeval timeout;
    timeout.tv_sec = -1;
    ASSERT_EQ(select(1, NULL, NULL, NULL, &timeout), -1);
    timeout.tv_sec = 1;
    timeout.tv_usec = 10000000U;
    ASSERT_EQ(select(1, NULL, NULL, NULL, &timeout), -1);
}

void HlcSelectServer(int listenFd, int selectTimeout)
{
    fd_set readfds;
    int maxFd = listenFd;
    std::vector<int> clientFds;

    struct timeval timeout;
    int ioNum = 0;

    while (1) {
        FD_ZERO(&readfds);
        FD_SET(listenFd, &readfds);
        maxFd = listenFd;

        // 添加所有客户端fd到select集合
        for (int fd : clientFds) {
            FD_SET(fd, &readfds);
            if (fd > maxFd) {
                maxFd = fd;
            }
        }

        // 设置超时
        if (selectTimeout >= 0) {
            timeout.tv_sec = selectTimeout / 1000;
            timeout.tv_usec = (selectTimeout % 1000) * 1000;
        }

        // 调用select
        int activity = select(maxFd + 1, &readfds, NULL, NULL,
                             (selectTimeout < 0) ? NULL : &timeout);

        ASSERT_NE(activity, -1);

        if (activity == 0) {
            continue;
        }

        // 检查监听socket是否有新连接
        if (FD_ISSET(listenFd, &readfds)) {
            printf("[HlcSelectServer] start accept. listenFd=%d\n", listenFd);
            Socket *sock = g_socketMgr.table[listenFd];
            TcpListenSocket *listenSocket = (TcpListenSocket *)sock;
            TcpComSocket *comSocket = (TcpComSocket *)malloc(sizeof(TcpComSocket));
            ATOMIC_INIT(comSocket->closingCnt, 0);
            comSocket->sock.sock.type = SOCKET_TYPE_TCP_SERVER;
            comSocket->sock.sock.status = SOCKET_STATUS_CONNECTED;
            int cfd = socket(AF_INET, SOCK_STREAM, 0);
            ASSERT_NE(cfd, -1);
            comSocket->sock.sock.fd = cfd;
            RETURN_CODE rc = UbrListenerAccept(listenSocket->listener, comSocket->sock.sock.fd, &comSocket->trx,
                TCP_TRX);
            ASSERT_EQ(rc, HLC_OK);
            g_socketMgr.table[cfd] = (Socket *)comSocket;

            // 设置为非阻塞模式
            int flags = fcntl(comSocket->sock.sock.fd, F_GETFL);
            flags |= O_NONBLOCK;
            fcntl(comSocket->sock.sock.fd, F_SETFL, flags);

            // 添加到客户端列表
            clientFds.push_back(comSocket->sock.sock.fd);
        }

        // 检查所有客户端socket是否有数据可读
        for (auto it = clientFds.begin(); it != clientFds.end(); ) {
            int fd = *it;
            if (FD_ISSET(fd, &readfds)) {
                Socket *socket = g_socketMgr.table[fd];
                if (socket->type != SOCKET_TYPE_TCP_SERVER) {
                    printf("[HlcSelectServer] get socket is not SOCKET_TYPE_TCP_LISTEN.\n");
                    return;
                }
                TcpComSocket *comSocket = (TcpComSocket *)socket;
                char recvBuf[BUFFER_SIZE] = {0};
                int recvLen = UbrTrxRecv(comSocket->trx, recvBuf, BUFFER_SIZE);
                if (recvLen <= 0) {
                    if (recvLen == 0) {
                        printf("[HlcSelectServer] client fd=%d closed connection.\n", fd);
                    } else {
                        printf("[HlcSelectServer] recv error on fd=%d, errno=%d\n", fd, errno);
                    }
                    UbrTrxClose(comSocket->trx);
                    it = clientFds.erase(it);
                    continue;
                }

                // 数据校验
                for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
                    if (recvBuf[i] != i) {
                        printf("[HlcSelectServer] Data check failed. recvBuf[%d]=%d, realvalue=%d\n",
                               i, recvBuf[i], i);
                        UbrTrxClose(comSocket->trx);
                        it = clientFds.erase(it);
                        ASSERT_EQ(0, -1);
                    }
                }
                printf("[HlcSelectServer] Data check success.\n");
                ++ioNum;

                if (ioNum >= SYS_IO_NUM) {
                    printf("[HlcSelectServer] recv total end.\n");
                    // 关闭所有客户端连接
                    UbrTrxClose(comSocket->trx);
                    return;
                }
            }
            ++it;
        }
    }
}

void HlcSelectClient()
{
    int cfd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(cfd, -1);
    UbrTrx *trx = nullptr;
    RETURN_CODE rc = UbrTrxConnect(g_listenName, g_clientName, cfd, &trx, UBR_TRX, 0);
    ASSERT_EQ(rc, HLC_OK);

    char sendBuf[BUFFER_SIZE] = {0};
    for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
        sendBuf[i] = i;
    }

    for (uint32_t i = 0; i < SYS_IO_NUM; ++i) {
        int sendLen = UbrTrxSend(trx, sendBuf, BUFFER_SIZE);
        printf("[HlcSelectClient] send end, sendLen=%d, errno=%d\n", sendLen, errno);
        ASSERT_EQ(sendLen, BUFFER_SIZE);
        usleep(1);
    }

    /* 两端可能同时断链：先到达清理点的一方按设计返回 HLC_REENTRY（UbrTrxClose 折叠为 HLC_ERR），
     * 由另一方完成资源清理，属正常结果，不能仅以 HLC_OK 判定失败。 */
    RETURN_CODE closeRc = UbrTrxClose(trx);
    EXPECT_TRUE(closeRc == HLC_OK || closeRc == HLC_ERR || closeRc == HLC_REENTRY) << "close rc=" << closeRc;
    close(cfd);
}

TEST_F(SelectTest, TEST_HLC_SELECT) {
    // server
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    int opt = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)); // 设置地址重用
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    ASSERT_NE(listener, nullptr);
    TcpListenSocket *lisSock = (TcpListenSocket *)malloc(sizeof(TcpListenSocket));
    lisSock->listener = listener;
    lisSock->sock.sock.type = SOCKET_TYPE_TCP_LISTEN;
    lisSock->sock.sock.status = SOCKET_STATUS_LISTENED;
    lisSock->sock.sock.fd = listenFd;
    g_socketMgr.table[listenFd] = (Socket *)lisSock;

    std::thread serverTh1(HlcSelectServer, listenFd, 0);   // 非阻塞模式
    std::thread clientTh1(HlcSelectClient);
    clientTh1.join();
    serverTh1.join();
    WaitUbrAsyncClear();
    printf("======== select non-block mode end ========\n");

    std::thread serverTh2(HlcSelectServer, listenFd, 50);   // timeout模式
    std::thread clientTh2(HlcSelectClient);
    clientTh2.join();
    serverTh2.join();
    WaitUbrAsyncClear();
    printf("======== select timeout mode end ========\n");

    std::thread serverTh3(HlcSelectServer, listenFd, -1);   // 阻塞模式
    std::thread clientTh3(HlcSelectClient);
    clientTh3.join();
    serverTh3.join();
    printf("======== select block mode end ========\n");
    UbrListenerDestroy(listener);
}

void UdpSelectServer(int udpFd, int selectTimeout)
{
    fd_set readfds;
    int maxFd = udpFd;
    struct timeval timeout;
    int ioNum = 0;

    while (1) {
        FD_ZERO(&readfds);
        FD_SET(udpFd, &readfds);

        // 设置超时
        if (selectTimeout >= 0) {
            timeout.tv_sec = selectTimeout / 1000;
            timeout.tv_usec = (selectTimeout % 1000) * 1000;
        }

        int activity = select(maxFd + 1, &readfds, NULL, NULL,
                             (selectTimeout < 0) ? NULL : &timeout);

        ASSERT_NE(activity, -1);

        if (activity == 0) {
            continue;
        }

        if (FD_ISSET(udpFd, &readfds)) {
            char recvBuf[BUFFER_SIZE] = {0};
            struct sockaddr_in clientAddr;
            socklen_t clientAddrLen = sizeof(clientAddr);

            int recvLen = recvfrom(udpFd, recvBuf, BUFFER_SIZE, 0,
                                  (struct sockaddr*)&clientAddr, &clientAddrLen);
            if (recvLen < 0) {
                printf("[UdpSelectServer] recvfrom error, errno=%d\n", errno);
                return;
            }

            // 数据校验
            for (uint32_t i = 0; i < BUFFER_SIZE - 1; ++i) {
                if (recvBuf[i] != i) {
                    printf("[UdpSelectServer] Data check failed. recvBuf[%d]=%d, realvalue=%d\n",
                           i, recvBuf[i], i);
                    ASSERT_EQ(recvBuf[i], i);
                }
            }
            printf("[UdpSelectServer] Data check success from %s:%d\n",
                       inet_ntoa(clientAddr.sin_addr), ntohs(clientAddr.sin_port));
            ++ioNum;
            if (ioNum >= SYS_IO_NUM) {
                printf("[UdpSelectServer] recv total end.\n");
                return;
            }
        }
    }
}

void UdpSelectClient(int cfd, uint16_t serverPort)
{
    struct sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(serverPort);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);

    char sendBuf[BUFFER_SIZE] = {0};
    for (uint32_t i = 0; i < BUFFER_SIZE; i++) {
        sendBuf[i] = i;
    }

    for (uint32_t i = 0; i < SYS_IO_NUM; ++i) {
        int sendLen = sendto(cfd, sendBuf, BUFFER_SIZE, 0,
                            (struct sockaddr*)&serverAddr, sizeof(serverAddr));
        printf("[Client] sendto end. sendLen=%d, errno=%d\n", sendLen, errno);
        if (sendLen < 0) {
            printf("[Client] sendto failed. errno=%d\n", errno);
            ASSERT_GE(sendLen, 0);
            return;
        }
        usleep(1);
    }
}

TEST_F(SelectTest, TEST_SYS_SELECT_UDP)
{
    int clientPort = 22532;
    int serverPort = 32536;
    int cfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (cfd < 0) {
        printf("[Client] create socket failed. errno=%d\n", errno);
        ASSERT_NE(cfd, -1);
        return;
    }
    struct sockaddr_in clientAddr;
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
    struct sockaddr_in serverAddr;
    int flags = fcntl(serverFd, F_GETFL);
    fcntl(serverFd, F_SETFL, flags | O_NONBLOCK);    // 设置非阻塞模式
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(serverPort);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr);
    rc = bind(serverFd, (struct sockaddr*)&serverAddr, sizeof(serverAddr));
    if (rc == -1) {
        printf("[Server] bind failed. errno=%d\n", errno);
        return;
    }

    std::thread serverTh1(UdpSelectServer, serverFd, 0);   // 非阻塞模式
    std::thread clientTh1(UdpSelectClient, cfd, serverPort);
    clientTh1.join();
    serverTh1.join();
    WaitUbrAsyncClear();
    printf("======== UDP select non-block mode end ========\n");

    std::thread serverTh2(UdpSelectServer, serverFd, 50);   // timeout模式
    std::thread clientTh2(UdpSelectClient, cfd, serverPort);
    clientTh2.join();
    serverTh2.join();
    WaitUbrAsyncClear();
    printf("======== UDP select timeout mode end ========\n");

    std::thread serverTh3(UdpSelectServer, serverFd, -1);   // 阻塞模式
    std::thread clientTh3(UdpSelectClient, cfd, serverPort);
    clientTh3.join();
    serverTh3.join();
    WaitUbrAsyncClear();
    printf("======== UDP select block mode end ========\n");

    close(serverFd);
    close(cfd);
}

TEST_F(SelectTest, TEST_HLC_SELECT_UDP)
{
    int clientPort = 50200;
    int serverPort = 50201;
    int cfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (cfd < 0) {
        printf("[Client] create socket failed. errno=%d\n", errno);
        ASSERT_NE(cfd, -1);
        return;
    }
    struct sockaddr_in clientAddr;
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
    struct sockaddr_in serverAddr;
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

    std::thread serverTh1(UdpSelectServer, serverFd, 0);   // 非阻塞模式
    std::thread clientTh1(UdpSelectClient, cfd, serverPort);
    clientTh1.join();
    serverTh1.join();
    WaitUbrAsyncClear();
    printf("======== UDP select non-block mode end ========\n");

    std::thread serverTh2(UdpSelectServer, serverFd, 50);   // timeout模式
    std::thread clientTh2(UdpSelectClient, cfd, serverPort);
    clientTh2.join();
    serverTh2.join();
    WaitUbrAsyncClear();
    printf("======== UDP select timeout mode end ========\n");

    std::thread serverTh3(UdpSelectServer, serverFd, -1);   // 阻塞模式
    std::thread clientTh3(UdpSelectClient, cfd, serverPort);
    clientTh3.join();
    serverTh3.join();
    WaitUbrAsyncClear();
    printf("======== UDP select block mode end ========\n");

    close(serverFd);
    close(cfd);
    sleep(1);

    WaitUbrAsyncClear(15000);
}

RETURN_CODE ReturnOk();
RETURN_CODE ReturnError();
void SelectEventProcessStub(HLC_FD_SET *sysSelectArgs, SYS_SELECT_PARAMS *hlcselectArgs,
                            HLC_FD_SET *hlcFdset, int *readyFd) {
    *readyFd = 1;
}

TEST_F(SelectTest, TEST_HLC_SELECT_STUB)
{
    int fd = 11;
    Socket socket;
    g_socketMgr.table[fd] = &socket;
    socket.fd = fd;
    socket.type = SOCKET_TYPE_TCP_LISTEN;
    socket.status = SOCKET_STATUS_CLOSED;
    socket.closeFlag = 0;
    EXPECT_EQ(IsFdReadable(fd), HLC_ERR);

    socket.type = SOCKET_TYPE_TCP_SERVER;
    socket.status = SOCKET_STATUS_CLOSED;
    EXPECT_EQ(IsFdReadable(fd), HLC_OK);

    socket.status = SOCKET_STATUS_CONNECTING;
    socket.closeFlag = 0;
    EXPECT_EQ(IsFdReadable(fd), HLC_ERR);

    socket.type = SOCKET_TYPE_UDP;
    socket.status = SOCKET_STATUS_CLOSED;
    socket.closeFlag = 0;
    EXPECT_EQ(IsFdReadable(fd), HLC_ERR);

    socket.type = SOCKET_TYPE_EPOLL;
    EXPECT_EQ(IsFdReadable(fd), HLC_ERR);

    g_socketMgr.table[fd] = NULL;
    EXPECT_EQ(IsFdWriteable(fd), HLC_ERR);

    g_socketMgr.table[fd] = &socket;
    socket.status  = SOCKET_STATUS_CLOSED;
    socket.closeFlag = 0;
    EXPECT_EQ(IsFdWriteable(fd), HLC_ERR);

    TcpComSocket tcpComSock;
    tcpComSock.sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    tcpComSock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    tcpComSock.closingCnt = 0;
    tcpComSock.trx = NULL;
    g_socketMgr.table[fd] = (Socket*)&tcpComSock;
    EXPECT_EQ(IsFdWriteable(fd), HLC_ERR);

    UbrTrx trx;
    UbrDataStatusQMsg ubrDataStatusQ;
    trx.ubrTx.localDataStatusQ.addr = (uint8_t*)&ubrDataStatusQ;
    ubrDataStatusQ.tail = 100;
    trx.ubrTx.writePos = 0;
    trx.ubrTx.capacity = 100;
    trx.localShm.addr = (uint8_t*)&trx;
    tcpComSock.trx = &trx;
    EXPECT_EQ(IsFdWriteable(fd), HLC_OK);

    ubrDataStatusQ.tail = 0;
    EXPECT_EQ(IsFdWriteable(fd), HLC_ERR);

    g_socketMgr.table[fd] = NULL;
    EXPECT_EQ(IsFdExcept(fd), HLC_ERR);

    g_socketMgr.table[fd] = &socket;
    socket.status  = SOCKET_STATUS_CLOSED;
    EXPECT_EQ(IsFdExcept(fd), HLC_OK);

    socket.status  = SOCKET_STATUS_CONNECTED;
    EXPECT_EQ(IsFdExcept(fd), HLC_ERR);

    SYS_SELECT_PARAMS selectArgs;
    fd_set rdSet;
    fd_set wrSet;
    fd_set exSet;
    selectArgs.rdset = &rdSet;
    selectArgs.wrset = &wrSet;
    selectArgs.exset = &exSet;
    ClearArgs(&selectArgs);

    HLC_FD_SET sysSelectArgs;
    SYS_SELECT_PARAMS hlcselectArgs;
    HLC_FD_SET hlcFdset;
    int readyFd;

    hlcselectArgs.maxfd = 1;
    hlcselectArgs.rdset = &rdSet;
    FD_SET(0, hlcselectArgs.rdset);
    hlcselectArgs.wrset = &wrSet;
    FD_SET(0, hlcselectArgs.wrset);
    hlcselectArgs.exset = &exSet;
    FD_SET(0, hlcselectArgs.exset);

    Stub stub;
    stub.set(IsFdReadable, ReturnOk);
    stub.set(IsFdWriteable, ReturnOk);
    stub.set(IsFdExcept, ReturnOk);
    SelectEventProcess(&sysSelectArgs, &hlcselectArgs, &hlcFdset, &readyFd);
    stub.reset(IsFdReadable);
    stub.reset(IsFdWriteable);
    stub.reset(IsFdExcept);

    stub.set(IsFdReadable, ReturnError);
    stub.set(IsFdWriteable, ReturnError);
    stub.set(IsFdExcept, ReturnError);
    stub.set(sys_select, ReturnError);
    SelectEventProcess(&sysSelectArgs, &hlcselectArgs, &hlcFdset, &readyFd);
    stub.reset(IsFdReadable);
    stub.reset(IsFdWriteable);
    stub.reset(IsFdExcept);
    stub.reset(sys_select);

    hlcselectArgs.maxfd = 0;
    EXPECT_EQ(HlcSelect(&hlcselectArgs, &hlcFdset), 0);

    hlcselectArgs.maxfd = 1;
    hlcselectArgs.timeout = NULL;
    g_hlcConfig->muxerMaxUsleep = 1;
    stub.set(SelectEventProcess, SelectEventProcessStub);
    EXPECT_EQ(HlcSelect(&hlcselectArgs, &hlcFdset), 1);
    stub.reset(SelectEventProcess);
    g_socketMgr.table[fd] = NULL;
}

TEST_F(SelectTest, TEST_CLEANUP_SOCKET_TABLE)
{
    for (uint32_t i = 0; i < g_socketMgr.capacity; i++) {
        g_socketMgr.table[i] = NULL;
    }
    sleep(1);
}
static bool RuntimeIsExitingStub()
{
    return true;
}

TEST_F(SelectTest, TEST_SELECT_EXITING_BLOCK_MODE)
{
    fd_set rdSet;
    FD_ZERO(&rdSet);
    FD_SET(STDIN_FILENO, &rdSet);

    Stub stub;
    stub.set(HlcRuntimeIsExiting, RuntimeIsExitingStub);

    errno = 0;
    int rc = select(STDIN_FILENO + 1, &rdSet, NULL, NULL, NULL);

    EXPECT_EQ(rc, HLC_ERR);
    EXPECT_EQ(errno, EINTR);

    stub.reset(HlcRuntimeIsExiting);
}