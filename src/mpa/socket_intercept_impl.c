/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <stdbool.h>
#include "common.h"
#include "log.h"
#include "hlc_startup.h"
#include "hlc.h"
#include "latency_mgr.h"
#include "hlc_config.h"
#include "latency_mgr.h"
#include "tcp_mgr.h"
#include "udp_mgr.h"
#include "mpa_epoll.h"
#include "socket_mgr.h"
#include "mpa_select.h"

#define strong_alias(name, aliasname) \
    extern typeof (name) aliasname __attribute__ ((alias (#name), visibility("default")))

// 便于调试
#define HLC_INTERCEPT(ret, name, args) ret hlc_##name args

// 定义别名
#define HLC_MK_DECL(ret, fn, args) strong_alias(hlc_##fn, fn)
#include "declare_syscall.h.tmpl"

#define WAIT_UNLOCK_TIME_US 10

int g_supportedDomain = AF_INET; // 当前仅考虑ipv4, 且不考虑AF_LOCAL
int g_supportedType[] = {SOCK_STREAM, SOCK_DGRAM}; // SOCK_NONBLOCK
int g_supportedProtocol = 0; // 仅支持protocol为0

static int IsSupportedSocket(int domain, int type, int protocol)
{
    if (domain != g_supportedDomain) {
        return 0;
    }

    int isTypeSupported = 0;
    for (size_t i = 0; i < sizeof(g_supportedType) / sizeof(g_supportedType[0]); i++) {
        int stype = g_supportedType[i];
        int checkType = (stype | SOCK_NONBLOCK);
        int checkedType = type & checkType;
        if (checkedType == stype || checkedType == checkType) {
            isTypeSupported = 1;
            break;
        }
    }

    if (isTypeSupported == 0) {
        return 0;
    }

    if (protocol != g_supportedProtocol) {
        return 0;
    }

    return 1;
}

static inline int IsFdOutOfCapacity(int fd)
{
    return fd < 0 || fd >= (int)g_socketMgr.capacity;
}

static void FreeRealSocketPtr(Socket **sockPtr)
{
    if (sockPtr == NULL || *sockPtr == NULL) {
        // dont need to be free
        return;
    }

    Socket *sock = *sockPtr;
    switch (sock->type) {
        case SOCKET_TYPE_TCP:
            free(GET_TCP_SOCKET(sock));
            break;
        default:
            HLC_LOG_WARN("Can't run here, don't allocate 'Socket' directly.");
            free(sock);
    }

    *sockPtr = NULL;
}

#define ENSURE_HLC_INIT(sys_call, ...)                                \
do {                                                                  \
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_BASE)) {                   \
        int rc = HlcInit();                                           \
        if (rc != HLC_OK) {                                           \
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);    \
            return HLC_ERR;                                           \
        }                                                             \
    } else if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {             \
        return sys_call(__VA_ARGS__);                                 \
    }                                                                 \
} while (0)

HLC_INTERCEPT(int, socket, (int domain, int type, int protocol))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR; // 不可降级
        }
    }

    if (IsSupportedSocket(domain, type, protocol) == 0) {
        // debug: unsupported socket.
        return sys_socket(domain, type, protocol);
    }

    int fd = sys_socket(domain, type, protocol); // 创建占位符
    if (IsFdOutOfCapacity(fd)) {
        // debug: unsupported fd num.
        return fd;
    }

    Socket *sock = NULL;
    RETURN_CODE ret = HLC_OK;
    InitFdStats(fd);
    if (type & SOCK_STREAM) {
        ret = TcpSocketCreate(&sock, fd, domain, type & ~SOCK_STREAM);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Create tcp socket failed, ret=%d.", ret);
        }
    } else if (type & SOCK_DGRAM) {
        ret = UdpSocketCreate(&sock, fd, domain, 0); /* udp中flag暂时用不到，皆为非阻塞 */
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Create udp socket failed, ret=%d.", ret);
        }
    }

    if (sock == NULL) {
        sys_close(fd);
        return HLC_ERR;
    }

    InitFdStats(fd);
    g_socketMgr.table[fd] = sock;
    return fd;
}

HLC_INTERCEPT(int, bind, (int fd, __CONST_SOCKADDR_ARG addr, socklen_t len))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.\n", rc);
            return HLC_ERR; // 不可降级
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_bind(fd, addr, len);
    }

    if (addr == NULL) {
        return sys_bind(fd, addr, len);
    }

    const struct sockaddr_in *iaddr = (const struct sockaddr_in*)(addr);
    uint16_t port = ntohs(iaddr->sin_port);
    if (port < g_hlcConfig->hlcMinPort || port > g_hlcConfig->hlcMaxPort) {
        // debug: unsupported port.
        FreeRealSocketPtr(&g_socketMgr.table[fd]);
        return sys_bind(fd, addr, len);
    }

    if (iaddr->sin_family != AF_INET) {
        HLC_LOG_WARN("Unsupported addr family=%d.", iaddr->sin_family);
        return sys_bind(fd, addr, len);
    }
    // 设置localaddr.
    if (UNLIKELY(g_socketMgr.table[fd]->status >= SOCKET_STATUS_BIND)) {
        // 不允许重复bind
        errno = EINVAL;
        HLC_LOG_ERROR("Socket has been bound."); // 需要添加errno
        return HLC_ERR;
    }

    errno_t err = memcpy_s(&g_socketMgr.table[fd]->localAddr, sizeof(g_socketMgr.table[fd]->localAddr), addr, len);
    if (UNLIKELY(err != EOK)) {
        HLC_LOG_ERROR("Failed to copy addr");
        return HLC_ERR;
    }
    g_socketMgr.table[fd]->status = SOCKET_STATUS_BIND;
    g_socketMgr.table[fd]->localAddrLen = len;
    g_portMap.map[(port - g_hlcConfig->hlcMinPort)] = 1;
    return HLC_OK;
}

HLC_INTERCEPT(int, connect, (int fd, __CONST_SOCKADDR_ARG addr, socklen_t len))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_connect(fd, addr, len);
    }

    if (UNLIKELY(g_socketMgr.table[fd]->status >= SOCKET_STATUS_CONNECTED)) {
        // 不允许重复connect, connect失败以后需要closed掉重新创建
        HLC_LOG_ERROR("Socket has been connected."); // 需要添加errno
        return HLC_ERR;
    }

    const struct sockaddr_in *iaddr = (const struct sockaddr_in*)(addr);
    uint16_t port = ntohs(iaddr->sin_port);
    if (port < g_hlcConfig->hlcMinPort || port > g_hlcConfig->hlcMaxPort) {
        // debug: unsupported port.
        FreeRealSocketPtr(&g_socketMgr.table[fd]);
        return sys_connect(fd, addr, len);
    }

    Socket *sock = g_socketMgr.table[fd];
    if (sock->type == SOCKET_TYPE_UDP) {
        RETURN_CODE ret = UdpSocketConnect((UdpSocket *)sock, addr, len);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Udp Socket failed to connect.");
        }
        return ret;
    } else if (sock->type == SOCKET_TYPE_TCP) {
        return TcpSocketConnect(GET_TCP_SOCKET(g_socketMgr.table[fd]), addr, len);
    }

    HLC_LOG_ERROR("Socket type not supported yet.");
    return HLC_ERR;
}

HLC_INTERCEPT(int, listen, (int fd, int n))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_listen(fd, n);
    }

    return TcpListenSocketCreate(GET_TCP_SOCKET(g_socketMgr.table[fd]));
}

HLC_INTERCEPT(int, accept, (int fd, __SOCKADDR_ARG addr, socklen_t * addrLen))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_accept(fd, addr, addrLen);
    }

    if (g_socketMgr.table[fd]->type != SOCKET_TYPE_TCP_LISTEN) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket type, need TcoSocket only.\n");
        return HLC_ERR;
    }

    return TcpListenSocketAccept(GET_TCP_LISTEN_SOCKET(g_socketMgr.table[fd]), addr, addrLen);
}

HLC_INTERCEPT(ssize_t, sendto,
    (int fd, const void *buf, size_t n, int flags, __CONST_SOCKADDR_ARG addr, socklen_t addrLen))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_sendto(fd, buf, n, flags, addr, addrLen);
    }

    // check param
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Tcp send failed, input buf is invalid.");
        errno = EFAULT;
        return HLC_ERR;
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Send failed, socket type=%d, which is invalid.", sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpSend(GET_TCP_COM_SOCKET(sock), buf, n, flags);
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketSendTo((UdpSocket *)sock, (const uint8_t *)buf, n, flags, addr, addrLen);
    }

    HLC_LOG_ERROR("Protocal not supported yet");
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, send, (int fd, const void *buf, size_t n, int flags))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_send(fd, buf, n, flags);
    }

    // check param
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Tcp send failed, input buf is invalid.");
        errno = EFAULT;
        return HLC_ERR;
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Send failed, socket type=%d, which is invalid.", sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpSend(GET_TCP_COM_SOCKET(sock), buf, n, flags);
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketSend((UdpSocket *)sock, (const uint8_t *)buf, n, flags);
    }

    HLC_LOG_ERROR("Protocal not supported yet");
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, recvfrom,
    (int fd, void *buf, size_t n, int flags, __SOCKADDR_ARG addr, socklen_t *addrLen))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_recvfrom(fd, buf, n, flags, addr, addrLen);
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Input buf is invalid.");
        errno = EFAULT;
        return HLC_ERR;
    }

    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Socket type=%d, which is invalid.", sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        if (UNLIKELY(addr != NULL && addrLen != NULL)) { // 内核中addr异常仍会填充，可能会导致core
            // 填充地址, 按照AF_INET填充
            if (memcpy_s(addr, sizeof(struct sockaddr_in), &sock->remoteAddr, sizeof(struct sockaddr_in))) {
                HLC_LOG_ERROR("Fill recvfrom's socket addr failed.");
            }
            *addrLen = sizeof(struct sockaddr_in);
        }
        return TcpRecv(GET_TCP_COM_SOCKET(sock), buf, n, flags); // 是否要拆开打印日志
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketRecvfrom((UdpSocket *)sock, (uint8_t *)buf, n, flags, addr, addrLen);
    }

    HLC_LOG_ERROR("Protocal not supported yet");
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, recv, (int fd, void *buf, size_t n, int flags))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_recv(fd, buf, n, flags);
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Input buf is invalid.");
        errno = EFAULT;
        return HLC_ERR;
    }

    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Socket type=%d, which is invalid.", sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpRecv(GET_TCP_COM_SOCKET(sock), buf, n, flags); // 是否要拆开打印日志
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketRecv((UdpSocket *)sock, (uint8_t *)buf, n, flags);
    }

    HLC_LOG_ERROR("Protocal not supported yet");
    return HLC_ERR;
}

HLC_INTERCEPT(int, close, (int fd))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_BASE)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    } else if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        return sys_close(fd);
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) { // 需要添加epollMgr's check
        // debug: unsupported fd or socket is clearified.
        return sys_close(fd);
    }
    Socket *socket = g_socketMgr.table[fd];
    if (socket->type == SOCKET_TYPE_EPOLL) {
        EpollSocket *epSocket = (EpollSocket*)g_socketMgr.table[fd];
        // 2. 等待所有尝试获取锁的操作退出
        ATOMIC_STORE(epSocket->ep.quit, true);
        while (ATOMIC_LOAD(epSocket->ep.cnt) > 0) {
            usleep(WAIT_UNLOCK_TIME_US);
        }
        g_socketMgr.table[fd] = NULL;
        EpollListDestroy(epSocket->ep.rdllist);
        EpollListDestroy(epSocket->ep.waitList);
        FREE_PTR(epSocket);
        sys_close(fd);
        return HLC_OK;
    }

    Socket *sock = g_socketMgr.table[fd];
    if (sock->type == SOCKET_TYPE_UDP) {
        RETURN_CODE ret = UdpClose((UdpSocket *)sock);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to close udp socket.");
        }
        free(sock);
        g_socketMgr.table[fd] = NULL;
        return ret;
    }
    RETURN_CODE ret = TcpSocketClose(GET_TCP_SOCKET(sock));
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to close tcp socket.");
    }
    g_socketMgr.table[fd] = NULL;
    DestroyFdStats(fd);
    return ret;
}

HLC_INTERCEPT(int, epoll_create, (int size))
{
    ENSURE_HLC_INIT(sys_epoll_create, size);

    int sysEpollFd = sys_epoll_create(size);
    if (UNLIKELY(sysEpollFd == -1)) {
        HLC_LOG_ERROR("Epoll create system call failed. errno=%d", errno);
        return HLC_ERR;
    }

    int rc = EpollCreate(sysEpollFd);
    if (UNLIKELY(rc == HLC_ERR)) {
        HLC_LOG_ERROR("Hlc epoll create failed.");
        sys_close(sysEpollFd);
        return HLC_ERR;
    }
    return sysEpollFd;
}

HLC_INTERCEPT(int, epoll_ctl, (int epfd, int op, int fd, struct epoll_event *event))
{
    ENSURE_HLC_INIT(sys_epoll_ctl, epfd, op, fd, event);

    if (UNLIKELY(epfd < 0 || (uint32_t)epfd >= g_socketMgr.capacity)) {
        HLC_LOG_ERROR("The input epfd is invalid. epfd=%d", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    if (UNLIKELY(fd < 0 || (uint32_t)fd >= g_socketMgr.capacity)) {
        HLC_LOG_ERROR("The input fd is invalid. fd=%d", fd);
        errno = EBADF;
        return HLC_ERR;
    }
    if (UNLIKELY(event == NULL)) {
        HLC_LOG_ERROR("The input event is NULL.");
        errno = EFAULT;
        return HLC_ERR;
    }
    if (g_socketMgr.table[epfd] == NULL || g_socketMgr.table[fd] == NULL) {    // 需要操作的fd不是hlc管理的fd
        return sys_epoll_ctl(epfd, op, fd, event);
    }
    Socket *socket = g_socketMgr.table[epfd];
    if (socket->type != SOCKET_TYPE_EPOLL) {
        HLC_LOG_ERROR("This epfd is not epoll fd. epfd=%d, type=%d", epfd, socket->type);
        errno = EPERM;
        return HLC_ERR;
    }
    EpollSocket *epSocket = (EpollSocket *)socket;
    if (UNLIKELY(ATOMIC_LOAD(epSocket->ep.quit))) {
        HLC_LOG_ERROR("Epoll ctl must be quit. epfd=%d.", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    ATOMIC_ADD(epSocket->ep.cnt, 1);
    int rc = EpollCtl(epfd, op, fd, event);
    ATOMIC_SUB(epSocket->ep.cnt, 1);
    return rc;
}

HLC_INTERCEPT(int, epoll_wait, (int epfd, struct epoll_event *events, int maxevents, int timeout))
{
    ENSURE_HLC_INIT(sys_epoll_wait, epfd, events, maxevents, timeout);

    if (UNLIKELY(epfd < 0 || (uint32_t)epfd >= g_socketMgr.capacity)) {
        HLC_LOG_ERROR("The input epfd is invalid. epfd=%d", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    if (UNLIKELY(events == NULL)) {
        HLC_LOG_ERROR("The input events is NULL.");
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(maxevents <= 0)) {
        HLC_LOG_ERROR("The input maxevents is invalid. maxevents=%d", maxevents);
        errno = EINVAL;
        return HLC_ERR;
    }
    if (UNLIKELY(timeout < -1)) {
        HLC_LOG_ERROR("The input timeout is invalid. timeout=%d", timeout);
        errno = EINVAL;
        return HLC_ERR;
    }
    if (g_socketMgr.table[epfd] == NULL) {    // 需要操作的fd不是hlc管理的fd
        return sys_epoll_wait(epfd, events, maxevents, timeout);
    }
    Socket *socket = g_socketMgr.table[epfd];
    if (socket->type != SOCKET_TYPE_EPOLL) {
        HLC_LOG_ERROR("This epfd is not epoll fd. epfd=%d, type=%d", epfd, socket->type);
        errno = EPERM;
        return HLC_ERR;
    }
    EpollSocket *epSocket = (EpollSocket *)socket;
    if (UNLIKELY(ATOMIC_LOAD(epSocket->ep.quit))) {
        HLC_LOG_ERROR("Epoll wait must be quit. epfd=%d.", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    ATOMIC_ADD(epSocket->ep.cnt, 1);
    int rc = EpollWait(epfd, events, maxevents, timeout);
    ATOMIC_SUB(epSocket->ep.cnt, 1);
    return rc;
}

HLC_INTERCEPT(int, select, (int maxfd, fd_set *rdset, fd_set *wrset, fd_set *exset, struct timeval *timeout))
{
    int rc = -1;
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    }

    if (ValidateSelectArgs(maxfd, timeout, rdset, wrset, exset) != HLC_OK) {
        return HLC_ERR;
    }
    HLC_FD_SET hlcFdset = {0};
    SYS_SELECT_PARAMS selectArgs = {0};
    int readyFd = 0;
    InitSelectArgs(maxfd, rdset, wrset, exset, timeout, &selectArgs, &hlcFdset);

    // hlc select, 包括阻塞与非阻塞模式
    rc = HlcSelect(&selectArgs, &hlcFdset);
    if (rc >= 0) {
        readyFd += rc;
    } else {
        HLC_LOG_ERROR("select() error, ret=%d.", rc);
        return rc;
    }

    return readyFd;
}

HLC_INTERCEPT(int, setsockopt, (int socket, int level, int option_name,
    const void *option_value, socklen_t option_len))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR; // 不可降级
        }
    }

    if (UNLIKELY(IsFdOutOfCapacity(socket) || g_socketMgr.table[socket] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return sys_setsockopt(socket, level, option_name, option_value, option_len);
    }

    if (UNLIKELY(level != IPPROTO_IP)) {
        return sys_setsockopt(socket, level, option_name, option_value, option_len);
    }

    if (UNLIKELY(option_name != IP_DROP_MEMBERSHIP && option_name != IP_ADD_MEMBERSHIP)) {
        return sys_setsockopt(socket, level, option_name, option_value, option_len);
    }

    Socket *sock = g_socketMgr.table[socket];
    if (sock->type == SOCKET_TYPE_UDP) {
        RETURN_CODE ret = UdpSetSockOpt((UdpSocket *)sock, level, option_name, option_value, option_len);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to set udp sock opt");
            return HLC_ERR;
        }
        return HLC_OK;
    }
    return sys_setsockopt(socket, level, option_name, option_value, option_len);
}


HLC_INTERCEPT(ssize_t, writev, (int fd, const struct iovec *iov, int iovcnt))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_BASE)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    } else if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        return writev(fd, iov, iovcnt);
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return writev(fd, iov, iovcnt);
    }
    Socket *sock = g_socketMgr.table[fd];
    UbrTrx *trx = NULL;
    int flags = fcntl(fd, F_GETFL, 0);
    ssize_t ret = 0;
    if (sock->type == SOCKET_TYPE_TCP) {
        trx = ((TcpComSocket *)(sock))->trx;
        ret = Writev(trx, iov, iovcnt, flags & SOCK_NONBLOCK);
    } else {
        HLC_LOG_ERROR("Socket type not supported yet.");
    }

    return ret;
}

HLC_INTERCEPT(ssize_t, readv, (int fd, const struct iovec *iov, int iovcnt))
{
    if (UNLIKELY(g_hlcInitLevel < HLC_INIT_BASE)) {
        int rc = HlcInit();
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
            return HLC_ERR;
        }
    } else if (UNLIKELY(g_hlcInitLevel < HLC_INIT_ALL)) {
        return readv(fd, iov, iovcnt);
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return readv(fd, iov, iovcnt);
    }
    Socket *sock = g_socketMgr.table[fd];
    UbrTrx *trx = NULL;
    int flags = fcntl(fd, F_GETFL, 0);
    ssize_t ret = 0;
    if (sock->type == SOCKET_TYPE_TCP) {
        trx = ((TcpComSocket *)(sock))->trx;
        ret = Readv(trx, iov, iovcnt, flags & SOCK_NONBLOCK);
    } else {
        HLC_LOG_ERROR("Socket type not supported yet.");
    }

    return ret;
}