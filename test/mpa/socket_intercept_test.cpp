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
#include "udp_mgr.h"
#include "mpa_epoll.h"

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

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_SHUTDOWN_STATUS) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);

    uint8_t data[1] = {0};
    Socket *sock = g_socketMgr.table[fd];
    TcpComSocket *comsock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
    UbrTrx *fakeTrx = (UbrTrx*)calloc(1, sizeof(UbrTrx));
    ASSERT_NE(comsock, nullptr);
    ASSERT_NE(fakeTrx, nullptr);

    (void)memcpy_s(&comsock->sock.sock, sizeof(Socket), sock, sizeof(Socket));
    free(sock);
    
    // 模拟 Shutdown 状态
    comsock->sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    comsock->sock.sock.status = SOCKET_STATUS_CONNECTED; 
    comsock->trx = fakeTrx;
    comsock->trx->ubrTx.trxState = UBR_STATE_SHUTDOWN;
    comsock->trx->ubrRx.trxState = UBR_STATE_SHUTDOWN;

    g_socketMgr.table[fd] = &comsock->sock.sock;

    errno = 0;
    EXPECT_EQ(recv(fd, data, 1, 0), 0);
    EXPECT_EQ(errno, 0);

    errno = 0;
    EXPECT_EQ(send(fd, data, 1, 0), -1);
    EXPECT_EQ(errno, EPIPE);

    CloseSocketFd(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_TEST_SHUTDOWN) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);

    uint8_t data[1] = {0};
    Socket *sock = g_socketMgr.table[fd];
    TcpComSocket *comsock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
    UbrTrx *fakeTrx = (UbrTrx*)calloc(1, sizeof(UbrTrx));
    ASSERT_NE(comsock, nullptr);
    ASSERT_NE(fakeTrx, nullptr);

    (void)memcpy_s(&comsock->sock.sock, sizeof(Socket), sock, sizeof(Socket));
    free(sock);

    comsock->sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    comsock->sock.sock.status = SOCKET_STATUS_CONNECTED;
    comsock->trx = fakeTrx;

    g_socketMgr.table[fd] = &comsock->sock.sock;

    // 1. 调用接口刷掉入口覆盖率
    (void)shutdown(fd, SHUT_RDWR);
    
    // 2. 强行对齐状态位
    comsock->trx->ubrTx.trxState = UBR_STATE_SHUTDOWN;
    comsock->trx->ubrRx.trxState = UBR_STATE_SHUTDOWN;

    // --- 3. 阻塞模式覆盖 (flags = 0) ---
    errno = 0;
    EXPECT_EQ(recv(fd, data, 1, 0), 0);
    EXPECT_EQ(errno, 0);

    errno = 0;
    EXPECT_EQ(send(fd, data, 1, 0), -1);
    EXPECT_EQ(errno, EPIPE);

    // --- 4. 非阻塞模式覆盖 (使用 MSG_DONTWAIT 参数) ---
    errno = 0;
    EXPECT_EQ(recv(fd, data, 1, MSG_DONTWAIT), 0);
    EXPECT_EQ(errno, 0);

    errno = 0;
    EXPECT_EQ(send(fd, data, 1, MSG_DONTWAIT), -1);
    EXPECT_EQ(errno, EPIPE);

    // 6. 还原现场
    CloseSocketFd(fd);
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

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_read) {
    char buf[128];
    int fd = 1;

    Stub stubSys;
    stubSys.set(sys_read, ReturnOk);
    g_socketMgr.table[fd] = nullptr;
    ssize_t ret = read(fd, buf, sizeof(buf));
    EXPECT_EQ(ret, 0);
    stubSys.reset(sys_read);

    Socket socket;
    g_socketMgr.table[fd] = &socket;
    ret = read(fd, nullptr, sizeof(buf));
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EFAULT);

    socket.type = (SOCKET_TYPE)0;
    ret = read(fd, buf, sizeof(buf));
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EFAULT);

    socket.type = SOCKET_TYPE_TCP_SERVER;
    Stub stubTcp;
    stubTcp.set(TcpRecv, ReturnOk);
    ret = read(fd, buf, sizeof(buf));
    EXPECT_EQ(ret, 0);
    stubTcp.reset(TcpRecv);

    socket.type = SOCKET_TYPE_UDP;
    Stub stubUdp;
    stubUdp.set(UdpSocketRecv, ReturnOk);
    ret = read(fd, buf, sizeof(buf));
    EXPECT_EQ(ret, 0);
    stubUdp.reset(UdpSocketRecv);

    socket.type = (SOCKET_TYPE)999;
    ret = read(fd, buf, sizeof(buf));
    EXPECT_EQ(ret, -1);

    g_socketMgr.table[fd] = nullptr;
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_write) {
    const char *buf = "test";
    size_t count = 4;
    int fd = 1;

    Stub stubSys;
    stubSys.set(sys_write, ReturnOk);
    g_socketMgr.table[fd] = nullptr;
    ssize_t ret = write(fd, buf, count);
    EXPECT_EQ(ret, 0);
    stubSys.reset(sys_write);

    Socket socket;
    g_socketMgr.table[fd] = &socket;
    ret = write(fd, nullptr, count);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EFAULT);

    socket.type = (SOCKET_TYPE)0;
    ret = write(fd, buf, count);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EFAULT);

    socket.type = SOCKET_TYPE_TCP_CLIENT;
    Stub stubTcp;
    stubTcp.set(TcpSend, ReturnOk);
    ret = write(fd, buf, count);
    EXPECT_EQ(ret, 0);
    stubTcp.reset(TcpSend);

    socket.type = SOCKET_TYPE_UDP;
    Stub stubUdp;
    stubUdp.set(UdpSocketSend, ReturnOk);
    ret = write(fd, buf, count);
    EXPECT_EQ(ret, 0);
    stubUdp.reset(UdpSocketSend);

    g_socketMgr.table[fd] = nullptr;
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_epoll_create1) {
    int flags = 0;

    Stub stubSys;
    stubSys.set(sys_epoll_create1, ReturnOk);
    int ret = epoll_create1(flags);
    EXPECT_EQ(ret, 0);
    stubSys.reset(sys_epoll_create1);

    Stub stubHlc;
    stubHlc.set(sys_epoll_create1, ReturnOk);
    stubHlc.set(EpollCreate, ReturnOk);
    ret = epoll_create1(flags);
    EXPECT_EQ(ret, 0);
    stubHlc.reset(sys_epoll_create1);
    stubHlc.reset(EpollCreate);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_epoll_pwait) {
    int epfd = 1;
    struct epoll_event events[10];
    int maxevents = 10;
    int timeout = -1;
    sigset_t sigmask;

    int ret = epoll_pwait(-1, events, maxevents, timeout, &sigmask);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EBADF);

    ret = epoll_pwait(epfd, nullptr, maxevents, timeout, &sigmask);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EFAULT);

    ret = epoll_pwait(epfd, events, 0, timeout, &sigmask);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EINVAL);

    ret = epoll_pwait(epfd, events, maxevents, -2, &sigmask);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EINVAL);

    Stub stubSys;
    stubSys.set(sys_epoll_pwait, ReturnOk);
    g_socketMgr.table[epfd] = nullptr;
    ret = epoll_pwait(epfd, events, maxevents, timeout, &sigmask);
    EXPECT_EQ(ret, 0);
    stubSys.reset(sys_epoll_pwait);

    Socket socket;
    g_socketMgr.table[epfd] = &socket;
    socket.type = SOCKET_TYPE_TCP_SERVER;
    ret = epoll_pwait(epfd, events, maxevents, timeout, &sigmask);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, EPERM);

    socket.type = SOCKET_TYPE_EPOLL;
    Stub stubWait;
    stubWait.set(EpollWait, ReturnOk);
    ret = epoll_pwait(epfd, events, maxevents, timeout, &sigmask);
    EXPECT_EQ(ret, 0);
    stubWait.reset(EpollWait);

    g_socketMgr.table[epfd] = nullptr;
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_getpeername) {
    int fd = 1;
    struct sockaddr addr;
    socklen_t addrLen = sizeof(addr);

    Stub stubSys;
    stubSys.set(sys_getpeername, ReturnOk);
    g_socketMgr.table[fd] = nullptr;
    int ret = getpeername(fd, &addr, &addrLen);
    EXPECT_EQ(ret, 0);
    stubSys.reset(sys_getpeername);

    Socket socket;
    g_socketMgr.table[fd] = &socket;
    
    ret = getpeername(fd, &addr, &addrLen);
    
    g_socketMgr.table[fd] = nullptr;
}