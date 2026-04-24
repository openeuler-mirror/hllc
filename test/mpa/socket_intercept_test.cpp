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
#include <arpa/inet.h>
#include <sys/socket.h>
#include <pthread.h>
#include <unistd.h>
#include "gtest/gtest.h"
#include "securec.h"
#include "log.h"
#include "hlc.h"
#include "common.h"
#include "stub.h"
#include "hlc_config.h"
#include "latency_mgr.h"
#include "socket_mgr.h"
#include "tcp_socket_def.h"
#include "tcp_mgr.h"

class SocketInterceptTest : public ::testing::Test {
public:
    SocketInterceptTest() {}

    virtual ~SocketInterceptTest() {}

    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }
};

void CloseSocketFd(int fd)
{
    sys_close(fd);
    if (fd < 0 || fd >= g_socketMgr.capacity) {
        return;
    }
    Socket * sock = g_socketMgr.table[fd];
    g_socketMgr.table[fd] = NULL;
    if (sock == NULL) {
        return;
    }

    switch (sock->type) {
        case SOCKET_TYPE_TCP:
            free(GET_TCP_SOCKET(sock));
            break;
        case SOCKET_TYPE_TCP_CLIENT:
        case SOCKET_TYPE_TCP_SERVER:
            free(GET_TCP_COM_SOCKET(sock));
            break;
        default:
            printf("unsupported socket type\n");
    }
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_SOCKET) {
    int fd = socket(AF_LOCAL, SOCK_STREAM, 0);
    EXPECT_GT(fd, 0);
    CloseSocketFd(fd);

    fd = socket(AF_INET, 0, 0);
    EXPECT_EQ(fd, -1);
    CloseSocketFd(fd);

    fd = socket(AF_INET, SOCK_STREAM, -1);
    EXPECT_EQ(fd, -1);
    CloseSocketFd(fd);

    fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    EXPECT_GE(fd, 0);
    CloseSocketFd(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_FD_OUT_OF_CAP) {
    EXPECT_EQ(bind(-1, NULL, 0), -1);
    EXPECT_EQ(connect(-1, NULL, 0), -1);
    EXPECT_EQ(accept(-1, NULL, NULL), -1);
    EXPECT_EQ(listen(-1, 0), -1);
    EXPECT_EQ(send(-1, NULL, 0, 0), -1);
    EXPECT_EQ(recv(-1, NULL, 0, 0), -1);
    EXPECT_EQ(sendto(-1, NULL, 0, 0, NULL, 0), -1);
    EXPECT_EQ(recvfrom(-1, NULL, 0, 0, NULL, NULL), -1);
    EXPECT_EQ(getsockname(-1, NULL, NULL), -1);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_REMOVE_SOCKET_BY_BIND) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (g_socketMgr.table[fd] == nullptr) {
        printf("Socket fd is out of bound: fd=%d, cap=%u\n", fd, g_socketMgr.capacity);
        return;
    }
    EXPECT_NE(g_socketMgr.table[fd], nullptr);
    struct sockaddr_in socket;
    socket.sin_family = AF_INET;
    socket.sin_port = htons(1); // 需要确保不在默认的配置范围内
    socket.sin_addr.s_addr = inet_addr("127.0.0.1");
    bind(fd, (struct sockaddr*)&socket, sizeof(struct sockaddr_in));
    EXPECT_EQ(g_socketMgr.table[fd], nullptr);
    CloseSocketFd(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_SEND_RECV_PARAM_FAIL) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (g_socketMgr.table[fd] == nullptr) {
        printf("Socket fd is out of bound: fd=%d, cap=%u\n", fd, g_socketMgr.capacity);
        return;
    }
    EXPECT_EQ(send(fd, NULL, 0, 0), -1);
    EXPECT_EQ(errno, EFAULT);
    EXPECT_EQ(recv(fd, NULL, 0, 0), -1);
    EXPECT_EQ(errno, EFAULT);
    EXPECT_EQ(sendto(fd, NULL, 0, 0, NULL, 0), -1);
    EXPECT_EQ(errno, EFAULT);
    EXPECT_EQ(recvfrom(fd, NULL, 0, 0, NULL, NULL), -1);
    EXPECT_EQ(errno, EFAULT);

    uint8_t data[1];
    EXPECT_EQ(send(fd, data, 1, 0), -1);
    EXPECT_EQ(errno, EFAULT);
    EXPECT_EQ(recv(fd, data, 1, 0), -1);
    EXPECT_EQ(errno, EFAULT);
    EXPECT_EQ(sendto(fd, data, 1, 0, NULL, 0), -1);
    EXPECT_EQ(errno, EFAULT);
    EXPECT_EQ(recvfrom(fd, data, 1, 0, NULL, NULL), -1);
    EXPECT_EQ(errno, EFAULT);

    Socket *sock = g_socketMgr.table[fd];
    TcpComSocket *comsock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
    ASSERT_NE(comsock, nullptr);
    (void)memcpy_s(&comsock->sock.sock, sizeof(Socket), sock, sizeof(Socket));
    free(sock); // 释放原有的socket
    sock = NULL;
    comsock->sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    comsock->sock.sock.status = SOCKET_STATUS_CLOSED;
    g_socketMgr.table[fd] = &comsock->sock.sock;
    EXPECT_EQ(send(fd, data, 1, 0), -1);
    EXPECT_EQ(errno, EPIPE);
    EXPECT_EQ(sendto(fd, data, 1, 0, NULL, 0), -1);
    EXPECT_EQ(errno, EPIPE);
    errno = 0;
    EXPECT_EQ(recv(fd, data, 1, 0), 0);
    EXPECT_EQ(errno, 0);
    errno = 0;
    EXPECT_EQ(recvfrom(fd, data, 1, 0, NULL, NULL), 0);
    EXPECT_EQ(errno, 0);
    CloseSocketFd(fd); // 释放刚刚创建的comsock并关闭fd
}

#define CLOSEFD(fd) \
    do { \
        close(fd); \
        fd = -1; \
    } while(0)

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_GETSOCKNAME)
{
    struct sockaddr_in addr;
    socklen_t addrLen = sizeof(struct sockaddr_in);
    int fd = socket(2, 1, 0);
    EXPECT_EQ(getsockname(fd, NULL, NULL), -1);
    EXPECT_EQ(errno, EFAULT);
    EXPECT_EQ(getsockname(fd, (struct sockaddr*)&addr, NULL), -1);
    EXPECT_EQ(errno, EFAULT);
    EXPECT_EQ(getsockname(fd, NULL, &addrLen), -1);
    EXPECT_EQ(errno, EFAULT);
    CLOSEFD(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_GETSOCKNAME_ADDRLEN_ZERO)
{
    int fd = socket(2, 1, 0);
    char buffer1[1] = {0};
    socklen_t addrLen = 0;
    EXPECT_EQ(getsockname(fd, (struct sockaddr*)buffer1, &addrLen), 0);
    EXPECT_EQ(addrLen, sizeof(sockaddr_in));
    CLOSEFD(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_GETSOCKNAME_NOT_BIND)
{
    struct sockaddr_in addr = {0};
    socklen_t addrLen = sizeof(struct sockaddr_in);
    int fd = socket(2, 1, 0);
    ASSERT_NE(fd, -1);
    EXPECT_EQ(getsockname(fd, (struct sockaddr*)&addr, &addrLen), 0);
    EXPECT_EQ(addrLen, sizeof(struct sockaddr_in));
    EXPECT_EQ(addr.sin_family, AF_INET);
    EXPECT_EQ(addr.sin_port, htons(0));
    char ip1[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &addr.sin_addr, ip1, sizeof(ip1));
    EXPECT_EQ(strcmp(ip1, "0.0.0.0"), 0);
    CLOSEFD(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_AUTO_BIND)
{
    struct sockaddr_in addr = {0};
    socklen_t addrLen = sizeof(struct sockaddr_in);
    int fd = socket(2, 1, 0);
    ASSERT_NE(fd, -1);
    ASSERT_EQ(listen(fd, 0), 0);
    EXPECT_EQ(getsockname(fd, (struct sockaddr*)&addr, &addrLen), 0);
    EXPECT_EQ(addrLen, sizeof(struct sockaddr_in));
    EXPECT_EQ(addr.sin_family, AF_INET);
    char ip[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof(ip));
    EXPECT_EQ(strcmp(ip, g_hlcConfig->ip), 0);
    CLOSEFD(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_BIND_INADDR_ANY)
{
    struct sockaddr_in addr = {0};
    socklen_t addrLen = sizeof(struct sockaddr_in);
    int fd = socket(2, 1, 0);
    ASSERT_NE(fd, -1);
    struct sockaddr_in a;
    a.sin_family = AF_INET;
    a.sin_port = htons(50010);
    a.sin_addr.s_addr = INADDR_ANY;
    ASSERT_EQ(bind(fd, (struct sockaddr*)&a, sizeof(struct sockaddr_in)), 0);
    EXPECT_EQ(getsockname(fd, (struct sockaddr*)&addr, &addrLen), 0);
    EXPECT_EQ(addrLen, sizeof(struct sockaddr_in));
    EXPECT_EQ(addr.sin_family, AF_INET);
    EXPECT_EQ(addr.sin_port, htons(50010));
    char ip[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof(ip));
    EXPECT_EQ(strcmp(ip, g_hlcConfig->ip), 0);
    CLOSEFD(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_BIND_NORMAL)
{
    struct sockaddr_in addr;
    socklen_t addrLen = sizeof(struct sockaddr_in);
    int fd = socket(2, 1, 0);
    ASSERT_NE(fd, -1);
    struct sockaddr_in a;
    a.sin_family = AF_INET;
    a.sin_port = htons(50011);
    a.sin_addr.s_addr = inet_addr("127.0.0.1");
    ASSERT_EQ(bind(fd, (struct sockaddr*)&a, sizeof(struct sockaddr_in)), 0);
    EXPECT_EQ(getsockname(fd, (struct sockaddr*)&addr, &addrLen), 0);
    EXPECT_EQ(addrLen, sizeof(struct sockaddr_in));
    EXPECT_EQ(addr.sin_family, AF_INET);
    EXPECT_EQ(addr.sin_port, htons(50011));
    char ip[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof(ip));
    EXPECT_EQ(strcmp(ip, "127.0.0.1"), 0);
    CLOSEFD(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_BIND_FAILED) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(fd, -1);
    EXPECT_EQ(bind(fd, NULL, 0), -1);
    close(fd);

    fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(fd, -1);

    struct sockaddr_in6 a;
    a.sin6_family = AF_INET6;
    a.sin6_port = htons(51212);
    a.sin6_addr = in6addr_any;
    EXPECT_EQ(bind(fd, (struct sockaddr*)&a, sizeof(struct sockaddr_in6)), -1);
    close(fd);
    fd = -1;
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_poll) {
    int ret = poll(nullptr, 0, 0);
    EXPECT_EQ(ret, -1);
}

RETURN_CODE ReturnOk();
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_writev) {
    ssize_t ret = writev(-1, nullptr, 0);
    EXPECT_EQ(ret, -1);
    ret = writev(INT32_MAX, nullptr, 0);
    EXPECT_EQ(ret, -1);
    int fd = 1;
    g_socketMgr.table[fd] = nullptr;
    ret = writev(fd, nullptr, 1);
    EXPECT_EQ(ret, -1);

    Socket socket;
    g_socketMgr.table[fd] = &socket;
    ret = writev(fd, nullptr, 1);
    EXPECT_EQ(ret, -1);

    socket.type = SOCKET_TYPE_TCP_LISTEN;
    struct iovec iov[1];
    ret = writev(fd, iov, 1);
    EXPECT_EQ(ret, -1);

    socket.type = SOCKET_TYPE_UDP;
    ret = writev(fd, iov, 1);
    EXPECT_EQ(ret, -1);

    socket.type = SOCKET_TYPE_TCP_SERVER;
    Stub stub;
    stub.set(TcpWritev, ReturnOk);
    ret = writev(fd, iov, 1);
    stub.reset(TcpWritev);
    EXPECT_EQ(ret, 0);

    g_socketMgr.table[fd] = nullptr;
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_readv) {
    ssize_t ret = readv(-1, nullptr, 0);
    EXPECT_EQ(ret, -1);
    ret = readv(INT32_MAX, nullptr, 0);
    EXPECT_EQ(ret, -1);
    int fd = 1;
    g_socketMgr.table[fd] = nullptr;
    ret = readv(fd, nullptr, 1);
    EXPECT_EQ(ret, -1);

    Socket socket;
    g_socketMgr.table[fd] = &socket;
    ret = readv(fd, nullptr, 1);
    EXPECT_EQ(ret, -1);

    socket.type = SOCKET_TYPE_TCP_LISTEN;
    struct iovec iov[1];
    ret = readv(fd, iov, 1);
    EXPECT_EQ(ret, -1);

    socket.type = SOCKET_TYPE_UDP;
    ret = readv(fd, iov, 1);
    EXPECT_EQ(ret, -1);

    socket.type = SOCKET_TYPE_TCP_SERVER;
    Stub stub;
    stub.set(TcpReadv, ReturnOk);
    ret = readv(fd, iov, 1);
    stub.reset(TcpReadv);
    EXPECT_EQ(ret, 0);

    g_socketMgr.table[fd] = nullptr;
}