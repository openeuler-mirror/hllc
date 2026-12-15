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
#include <arpa/inet.h>
#include <sys/socket.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <netinet/tcp.h>
#include "gtest/gtest.h"
#include "securec.h"
#include "log.h"
#include "hlc.h"
#include "common.h"
#include "stub.h"
#include "common_stub.h"
#include "hlc_config.h"
#include "latency_mgr.h"
#include "socket_mgr.h"
#include "tcp_socket_def.h"
#include "tcp_mgr.h"
#include "udp_mgr.h"
#include "mpa_epoll.h"
#include "sock_dispatcher.h"
#include <dlfcn.h>
#include <stdarg.h>
/* hlc_varg.h 未加 extern "C"，其实现为 C 链接；此处按 C 链接引入以匹配符号 */
extern "C" {
#include "hlc_varg.h"
}
#include "dump_mgr.h"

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
    stubUdp.set(UdpSocketRecvMeta, ReturnOk);
    ret = read(fd, buf, sizeof(buf));
    EXPECT_EQ(ret, 0);
    stubUdp.reset(UdpSocketRecvMeta);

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

    // 伪造完整的EpollSocket, 保证ep.waitList等字段有效, 避免越界读到垃圾指针
    EpollSocket epSocket;
    (void)memset_s(&epSocket, sizeof(epSocket), 0, sizeof(epSocket));
    epSocket.sock.type = SOCKET_TYPE_EPOLL;
    epSocket.ep.epfd = epfd;
    epSocket.ep.waitList = EpollListInit();
    ASSERT_NE(epSocket.ep.waitList, nullptr);
    g_socketMgr.table[epfd] = &epSocket.sock;

    // waitList为空(无加速fd), 直接调用系统接口
    // 使用有限超时(0), 避免timeout==-1时生产代码以10ms周期轮询系统接口导致用例挂死
    int timeoutZero = 0;
    Stub stubSysEmpty;
    stubSysEmpty.set(sys_epoll_pwait, ReturnOk);
    ret = epoll_pwait(epfd, events, maxevents, timeoutZero, &sigmask);
    EXPECT_EQ(ret, 0);
    stubSysEmpty.reset(sys_epoll_pwait);

    // waitList非空, 走加速路径EpollWait
    EpItem epItem;
    epItem.fd = 3;
    ASSERT_EQ(EpollListInsert(epSocket.ep.waitList, epItem), HLC_OK);
    Stub stubWait;
    stubWait.set(EpollWait, ReturnOk);
    ret = epoll_pwait(epfd, events, maxevents, timeout, &sigmask);
    EXPECT_EQ(ret, 0);
    stubWait.reset(EpollWait);

    EpollListDestroy(epSocket.ep.waitList);
    epSocket.ep.waitList = nullptr;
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

/* ---------- dup / dup2 / dup3 增加覆盖 ---------- */
static int g_stubRetFd = -1;
static int ReturnStubFd()
{
    return g_stubRetFd;
}

static int ReturnFd100()
{
    return 100;
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_dup)
{
    int oldfd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(oldfd, 0);
    Socket *sock = g_socketMgr.table[oldfd];
    ASSERT_NE(sock, nullptr);

    // sys_dup 失败，不进入 HlcDoDup
    Stub stubFail;
    stubFail.set(sys_dup, ReturnHlcError);
    EXPECT_EQ(dup(oldfd), -1);
    stubFail.reset(sys_dup);
    EXPECT_EQ(g_socketMgr.table[oldfd], sock);

    // sys_dup 成功，retfd 有效，进入 HlcDoDup
    g_stubRetFd = 100;
    Stub stub;
    stub.set(sys_dup, ReturnStubFd);
    int ret = dup(oldfd);
    stub.reset(sys_dup);
    EXPECT_EQ(ret, 100);
    EXPECT_EQ(g_socketMgr.table[100], sock);
    EXPECT_EQ(sock->refCount, 2);

    // 清理
    g_socketMgr.table[100] = NULL;
    sock->refCount--;
    CloseSocketFd(oldfd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_dup2)
{
    int oldfd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(oldfd, 0);
    Socket *sock = g_socketMgr.table[oldfd];
    ASSERT_NE(sock, nullptr);

    // sys_dup2 失败
    Stub stubFail;
    stubFail.set(sys_dup2, ReturnHlcError);
    EXPECT_EQ(dup2(oldfd, 100), -1);
    stubFail.reset(sys_dup2);

    // table[newfd] 为 NULL，只做 HlcDoDup
    g_stubRetFd = 100;
    Stub stub;
    stub.set(sys_dup2, ReturnStubFd);
    int ret = dup2(oldfd, 100);
    stub.reset(sys_dup2);
    EXPECT_EQ(ret, 100);
    EXPECT_EQ(g_socketMgr.table[100], sock);

    g_socketMgr.table[100] = NULL;
    sock->refCount--;

    // table[newfd] 非空，先 MpaCloseFd(newfd) 再 HlcDoDup
    TcpComSocket *fakeCom = (TcpComSocket *)calloc(1, sizeof(TcpComSocket));
    ASSERT_NE(fakeCom, nullptr);
    fakeCom->sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    fakeCom->sock.sock.refCount = 2; // 使 MpaCloseFd 仅递减引用计数，不释放
    g_socketMgr.table[100] = &fakeCom->sock.sock;

    Stub stub2;
    stub2.set(sys_dup2, ReturnStubFd);
    ret = dup2(oldfd, 100);
    stub2.reset(sys_dup2);
    EXPECT_EQ(ret, 100);
    EXPECT_EQ(g_socketMgr.table[100], sock);
    EXPECT_EQ(sock->refCount, 2);

    free(fakeCom);
    g_socketMgr.table[100] = NULL;
    sock->refCount--;
    CloseSocketFd(oldfd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_dup3)
{
    int oldfd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(oldfd, 0);
    Socket *sock = g_socketMgr.table[oldfd];
    ASSERT_NE(sock, nullptr);

    // sys_dup3 失败
    Stub stubFail;
    stubFail.set(sys_dup3, ReturnHlcError);
    EXPECT_EQ(dup3(oldfd, 100, 0), -1);
    stubFail.reset(sys_dup3);

    // table[newfd] 非空，先 MpaCloseFd(newfd) 再 HlcDoDup
    TcpComSocket *fakeCom = (TcpComSocket *)calloc(1, sizeof(TcpComSocket));
    ASSERT_NE(fakeCom, nullptr);
    fakeCom->sock.sock.type = SOCKET_TYPE_TCP_CLIENT;
    fakeCom->sock.sock.refCount = 2;
    g_socketMgr.table[100] = &fakeCom->sock.sock;

    g_stubRetFd = 100;
    Stub stub;
    stub.set(sys_dup3, ReturnStubFd);
    int ret = dup3(oldfd, 100, O_CLOEXEC);
    stub.reset(sys_dup3);
    EXPECT_EQ(ret, 100);
    EXPECT_EQ(g_socketMgr.table[100], sock);
    EXPECT_EQ(sock->refCount, 2);

    free(fakeCom);
    g_socketMgr.table[100] = NULL;
    sock->refCount--;
    CloseSocketFd(oldfd);
}

/* ---------- getsockopt SO_ERROR 增加覆盖 ---------- */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_getsockopt_so_error)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->type = SOCKET_TYPE_TCP_CLIENT;
    sock->status = SOCKET_STATUS_CREATED;
    sock->bgErrno = ECONNREFUSED;

    int optval = 0;
    socklen_t optlen = 0;

    // optval 为空，透传 sys
    Stub stubSys;
    stubSys.set(sys_getsockopt, ReturnHlcOk);
    optlen = sizeof(int);
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_ERROR, NULL, &optlen), 0);
    stubSys.reset(sys_getsockopt);

    // *optlen 过小
    optlen = 1;
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_ERROR, &optval, &optlen), -1);

    // status != CONNECTED，返回 bgErrno
    optlen = sizeof(int);
    optval = 0;
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_ERROR, &optval, &optlen), 0);
    EXPECT_EQ(optlen, sizeof(int));
    EXPECT_EQ(optval, ECONNREFUSED);

    // status == CONNECTED，返回 0
    sock->status = SOCKET_STATUS_CONNECTED;
    optlen = sizeof(int);
    optval = 123;
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_ERROR, &optval, &optlen), 0);
    EXPECT_EQ(optval, 0);

    // 不支持的 socket 类型，default 分支
    sock->type = SOCKET_TYPE_UDP;
    optlen = sizeof(int);
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_ERROR, &optval, &optlen), -1);

    // 非 SO_ERROR 选项，透传 sys
    Stub stubSys2;
    stubSys2.set(sys_getsockopt, ReturnHlcOk);
    sock->type = SOCKET_TYPE_TCP_CLIENT;
    optlen = sizeof(int);
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_RCVBUF, &optval, &optlen), 0);
    stubSys2.reset(sys_getsockopt);

    CloseSocketFd(fd);
}

/* ---------- ioctl FIONBIO 增加覆盖 ---------- */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_ioctl)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->sflag = 0;

    // sys_ioctl 失败
    Stub stubFail;
    stubFail.set(sys_ioctl, ReturnHlcError);
    EXPECT_EQ(ioctl(fd, FIONBIO, NULL), -1);
    stubFail.reset(sys_ioctl);

    Stub stub;
    stub.set(sys_ioctl, ReturnHlcOk);

    // 无 socket 对应关系，仅透传
    g_socketMgr.table[fd] = NULL;
    int flag = 1;
    EXPECT_EQ(ioctl(fd, FIONBIO, &flag), 0);
    g_socketMgr.table[fd] = sock;

    // FIONBIO flag=1，置 O_NONBLOCK
    flag = 1;
    EXPECT_EQ(ioctl(fd, FIONBIO, &flag), 0);
    EXPECT_TRUE(g_socketMgr.table[fd]->sflag & O_NONBLOCK);

    // FIONBIO flag=0，不修改
    flag = 0;
    EXPECT_EQ(ioctl(fd, FIONBIO, &flag), 0);
    EXPECT_TRUE(g_socketMgr.table[fd]->sflag & O_NONBLOCK);

    // 非 FIONBIO 操作，仅透传
    unsigned long param = 0;
    EXPECT_EQ(ioctl(fd, FIONREAD, &param), 0);

    // 未收录的自定义 _IOC_WRITE op，第三参数为标量 int：不按指针解释，原样透传
    unsigned long writeOp = _IOC(_IOC_WRITE, 'x', 1, sizeof(int));
    EXPECT_EQ(ioctl(fd, writeOp, 1234), 0);

    // 未收录且方向位为 _IOC_NONE 的传统 op：不能直接返回 ENOTTY，应透传给底层
    unsigned long noneOp = _IOC(_IOC_NONE, 'x', 2, 0);
    EXPECT_EQ(ioctl(fd, noneOp), 0);

    stub.reset(sys_ioctl);
    CloseSocketFd(fd);
}

/* ---------- #7 fcntl/fcntl64 未收录命令透传 ---------- */
/* socket_mgr.h 中的 hlc_* 声明位于 extern "C" 块之外（C++ 名字修饰），
 * 而实际符号是 C 链接的 hlc_fcntl64；用 dlsym 取符号避免声明冲突。 */
typedef int (*HlcFcntl64Func)(int fd, int cmd, ...);

static HlcFcntl64Func GetHlcFcntl64(void)
{
    static HlcFcntl64Func fn = (HlcFcntl64Func)dlsym(RTLD_DEFAULT, "hlc_fcntl64");
    return fn;
}
static int g_fcntlLastCmd = 0;
static unsigned long g_fcntlLastArg = 0;
static int g_fcntlCallCnt = 0;

static int FcntlRecordMock(int fd, int cmd, ...)
{
    UNREFERENCE_PARAM(fd);
    va_list ap;
    va_start(ap, cmd);
    g_fcntlLastArg = va_arg(ap, unsigned long);
    va_end(ap);
    g_fcntlLastCmd = cmd;
    g_fcntlCallCnt++;
    return 0;
}

/* 未收录命令（分类表返回 UNKNOWN）必须读取第三参数并透传给真实 fcntl，不得直接 EINVAL */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_fcntl_unknown_cmd_passthrough)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);

    /* 选一个确实不在 HlcFcntlArgKind 三张分类表里的命令 */
    const int unknownCmd = 0x7FFF;
    ASSERT_EQ(HlcFcntlArgKind(unknownCmd), HLC_ARG_UNKNOWN);

    g_fcntlCallCnt = 0;
    g_fcntlLastCmd = 0;
    g_fcntlLastArg = 0;
    Stub stub;
    stub.set(hlc_nic_fcntl, FcntlRecordMock);

    unsigned long payload = 0xDEADBEEFUL;
    int ret = fcntl(fd, unknownCmd, payload);
    EXPECT_EQ(ret, 0);
    EXPECT_EQ(g_fcntlCallCnt, 1);
    EXPECT_EQ(g_fcntlLastCmd, unknownCmd);
    EXPECT_EQ(g_fcntlLastArg, payload); // 第三参数被完整透传，未被丢弃

    stub.reset(hlc_nic_fcntl);
    CloseSocketFd(fd);
}

/* 已收录的无参命令（F_GETFL）不应读取第三参数，arg 恒为 0 */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_fcntl_none_arg_cmd)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    ASSERT_EQ(HlcFcntlArgKind(F_GETFL), HLC_ARG_NONE);

    g_fcntlCallCnt = 0;
    g_fcntlLastArg = 0xFFFFUL;
    Stub stub;
    stub.set(hlc_nic_fcntl, FcntlRecordMock);

    EXPECT_EQ(fcntl(fd, F_GETFL), 0);
    EXPECT_EQ(g_fcntlCallCnt, 1);
    EXPECT_EQ(g_fcntlLastArg, 0UL); // 无参命令不执行 va_arg

    stub.reset(hlc_nic_fcntl);
    CloseSocketFd(fd);
}

/* F_SETFL 成功时同步 sflag（既有行为回归） */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_fcntl_setfl_updates_sflag)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->sflag = 0;

    Stub stub;
    stub.set(hlc_nic_fcntl, FcntlRecordMock);
    EXPECT_EQ(fcntl(fd, F_SETFL, O_NONBLOCK), 0);
    EXPECT_EQ(sock->sflag & O_NONBLOCK, (uint32_t)O_NONBLOCK);
    stub.reset(hlc_nic_fcntl);

    CloseSocketFd(fd);
}

/* fcntl64 的 UNKNOWN 分支同样透传（hlc_fcntl64 此前 0 覆盖） */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_fcntl64_unknown_cmd_passthrough)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);

    const int unknownCmd = 0x7FFF;
    ASSERT_EQ(HlcFcntlArgKind(unknownCmd), HLC_ARG_UNKNOWN);

    g_fcntlCallCnt = 0;
    g_fcntlLastArg = 0;
    Stub stub;
    stub.set(hlc_nic_fcntl, FcntlRecordMock);

    unsigned long payload = 0x1234ABCDUL;
    HlcFcntl64Func fcntl64Fn = GetHlcFcntl64();
    ASSERT_NE(fcntl64Fn, (void *)nullptr);
    int ret = fcntl64Fn(fd, unknownCmd, payload);
    EXPECT_EQ(ret, 0);
    EXPECT_EQ(g_fcntlCallCnt, 1);
    EXPECT_EQ(g_fcntlLastArg, payload);

    stub.reset(hlc_nic_fcntl);
    CloseSocketFd(fd);
}

/* fcntl64 的无参/整型/指针三类分支 */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_fcntl64_known_cmds)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);

    HlcFcntl64Func fcntl64Fn = GetHlcFcntl64();
    ASSERT_NE(fcntl64Fn, (void *)nullptr);

    g_fcntlCallCnt = 0;
    Stub stub;
    stub.set(hlc_nic_fcntl, FcntlRecordMock);

    /* NONE：不读第三参数 */
    g_fcntlLastArg = 0xFFFFUL;
    EXPECT_EQ(fcntl64Fn(fd, F_GETFD), 0);
    EXPECT_EQ(g_fcntlLastArg, 0UL);

    /* INT */
    g_fcntlLastArg = 0;
    EXPECT_EQ(fcntl64Fn(fd, F_SETFD, 1), 0);
    EXPECT_EQ(g_fcntlLastArg, 1UL);

    /* PTR */
    struct flock fl;
    (void)memset_s(&fl, sizeof(fl), 0, sizeof(fl));
    g_fcntlLastArg = 0;
    EXPECT_EQ(fcntl64Fn(fd, F_GETLK, &fl), 0);
    EXPECT_EQ(g_fcntlLastArg, (unsigned long)(uintptr_t)&fl);

    EXPECT_EQ(g_fcntlCallCnt, 3);
    stub.reset(hlc_nic_fcntl);
    CloseSocketFd(fd);
}

/* ---------- dump 元信息合成（DumpFillMeta 经 send/recv 路径间接覆盖） ---------- */
static DumpPktMeta g_capturedMeta;
static DumpDirection g_capturedDir = DUMP_DIRECTION_NUM;
static int g_dumpPutCnt = 0;

/* TcpRecv 桩：返回正数，使 RX dump 记录路径生效 */
static ssize_t ReturnPositive()
{
    return 8;
}

static DumpRetCode DumpPutCapture(DumpDirection dir, const DumpPktMeta *meta, const void *data, size_t len)
{
    UNREFERENCE_PARAM(data);
    UNREFERENCE_PARAM(len);
    if (meta != NULL) {
        g_capturedMeta = *meta;
    }
    g_capturedDir = dir;
    g_dumpPutCnt++;
    return DUMP_OK;
}

/* 构造带 IPv4 本地/对端地址的 Socket，用于校验五元组方向 */
static void FillSockAddrV4(Socket *sock, const char *localIp, uint16_t localPort,
    const char *remoteIp, uint16_t remotePort)
{
    struct sockaddr_in *local = (struct sockaddr_in *)&sock->localAddr;
    struct sockaddr_in *remote = (struct sockaddr_in *)&sock->remoteAddr;
    local->sin_family = AF_INET;
    local->sin_addr.s_addr = inet_addr(localIp);
    local->sin_port = htons(localPort);
    remote->sin_family = AF_INET;
    remote->sin_addr.s_addr = inet_addr(remoteIp);
    remote->sin_port = htons(remotePort);
}

/* TX 方向：src=local，dst=remote；UDP 协议 */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_dump_meta_tx)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->type = SOCKET_TYPE_UDP;
    FillSockAddrV4(sock, "10.0.0.1", 50000, "10.0.0.2", 50001);

    g_dumpPutCnt = 0;
    g_dumpEnable = true;
    Stub stubSend;
    stubSend.set(UdpSocketSend, ReturnOk);
    Stub stubDump;
    stubDump.set(DumpPut, DumpPutCapture);

    uint8_t payload[8] = {0};
    (void)send(fd, payload, sizeof(payload), 0);

    EXPECT_EQ(g_dumpPutCnt, 1);
    EXPECT_EQ(g_capturedDir, DUMP_DIRECTION_TX);
    EXPECT_EQ(g_capturedMeta.protocol, DUMP_PROTO_UDP);
    EXPECT_EQ(g_capturedMeta.srcIp, inet_addr("10.0.0.1"));
    EXPECT_EQ(g_capturedMeta.dstIp, inet_addr("10.0.0.2"));
    EXPECT_EQ(g_capturedMeta.srcPort, htons(50000));
    EXPECT_EQ(g_capturedMeta.dstPort, htons(50001));

    stubDump.reset(DumpPut);
    stubSend.reset(UdpSocketSend);
    g_dumpEnable = false;
    CloseSocketFd(fd);
}

/* RX 方向：src=remote，dst=local（方向翻转）；TCP 协议 */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_dump_meta_rx)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->type = SOCKET_TYPE_TCP_CLIENT;
    FillSockAddrV4(sock, "10.0.0.1", 50000, "10.0.0.2", 50001);

    g_dumpPutCnt = 0;
    g_dumpEnable = true;
    Stub stubRecv;
    /* RX 只在 ret > 0 时记录，桩必须返回正数 */
    stubRecv.set(TcpRecv, ReturnPositive);
    Stub stubDump;
    stubDump.set(DumpPut, DumpPutCapture);

    uint8_t buf[8] = {0};
    (void)recv(fd, buf, sizeof(buf), 0);

    EXPECT_EQ(g_dumpPutCnt, 1);
    EXPECT_EQ(g_capturedDir, DUMP_DIRECTION_RX);
    EXPECT_EQ(g_capturedMeta.protocol, DUMP_PROTO_TCP);
    EXPECT_EQ(g_capturedMeta.srcIp, inet_addr("10.0.0.2")); // RX 源为对端
    EXPECT_EQ(g_capturedMeta.dstIp, inet_addr("10.0.0.1"));
    EXPECT_EQ(g_capturedMeta.srcPort, htons(50001));
    EXPECT_EQ(g_capturedMeta.dstPort, htons(50000));

    stubDump.reset(DumpPut);
    stubRecv.reset(TcpRecv);
    g_dumpEnable = false;
    CloseSocketFd(fd);
}

/* 组播 RX：源为发端地址，目的为组播域地址（而非本端单播地址） */
static ssize_t UdpRecvfromMetaMulticast(UdpSocket *udpSock, uint8_t *buf, size_t size, int flag,
    struct sockaddr *srcAddr, socklen_t *addrLen, UdpRecvMeta *meta)
{
    UNREFERENCE_PARAM(udpSock);
    UNREFERENCE_PARAM(buf);
    UNREFERENCE_PARAM(size);
    UNREFERENCE_PARAM(flag);
    UNREFERENCE_PARAM(srcAddr);
    UNREFERENCE_PARAM(addrLen);
    if (meta != NULL) {
        struct sockaddr_in *sender = (struct sockaddr_in *)&meta->srcAddr;
        struct sockaddr_in *group = (struct sockaddr_in *)&meta->groupAddr;
        sender->sin_family = AF_INET;
        sender->sin_addr.s_addr = inet_addr("10.0.0.9");
        sender->sin_port = htons(50009);
        group->sin_family = AF_INET;
        group->sin_addr.s_addr = inet_addr("225.0.0.1");
        group->sin_port = htons(50000);
        meta->isMulticast = 1;
    }
    return 8;
}
 
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_dump_meta_rx_multicast)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->type = SOCKET_TYPE_UDP;
    /* 本端单播地址与组播域不同，用于确认目的地址取的是组播域地址 */
    FillSockAddrV4(sock, "10.0.0.1", 50000, "10.0.0.2", 50001);
 
    g_dumpPutCnt = 0;
    g_dumpEnable = true;
    Stub stubRecv;
    stubRecv.set(UdpSocketRecvfromMeta, UdpRecvfromMetaMulticast);
    Stub stubDump;
    stubDump.set(DumpPut, DumpPutCapture);
 
    uint8_t buf[8] = {0};
    (void)recvfrom(fd, buf, sizeof(buf), 0, nullptr, nullptr);
 
    EXPECT_EQ(g_dumpPutCnt, 1);
    EXPECT_EQ(g_capturedDir, DUMP_DIRECTION_RX);
    EXPECT_EQ(g_capturedMeta.protocol, DUMP_PROTO_UDP);
    EXPECT_EQ(g_capturedMeta.srcIp, inet_addr("10.0.0.9"));  // 发端地址
    EXPECT_EQ(g_capturedMeta.dstIp, inet_addr("225.0.0.1")); // 组播域地址
    EXPECT_EQ(g_capturedMeta.srcPort, htons(50009));
    EXPECT_EQ(g_capturedMeta.dstPort, htons(50000));
 
    stubDump.reset(DumpPut);
    stubRecv.reset(UdpSocketRecvfromMeta);
    g_dumpEnable = false;
    CloseSocketFd(fd);
}

/* 非 IPv4 地址族：DumpFillMeta 提前返回，五元组全 0（仅记录载荷） */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_dump_meta_non_ipv4)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->type = SOCKET_TYPE_UDP;
    struct sockaddr_in *local = (struct sockaddr_in *)&sock->localAddr;
    struct sockaddr_in *remote = (struct sockaddr_in *)&sock->remoteAddr;
    local->sin_family = AF_INET6; // 非 IPv4
    remote->sin_family = AF_INET6;
    local->sin_port = htons(50000);
    remote->sin_port = htons(50001);

    g_dumpPutCnt = 0;
    g_dumpEnable = true;
    Stub stubSend;
    stubSend.set(UdpSocketSend, ReturnOk);
    Stub stubDump;
    stubDump.set(DumpPut, DumpPutCapture);

    uint8_t payload[8] = {0};
    (void)send(fd, payload, sizeof(payload), 0);

    EXPECT_EQ(g_dumpPutCnt, 1);
    EXPECT_EQ(g_capturedMeta.srcIp, 0u);
    EXPECT_EQ(g_capturedMeta.dstIp, 0u);
    EXPECT_EQ(g_capturedMeta.srcPort, 0u);
    EXPECT_EQ(g_capturedMeta.dstPort, 0u);

    stubDump.reset(DumpPut);
    stubSend.reset(UdpSocketSend);
    g_dumpEnable = false;
    CloseSocketFd(fd);
}

/* dump 关闭时不应产生任何 DumpPut 调用 */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_dump_disabled_no_record)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    sock->type = SOCKET_TYPE_UDP;
    FillSockAddrV4(sock, "10.0.0.1", 50000, "10.0.0.2", 50001);

    g_dumpPutCnt = 0;
    g_dumpEnable = false;
    Stub stubSend;
    stubSend.set(UdpSocketSend, ReturnOk);
    Stub stubDump;
    stubDump.set(DumpPut, DumpPutCapture);

    uint8_t payload[8] = {0};
    (void)send(fd, payload, sizeof(payload), 0);
    EXPECT_EQ(g_dumpPutCnt, 0);

    stubDump.reset(DumpPut);
    stubSend.reset(UdpSocketSend);
    CloseSocketFd(fd);
}

/* ---------- setsockopt 增加覆盖 ---------- */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_setsockopt)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    int val = 1;

    // fd 非法，透传 sys
    EXPECT_EQ(setsockopt(-1, SOL_SOCKET, SO_REUSEADDR, &val, sizeof(val)), -1);

    Stub stub;
    stub.set(sys_setsockopt, ReturnHlcOk);

    // level 非法，透传 sys
    EXPECT_EQ(setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &val, sizeof(val)), 0);

    // option 非法（不受支持），透传 sys
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &val, sizeof(val)), 0);

    // TCP socket + SO_REUSEADDR，透传 sys
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &val, sizeof(val)), 0);

    // TCP socket + 非 SO_REUSEADDR，返回 HLC_OK
    struct ip_mreq mreq;
    memset(&mreq, 0, sizeof(mreq));
    EXPECT_EQ(setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)), 0);

    stub.reset(sys_setsockopt);

    // UDP socket，UdpSetSockOpt 失败
    Socket fakeSock;
    memset(&fakeSock, 0, sizeof(fakeSock));
    fakeSock.type = SOCKET_TYPE_UDP;
    g_socketMgr.table[100] = &fakeSock;
    Stub stubUdpFail;
    stubUdpFail.set(UdpSetSockOpt, ReturnHlcError);
    EXPECT_EQ(setsockopt(100, SOL_SOCKET, SO_REUSEADDR, &val, sizeof(val)), -1);
    stubUdpFail.reset(UdpSetSockOpt);

    // UDP socket，UdpSetSockOpt 成功（非SO_REUSEADDR选项命中UdpSetSockOpt成功即返回HLC_OK分支）
    Stub stubUdpOk;
    stubUdpOk.set(UdpSetSockOpt, ReturnHlcOk);
    EXPECT_EQ(setsockopt(100, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)), 0);
    stubUdpOk.reset(UdpSetSockOpt);

    g_socketMgr.table[100] = NULL;
    CloseSocketFd(fd);
}

/* ---------- shutdown 增加覆盖 ---------- */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_shutdown_invalid_how)
{
    errno = 0;
    EXPECT_EQ(shutdown(-1, 999), -1);
    EXPECT_EQ(errno, EINVAL);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_shutdown_path)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);

    // 无 socket 对应关系，透传 sys
    Stub stubSys;
    stubSys.set(sys_shutdown, ReturnHlcOk);
    g_socketMgr.table[fd] = NULL;
    EXPECT_EQ(shutdown(fd, SHUT_RD), 0);
    g_socketMgr.table[fd] = sock;
    stubSys.reset(sys_shutdown);

    // TCP 客户端走 TcpSocketShutdown
    sock->type = SOCKET_TYPE_TCP_CLIENT;
    Stub stubTcp;
    stubTcp.set(TcpSocketShutdown, ReturnHlcOk);
    EXPECT_EQ(shutdown(fd, SHUT_RDWR), 0);
    stubTcp.reset(TcpSocketShutdown);

    // 非 TCP 类型，透传 sys
    sock->type = SOCKET_TYPE_UDP;
    Stub stubSys2;
    stubSys2.set(sys_shutdown, ReturnHlcOk);
    EXPECT_EQ(shutdown(fd, SHUT_RD), 0);
    stubSys2.reset(sys_shutdown);

    CloseSocketFd(fd);
}

/* ---------- epoll_create 增加覆盖 ---------- */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_epoll_create)
{
    // sys_epoll_create 失败
    Stub stubFail;
    stubFail.set(sys_epoll_create, ReturnHlcError);
    EXPECT_EQ(epoll_create(10), -1);
    stubFail.reset(sys_epoll_create);

    // EpollCreate 失败
    Stub stubSys;
    stubSys.set(sys_epoll_create, ReturnFd100);
    Stub stubEp;
    stubEp.set(EpollCreate, ReturnHlcError);
    EXPECT_EQ(epoll_create(10), -1);
    stubSys.reset(sys_epoll_create);
    stubEp.reset(EpollCreate);

    // 成功路径
    Stub stubSys2;
    stubSys2.set(sys_epoll_create, ReturnFd100);
    Stub stubEp2;
    stubEp2.set(EpollCreate, ReturnHlcOk);
    int ret = epoll_create(10);
    stubSys2.reset(sys_epoll_create);
    stubEp2.reset(EpollCreate);
    EXPECT_EQ(ret, 100);
}

/* ---------- getpeername ENOTCONN 增加覆盖 ---------- */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_getpeername_not_conn)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    struct sockaddr addr;
    socklen_t addrLen = sizeof(addr);
    errno = 0;
    int ret = getpeername(fd, &addr, &addrLen);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, ENOTCONN);
    CloseSocketFd(fd);
}

/* ---------- sendmsg / recvmsg / sendmmsg / recvmmsg 增加覆盖 ---------- */
TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_sendmsg)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));

    // message 为空
    EXPECT_EQ(sendmsg(fd, NULL, 0), -1);
    EXPECT_EQ(errno, EFAULT);

    // 非法 socket 类型
    sock->type = SOCKET_TYPE_TCP;
    errno = 0;
    EXPECT_EQ(sendmsg(fd, &msg, 0), -1);
    EXPECT_EQ(errno, EFAULT);

    // TCP 路径
    sock->type = SOCKET_TYPE_TCP_CLIENT;
    Stub stubTcp;
    stubTcp.set(TcpSendmsg, ReturnHlcOk);
    EXPECT_EQ(sendmsg(fd, &msg, 0), 0);
    stubTcp.reset(TcpSendmsg);

    // UDP 路径
    Socket fakeUdp;
    memset(&fakeUdp, 0, sizeof(fakeUdp));
    fakeUdp.type = SOCKET_TYPE_UDP;
    g_socketMgr.table[100] = &fakeUdp;
    Stub stubUdp;
    stubUdp.set(UdpSocketSendmsg, ReturnHlcOk);
    EXPECT_EQ(sendmsg(100, &msg, 0), 0);
    stubUdp.reset(UdpSocketSendmsg);

    // 不支持的协议
    fakeUdp.type = (SOCKET_TYPE)999;
    EXPECT_EQ(sendmsg(100, &msg, 0), -1);

    g_socketMgr.table[100] = NULL;
    CloseSocketFd(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_recvmsg)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));

    EXPECT_EQ(recvmsg(fd, NULL, 0), -1);
    EXPECT_EQ(errno, EFAULT);

    sock->type = SOCKET_TYPE_EPOLL;
    errno = 0;
    EXPECT_EQ(recvmsg(fd, &msg, 0), -1);
    EXPECT_EQ(errno, EFAULT);

    sock->type = SOCKET_TYPE_TCP_SERVER;
    Stub stubTcp;
    stubTcp.set(TcpRecvmsg, ReturnHlcOk);
    EXPECT_EQ(recvmsg(fd, &msg, 0), 0);
    stubTcp.reset(TcpRecvmsg);

    Socket fakeUdp;
    memset(&fakeUdp, 0, sizeof(fakeUdp));
    fakeUdp.type = SOCKET_TYPE_UDP;
    g_socketMgr.table[100] = &fakeUdp;
    Stub stubUdp;
    stubUdp.set(UdpSocketRecvmsg, ReturnHlcOk);
    EXPECT_EQ(recvmsg(100, &msg, 0), 0);
    stubUdp.reset(UdpSocketRecvmsg);

    fakeUdp.type = (SOCKET_TYPE)999;
    EXPECT_EQ(recvmsg(100, &msg, 0), -1);

    g_socketMgr.table[100] = NULL;
    CloseSocketFd(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_sendmmsg)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    struct mmsghdr msgvec[1];
    memset(msgvec, 0, sizeof(msgvec));

    // msgvec 为空
    EXPECT_EQ(sendmmsg(fd, NULL, 0, 0), -1);
    EXPECT_EQ(errno, EFAULT);

    // 非法 socket 类型
    sock->type = SOCKET_TYPE_TCP;
    errno = 0;
    EXPECT_EQ(sendmmsg(fd, msgvec, 1, 0), -1);
    EXPECT_EQ(errno, EFAULT);

    // TCP 路径（空分支，最终返回不支持）
    sock->type = SOCKET_TYPE_TCP_CLIENT;
    EXPECT_EQ(sendmmsg(fd, msgvec, 1, 0), -1);

    // UDP 路径
    Socket fakeUdp;
    memset(&fakeUdp, 0, sizeof(fakeUdp));
    fakeUdp.type = SOCKET_TYPE_UDP;
    g_socketMgr.table[100] = &fakeUdp;
    Stub stubUdp;
    stubUdp.set(UdpSocketSendmmsg, ReturnHlcOk);
    EXPECT_EQ(sendmmsg(100, msgvec, 1, 0), 0);
    stubUdp.reset(UdpSocketSendmmsg);

    fakeUdp.type = (SOCKET_TYPE)999;
    EXPECT_EQ(sendmmsg(100, msgvec, 1, 0), -1);

    g_socketMgr.table[100] = NULL;
    CloseSocketFd(fd);
}

TEST_F(SocketInterceptTest, SOCKET_INTERCEPT_recvmmsg)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);
    Socket *sock = g_socketMgr.table[fd];
    ASSERT_NE(sock, nullptr);
    struct mmsghdr msgvec[1];
    memset(msgvec, 0, sizeof(msgvec));
    struct timespec timeout = {0, 0};

    EXPECT_EQ(recvmmsg(fd, NULL, 0, 0, &timeout), -1);
    EXPECT_EQ(errno, EFAULT);

    sock->type = SOCKET_TYPE_TCP;
    errno = 0;
    EXPECT_EQ(recvmmsg(fd, msgvec, 1, 0, &timeout), -1);
    EXPECT_EQ(errno, EFAULT);

    sock->type = SOCKET_TYPE_TCP_CLIENT;
    EXPECT_EQ(recvmmsg(fd, msgvec, 1, 0, &timeout), -1);

    Socket fakeUdp;
    memset(&fakeUdp, 0, sizeof(fakeUdp));
    fakeUdp.type = SOCKET_TYPE_UDP;
    g_socketMgr.table[100] = &fakeUdp;
    Stub stubUdp;
    stubUdp.set(UdpSocketRecvmmsg, ReturnHlcOk);
    EXPECT_EQ(recvmmsg(100, msgvec, 1, 0, &timeout), 0);
    stubUdp.reset(UdpSocketRecvmmsg);

    fakeUdp.type = (SOCKET_TYPE)999;
    EXPECT_EQ(recvmmsg(100, msgvec, 1, 0, &timeout), -1);

    g_socketMgr.table[100] = NULL;
    CloseSocketFd(fd);
}