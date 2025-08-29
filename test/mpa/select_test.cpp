#include <unistd.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <thread>
#include <fcntl.h>
#include "gtest/gtest.h"
#include "hlc.h"
#include "latency_mgr.h"
#include "shm_mgr.h"
#include "ubr_listener.h"
#include "socket_def.h"
#include "socket_mgr.h"
#include "tcp/tcp_socket_def.h"
#include "mpa_select.h"

#define BUFFER_SIZE 256
#define SYS_IO_NUM 3
#define SERVER_LISTEN_PORT 34256
extern char g_listenName[SHM_MAX_NAME_BUFF_LEN];
extern char g_clientName[SHM_MAX_NAME_BUFF_LEN];
extern char g_serverName[SHM_MAX_NAME_BUFF_LEN];

class SelectTest : public ::testing::Test{
public:
    SelectTest() {}

    virtual ~SelectTest() {}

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
        g_hlcConfig->connectTimeout = 10000000;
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
            printf("[SelectServer] select timeout.\n");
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
    serverAddr.sin_addr.s_addr = INADDR_ANY;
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

TEST_F(SelectTest, TEST_SYS_SELECT) {
    // server
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    int opt = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));  // 设置地址重用
    struct sockaddr_in localAddr;
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(SERVER_LISTEN_PORT);
    localAddr.sin_addr.s_addr = INADDR_ANY;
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