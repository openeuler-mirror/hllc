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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include "common.h"
#include "hlc_config.h"
#include "log.h"
#include "latency_mgr.h"
#include "socket_mgr.h"
#include "tcp_socket_def.h"
#include "ubr_trx.h"
#include "ubr_listener.h"
#include "ubr_mgr.h"
#include "statistics.h"
#include "port_mgr.h"
#include "sock_dispatcher.h"
#include "ip_utils.h"
#include "tcp_mgr.h"

#define PORT_MAX_LEN 6
#define SLEEP_TIME   10

static inline int InsertSocket(Socket *sock)
{
    if (sock->fd >= (int) g_socketMgr.capacity || sock->fd < 0) {
        return HLC_ERR;
    }
    g_socketMgr.table[sock->fd] = sock;
    return HLC_OK;
}

static char* FormatIPv4Address(const struct sockaddr *addr)
{
    if (addr == NULL) {
        HLC_LOG_ERROR("FormatIPv4Address : Address is NULL");
        return NULL;
    }
    if (addr->sa_family != AF_INET) {
        HLC_LOG_ERROR("Invalid address family: expected AF_INET(%d), got %d (%s)",
            AF_INET,
            addr->sa_family,
            (addr->sa_family == AF_INET6) ? "AF_INET6" :
            (addr->sa_family == AF_UNSPEC) ? "AF_UNSPEC" : "Unknown");
        return NULL;
    }
    const struct sockaddr_in *addrIn = (const struct sockaddr_in *)addr;

    char ipStr[INET_ADDRSTRLEN] = {0};
    uint16_t port = ntohs(addrIn->sin_port);

    if (!inet_ntop(AF_INET, &addrIn->sin_addr, ipStr, INET_ADDRSTRLEN)) {
        HLC_LOG_ERROR("inet_ntop failed for binary address: [0x%08X] (errno=%d %s)",
            addrIn->sin_addr.s_addr, errno, HLC_STRERROR(errno));
        return NULL;
    }

    char *result = calloc(1, INET_ADDRSTRLEN + PORT_MAX_LEN);
    if (result) {
        int status = snprintf_s(result, INET_ADDRSTRLEN + PORT_MAX_LEN, INET_ADDRSTRLEN + PORT_MAX_LEN - 1,
            "%s:%hu", ipStr, port);
        if (status < 0) {
            FREE_PTR(result);
            HLC_LOG_ERROR("Tcp Socket: FormatIPv4Address: snprintf_s failed.");
            return NULL;
        }
    }

    return result;
}

static RETURN_CODE TcpSocketAutoBind(TcpSocket *tcpSock)
{
    if (tcpSock->sock.status >= SOCKET_STATUS_BIND) {
        HLC_DEBUG_LOG("Socket has been bind.");
        return HLC_OK;
    }
    struct sockaddr_in addrIn = *(struct sockaddr_in *)&(tcpSock->sock.localAddr);
    addrIn.sin_port = htons(0);
    int ret = BindAddrToSocket(&tcpSock->sock, *(struct sockaddr *)&addrIn);
    if (ret != HLC_OK) {
        return HLC_ERR;
    }
    tcpSock->sock.status = SOCKET_STATUS_BIND;
    tcpSock->sock.localAddrLen = sizeof(struct sockaddr_in);
    return HLC_OK;
}

RETURN_CODE TcpListenSocketCreate(TcpSocket *tcpSock)
{
    if (tcpSock == NULL) {
        HLC_LOG_ERROR("TcpListenSocketCreate Input tcp socket is NULL.");
        return HLC_ERR;
    }

    if (tcpSock->sock.status > SOCKET_STATUS_BIND) {
        HLC_LOG_ERROR("Invalid socket state: expected BIND or CREATED(%d), current status=%d (fd=%d).",
            SOCKET_STATUS_BIND,
            tcpSock->sock.status,
            tcpSock->sock.fd);
        return HLC_ERR;
    }

    if (TcpSocketAutoBind(tcpSock) != HLC_OK) {
        HLC_LOG_ERROR("Tcp auto bind addr failed, portmap is empty.");
        return HLC_ERR;
    }

    char *listenerName = FormatIPv4Address(&tcpSock->sock.localAddr);
    if (listenerName == NULL) {
        HLC_LOG_ERROR("Failed to format bind address (fd=%d, family=%d)",
            tcpSock->sock.fd,
            tcpSock->sock.localAddr.sa_family);
        return HLC_ERR;
    }
    UbrListener *listener = UbrListenerCreate(listenerName, (const uint32_t)tcpSock->sock.fd);
    FREE_PTR(listenerName);
    if (listener == NULL) {
        HLC_LOG_ERROR("Failed to create listener on fd=%d", tcpSock->sock.fd);
        return HLC_ERR;
    }
    TcpListenSocket *tcpListenSock = (TcpListenSocket*)calloc(1, sizeof(TcpListenSocket));
    if (tcpListenSock == NULL) {
        errno = ENOMEM;
        HLC_LOG_ERROR("Failed to allocate memory for TcpListenSocket (fd=%d, errno=%d %s)",
            tcpSock->sock.fd, errno, HLC_STRERROR(errno));
        (void)UbrListenerDestroy(listener);
        return HLC_ERR;
    }
    tcpListenSock->listener = listener;
    tcpListenSock->sock = *tcpSock;
    FREE_PTR(tcpSock);
    tcpListenSock->sock.sock.type = SOCKET_TYPE_TCP_LISTEN;
    tcpListenSock->sock.sock.status = SOCKET_STATUS_LISTENED;
    RETURN_CODE rc = InsertSocket(&tcpListenSock->sock.sock);
    if (UNLIKELY(rc != HLC_OK)) {
        (void)UbrListenerDestroy(tcpListenSock->listener);
        FREE_PTR(tcpListenSock);
        return rc;
    }
    HLC_LOG_INFO("Listen success. fd = %d", tcpListenSock->sock.sock.fd);
    return HLC_OK;
}

RETURN_CODE TcpComSocketCreate(TcpSocket *tcpSock, int fd, UbrTrx *ubrTrx, SOCKET_TYPE type)
{
    TcpComSocket *tcpComSock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
    if (tcpComSock == NULL) {
        errno = ENOMEM;
        HLC_LOG_ERROR("Failed to allocate memory for TcpComSocket (fd=%d, errno=%d %s)",
            fd, errno, HLC_STRERROR(errno));
        return HLC_ERR;
    }
    ATOMIC_INIT(tcpComSock->closingCnt, 0);
    ATOMIC_INIT(tcpComSock->connThreadCnt, 0);
    ATOMIC_INIT(tcpComSock->ioInFlightCnt, 0);
    tcpComSock->sock = *tcpSock;
    tcpComSock->sock.sock.fd = fd;
    tcpComSock->trx = ubrTrx;
    tcpComSock->sock.sock.type = type;
    if (type == SOCKET_TYPE_TCP_SERVER) {
        tcpComSock->sock.sock.sflag = 0;
    }
    tcpComSock->sock.sock.refCount = 1;
    int ret = pthread_mutex_init(&tcpComSock->sock.sock.lock, NULL);
    if (ret != 0) {
        HLC_LOG_ERROR("Failed to init sock mutex (fd=%d, err=%d %s)", fd, ret, HLC_STRERROR(ret));
        FREE_PTR(tcpComSock);
        return HLC_ERR;
    }
    RETURN_CODE rc = InsertSocket(&tcpComSock->sock.sock);
    if (UNLIKELY(rc != HLC_OK)) {
        pthread_mutex_destroy(&tcpComSock->sock.sock.lock);
        FREE_PTR(tcpComSock);
        return rc;
    }
    if (ubrTrx != NULL) {
        ubrTrx->callbackArgs = &tcpComSock->sock.sock;
    }
    return HLC_OK;
}

static int AllocateSocketFd(void)
{
    int domain = AF_INET;
    int type = SOCK_STREAM;
    int protocol = 0;

    int fd = hlc_nic_socket(domain, type, protocol);
    if (fd < 0) {
        HLC_LOG_ERROR("socket() failed [domain=AF_INET type=SOCK_STREAM protocol=IPPROTO_TCP] "
            "(errno=%d %s)", errno, HLC_STRERROR(errno));
        return -1;
    }
    if ((unsigned int)fd >= g_socketMgr.capacity) {
        HLC_LOG_ERROR("FD %d exceeds socket manager capacity %u (max allowed %u), closing...",
            fd,
            g_socketMgr.capacity,
            g_socketMgr.capacity - 1);
        hlc_nic_close(fd);
        errno = EMFILE;
        return -1;
    }
    InitFdStats(fd);
    return fd;
}

static RETURN_CODE ParseIpAndPortFromShmName(char ip[INET_ADDRSTRLEN], uint16_t *port, char *shmName)
{
    // 需要确保指针非空！！！
    char *colon = strchr(shmName, ':');
    if (colon == NULL) {
        HLC_LOG_ERROR("Invalid shmName format.");
        return HLC_ERR;
    }

    size_t ipLen = (size_t)(colon - shmName);
    int ret = strncpy_s(ip, INET_ADDRSTRLEN, shmName, ipLen);
    if (ret != 0) {
        HLC_LOG_ERROR("Parse ip addr string fail, ret=%d.", ret);
        return HLC_ERR;
    }
    ip[INET_ADDRSTRLEN - 1] = '\0';

    errno = 0;
    long portVal = strtol(colon + 1, NULL, 10);
    if (errno == ERANGE || portVal <= 0 || portVal > UINT16_MAX) {
        HLC_LOG_ERROR("Parse port string fail, port number is overflow or out of range.");
        return HLC_ERR;
    }

    *port = (uint16_t)portVal;
    return HLC_OK;
}

static RETURN_CODE FillSockAddrByShmName(struct sockaddr *addr, socklen_t *addrLen, char *shmName)
{
    if (addr == NULL || addrLen == NULL || shmName == NULL) {
        HLC_LOG_ERROR("Invalid pointer, which is null.");
        return HLC_ERR;
    }

    // parse ip and port from ubr
    char ip[INET_ADDRSTRLEN];
    uint16_t port = 0;
    RETURN_CODE ret = ParseIpAndPortFromShmName(ip, &port, shmName);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Parse ip and port from shmname fail.");
        return HLC_ERR;
    }

    struct sockaddr_in *realAddr = (struct sockaddr_in *)addr; // 二者总大小是对齐的，正常要求用户传入sockaddr_in
    if (inet_pton(AF_INET, ip, &realAddr->sin_addr.s_addr) != 1) {
        HLC_LOG_ERROR("Invalid ip address.");
        return HLC_ERR;
    }

    realAddr->sin_family = AF_INET;
    realAddr->sin_port = htons(port);
    *addrLen = sizeof(struct sockaddr_in);
    return HLC_OK;
}

static void FillAcceptSockAddr(struct sockaddr *addr, socklen_t *addrLen, TcpSocket *tcpSock,
    UbrTrx *ubrTrxPtr)
{
    size_t addrSize = sizeof(struct sockaddr);
    size_t copySize = 0;
    if (addr != NULL && addrLen != NULL) { // 非空才需要填充，与内核实现不一致
        copySize = (*addrLen < addrSize) ? *addrLen : addrSize;
        if (copySize > 0 &&
            memcpy_s(addr, *addrLen, &tcpSock->sock.remoteAddr, copySize) != EOK) {
            HLC_LOG_ERROR("Failed to fill sockaddr.");
        }
        *addrLen = (socklen_t)addrSize;

        if (copySize >= sizeof(struct sockaddr_in) &&
            memcmp(&((const struct sockaddr_in *)addr)->sin_addr,
            &((const struct sockaddr_in *)&tcpSock->sock.localAddr)->sin_addr,
            sizeof(((const struct sockaddr_in *)addr)->sin_addr)) == 0) {
            ubrTrxPtr->isLocal = 1;
        }
    }
}

int TcpListenSocketAccept(TcpListenSocket *tcpListenSock, struct sockaddr *addr, socklen_t *addrLen)
{
    TcpSocket *tcpSock = &(tcpListenSock->sock);
    if (tcpSock->sock.status != SOCKET_STATUS_LISTENED) {
        HLC_LOG_ERROR("Invalid socket state: expected LISTENED(%d), current=%d (fd=%d).",
            SOCKET_STATUS_LISTENED,
            tcpSock->sock.status,
            tcpSock->sock.fd);
        return -1;
    }
    int fd = AllocateSocketFd();
    if (fd == -1) {
        HLC_LOG_ERROR("Failed to allocate new socket (parent_fd=%d, errno=%d %s)",
            tcpSock->sock.fd, errno, HLC_STRERROR(errno));
        return -1;
    }

    UbrTrx *ubrTrxPtr = NULL;
    while (1) {
        if (tcpSock->sock.status >= SOCKET_STATUS_CLOSING || tcpListenSock->listener == NULL) {
            HLC_LOG_INFO("Listen socket is closing or listener is destroyed (fd=%d, status=%d).",
                tcpSock->sock.fd, tcpSock->sock.status);
            errno = EBADF;
            DestroyFdStats(fd);
            hlc_nic_close(fd);
            return -1;
        }
        int status = UbrListenerAccept(tcpListenSock->listener, (uint32_t)fd, &ubrTrxPtr, TCP_TRX);
        if (status == HLC_RETRY) {
            if (tcpSock->sock.sflag & SOCK_NONBLOCK) {
                errno = EAGAIN;
                hlc_nic_close(fd);
                return -1;
            } else {
                usleep(SLEEP_TIME);
                continue;
            }
        }
        if (status != HLC_OK || ubrTrxPtr == NULL) {
            errno = (status == HLC_ERR_TIMEOUT) ? ETIMEDOUT : ECONNABORTED;
            HLC_LOG_ERROR("Accept failed with status=%d (system_errno=%d %s), parent_fd=%d, new_fd=%d.",
                status, errno, HLC_STRERROR(errno), tcpSock->sock.fd, fd);
            hlc_nic_close(fd);
            return -1;
        }
        if (TcpComSocketCreate(tcpSock, fd, ubrTrxPtr, SOCKET_TYPE_TCP_SERVER) != HLC_OK) {
            HLC_LOG_ERROR("Accept failed to create new socket (fd=%d, errno=%d %s)",
                fd, errno, HLC_STRERROR(errno));
            hlc_nic_close(fd);
            return -1;
        }
        // 填充socket addr, 如果参数合法才填充; TcpComSocketCreate 已把新连接插入 socket 表(fd),
        // 需对表内对象填充对端地址, 而非 tcpSock(listen socket)
        TcpSocket *connSock = GET_TCP_SOCKET(g_socketMgr.table[fd]);
        if (FillSockAddrByShmName(&connSock->sock.remoteAddr, &connSock->sock.remoteAddrLen,
            ubrTrxPtr->remoteShm.name + SHM_NAME_PREFIX_LENGTH) != HLC_OK) {
            HLC_LOG_ERROR("Failed to store addr to remote addr, fd=%d.", fd);
            // 失败时统一清理已分配的fd、TcpComSocket及UbrTrx资源，避免fd与内存泄漏
            (void)MpaCloseFd(fd);
            return HLC_ERR;
        }
        // 接收侧源认证：拒绝黑名单源或白名单外的源，与 connect 侧黑白名单语义一致（CWE-862）
        if (IsInList(&connSock->sock.remoteAddr, LIST_TYPE_BLACK) ||
            !IsInList(&connSock->sock.remoteAddr, LIST_TYPE_WHITE)) {
            HLC_LOG_WARN("Accept a connection from unauthorized source, drop it (fd=%d).", fd);
            (void)MpaCloseFd(fd);
            return HLC_ERR;
        }
        // Accept成功时需要获得正确的远端地址,并完成其填充, 拷贝量受限于应用声明的缓冲容量
        FillAcceptSockAddr(addr, addrLen, connSock, ubrTrxPtr);

        g_socketMgr.table[fd]->status = SOCKET_STATUS_CONNECTED;
        return fd;
    }
}

typedef struct {
    TcpComSocket* tcpComSock;
    struct sockaddr_storage addr;
    socklen_t addrLen;
    int fd;
} ConnectThreadArg;

static int InitThreadAffinity(pthread_attr_t *attr)
{
    if (attr == NULL) {
        return HLC_ERR;
    }
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("Config Module is not initialized.");
        return HLC_ERR;
    }

    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    for (uint32_t i = 0; i < g_hlcConfig->nonblockConnectCores.arraySize; i++) {
        uint32_t core = g_hlcConfig->nonblockConnectCores.arrayList.intArray[i];
        if (core >= CPU_SETSIZE) {
            HLC_LOG_ERROR("Invalid nonblock connect cpu core %u, out of range [0, %d), ignored.", core, CPU_SETSIZE);
            continue;
        }
        CPU_SET(core, &cpuset);
    }

    return pthread_attr_setaffinity_np(attr, sizeof(cpu_set_t), &cpuset);
}

static ConnectThreadArg* PrepareConnectThreadArg(TcpSocket *tcpSock, const struct sockaddr *addr, socklen_t addrLen)
{
    ConnectThreadArg* params = (ConnectThreadArg*)calloc(1, sizeof(ConnectThreadArg));
    if (params == NULL) {
        tcpSock->sock.bgErrno = EAGAIN;
        HLC_LOG_ERROR("Failed to allocate memory for ConnectThreadArg (fd=%d), errno=%d, errmsg=%s",
            tcpSock->sock.fd, errno, HLC_STRERROR(errno));
        return NULL;
    }
    if (UNLIKELY(memcpy_s(&params->addr, sizeof(params->addr), addr, addrLen) != 0)) {
        tcpSock->sock.bgErrno = EINVAL;
        HLC_LOG_ERROR("Failed to copy connect addr to ConnectThreadArg, fd=%d, addrLen=%u, maxLen=%zu.",
            tcpSock->sock.fd, (uint32_t)addrLen, sizeof(params->addr));
        FREE_PTR(params);
        return NULL;
    }
    params->addrLen = addrLen;
    params->tcpComSock = GET_TCP_COM_SOCKET(g_socketMgr.table[tcpSock->sock.fd]);
    params->fd = tcpSock->sock.fd;
    return params;
}

static RETURN_CODE InitThreadAttrWithAffinity(pthread_attr_t *attr, TcpSocket *tcpSock)
{
    int attrRet = pthread_attr_init(attr);
    if (UNLIKELY(attrRet != 0)) {
        tcpSock->sock.bgErrno = errno;
        HLC_LOG_ERROR("Failed to init thread attr (fd=%d), errno=%d", tcpSock->sock.fd, errno);
        return HLC_ERR;
    }

    int ret = InitThreadAffinity(attr);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Failed to init thread affinity (fd=%d), ret=%d", tcpSock->sock.fd, ret);
        pthread_attr_destroy(attr);
        return HLC_ERR;
    }
    return HLC_OK;
}

static void *ConnectThreadFunc(void* arg)
{
    ConnectThreadArg* params = (ConnectThreadArg*)arg;
    TcpComSocket* tcpComSock = params->tcpComSock;
    TcpSocket *tcpSock = &(tcpComSock->sock);

    UbrTrx *trx = NULL;
    char *listenerName = FormatIPv4Address((struct sockaddr*)&params->addr);
    char *localName = FormatIPv4Address((struct sockaddr*)&tcpSock->sock.localAddr);
    uint32_t isLocal = 0;
    if (memcmp(&((const struct sockaddr_in *)&params->addr)->sin_addr,
        &((const struct sockaddr_in *)&tcpSock->sock.localAddr)->sin_addr,
        sizeof(((const struct sockaddr_in *)&params->addr)->sin_addr)) == 0) {
        isLocal = 1;
    }
    int status = UbrTrxConnect(listenerName, localName, (uint32_t)params->fd, &trx, TCP_TRX, isLocal);
    if (status == HLC_ERR_TIMEOUT) {
        // 超时
        tcpSock->sock.bgErrno = ETIMEDOUT;
        tcpSock->sock.status = SOCKET_STATUS_CLOSED; // 失败后转终止态，避免阻塞send/recv在CONNECTING上无限等待
        HLC_LOG_ERROR("UbrTrx Connect timeout (fd=%d, status=%d, errno=%d %s)",
            tcpSock->sock.fd, status, ETIMEDOUT, HLC_STRERROR(ETIMEDOUT));
    } else if (status == UBR_ERR_ADDR_IN_USE) {
        HLC_LOG_ERROR("UbrTrx Connect failed (fd=%d, status=%d, errno=%d %s)",
            tcpSock->sock.fd, status, EADDRINUSE, HLC_STRERROR(EADDRINUSE));
        tcpSock->sock.bgErrno = EADDRINUSE;
        tcpSock->sock.status = SOCKET_STATUS_CLOSED; // 失败后转终止态，避免阻塞send/recv在CONNECTING上无限等待
    } else if (status != HLC_OK || trx == NULL) {
        HLC_LOG_ERROR("UbrTrx Connect failed (fd=%d, status=%d, errno=%d %s)",
            tcpSock->sock.fd, status, ECONNREFUSED, HLC_STRERROR(ECONNREFUSED));
        tcpSock->sock.bgErrno = ECONNREFUSED;
        tcpSock->sock.status = SOCKET_STATUS_CLOSED; // 失败后转终止态，避免阻塞send/recv在CONNECTING上无限等待
    } else {
        /* 先发布 trx/callbackArgs，再发布 CONNECTED 状态；poll 线程一旦看到 CONNECTED
         * 就能通过 tcpComSock->trx 正常判断可写，避免短暂看到 NULL 而漏报 POLLOUT。 */
        tcpComSock->trx = trx;
        trx->callbackArgs = &tcpComSock->sock.sock;
        __sync_synchronize();
        tcpSock->sock.bgErrno = 0;
        tcpSock->sock.status = SOCKET_STATUS_CONNECTED;
    }
    if (status != HLC_OK || trx == NULL) {
        // 建链失败已置终态CLOSED(见上), 再置异步建链失败标记, epoll层凭此上报EPOLLHUP通知上层
        ATOMIC_STORE(tcpSock->sock.isAsyncConnectFailed, true);
    }
    FREE_PTR(listenerName);
    FREE_PTR(localName);
    FREE_PTR(params);
    // 所有对 tcpComSock 的访问已结束，释放生命周期引用
    ATOMIC_SUB(tcpComSock->connThreadCnt, 1);
    return NULL;
}

static RETURN_CODE TcpSocketPthreadCreate(TcpSocket *tcpSockIn, const struct sockaddr *addr, socklen_t addrLen)
{
    pthread_t tid;
    ConnectThreadArg* params = NULL;

    int fd = tcpSockIn->sock.fd;
    if (TcpComSocketCreate(tcpSockIn, tcpSockIn->sock.fd, NULL, SOCKET_TYPE_TCP_CLIENT) != HLC_OK) {
            HLC_LOG_ERROR("Failed to create TcpComSocket (fd=%d, errno=%d %s)",
                tcpSockIn->sock.fd, errno, HLC_STRERROR(errno));
            tcpSockIn->sock.status = SOCKET_STATUS_CONNECTING;
            errno = EFAULT;
            return HLC_ERR;
    }
    FREE_PTR(tcpSockIn);
    TcpSocket *tcpSock = GET_TCP_SOCKET(g_socketMgr.table[fd]);
    if (addr != NULL) {
        (void)memcpy_s(&tcpSock->sock.remoteAddr, sizeof(tcpSock->sock.remoteAddr), addr, addrLen);
    }

    tcpSock->sock.status = SOCKET_STATUS_CONNECTING;
    tcpSock->sock.bgErrno = EINPROGRESS;
    errno = EINPROGRESS;

    params = PrepareConnectThreadArg(tcpSock, addr, addrLen);
    if (params == NULL) {
        // TcpComSocket已插入全局socket表，需统一清理fd与socket表项后再返回
        (void)MpaCloseFd(fd);
        return HLC_ERR;
    }

    pthread_attr_t attr;
    if (InitThreadAttrWithAffinity(&attr, tcpSock) != HLC_OK) {
        FREE_PTR(params);
        (void)MpaCloseFd(fd);
        return HLC_ERR;
    }

    // 建链线程持有 socket 生命周期引用，close 需等待其退出后再释放 fd/对象
    ATOMIC_ADD(params->tcpComSock->connThreadCnt, 1);
    int pthreadRet = pthread_create(&tid, &attr, ConnectThreadFunc, params);
    if (pthreadRet != 0) {
        HLC_LOG_ERROR("Thread creation failed (fd=%d, err=%d %s)",
            tcpSock->sock.fd, pthreadRet, HLC_STRERROR(pthreadRet));
        ATOMIC_SUB(params->tcpComSock->connThreadCnt, 1);
        pthread_attr_destroy(&attr);
        FREE_PTR(params);
        tcpSock->sock.bgErrno = EAGAIN;
        (void)MpaCloseFd(fd);
        return HLC_ERR;
    }
    pthread_detach(tid);
    pthread_attr_destroy(&attr);
    return HLC_ERR;
}

static RETURN_CODE HandleConnectStatus(TcpSocket *tcpSock)
{
    SOCKET_STATUS status = tcpSock->sock.status;
    int bgErrno = tcpSock->sock.bgErrno;
    if (status >= SOCKET_STATUS_CONNECTED) {
        HLC_LOG_ERROR("Socket already connected (fd=%d, status=%d)",
            tcpSock->sock.fd, status);
        errno = EISCONN;
        return HLC_ERR;
    }
    if (status == SOCKET_STATUS_CONNECTING) {
        HLC_DEBUG_LOG("Socket is connecting (fd=%d, status=%d)",
            tcpSock->sock.fd, status);
        errno = bgErrno ? bgErrno : EALREADY;
        return HLC_ERR;
    }
    if (status != SOCKET_STATUS_CREATED && status != SOCKET_STATUS_BIND) {
        HLC_LOG_ERROR("Invalid socket state for connect: %d (expected CREATED(%d) or BIND(%d)), fd=%d.",
            status, SOCKET_STATUS_CREATED, SOCKET_STATUS_BIND, tcpSock->sock.fd);
        errno = EBADF;
        return HLC_ERR;
    }
    if (status == SOCKET_STATUS_CREATED) {
        HLC_LOG_WARN("Socket not bound, auto-binding (fd=%d)", tcpSock->sock.fd);
        if (TcpSocketAutoBind(tcpSock) != HLC_OK) {
            HLC_LOG_ERROR("Failed to bind socket before connect (fd=%d, errno=%d %s)",
                tcpSock->sock.fd, errno, HLC_STRERROR(errno));
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

RETURN_CODE TcpSocketConnect(TcpSocket *tcpSock, const struct sockaddr *addr, socklen_t addrLen)
{
    if (HandleConnectStatus(tcpSock) != HLC_OK) {
        return HLC_ERR;
    }
    if (!(tcpSock->sock.sflag & SOCK_NONBLOCK)) {
        tcpSock->sock.status = SOCKET_STATUS_CONNECTING;
        UbrTrx *trx = NULL;
        char *listenerName = FormatIPv4Address(addr);
        char *localName = FormatIPv4Address((const struct sockaddr*)&tcpSock->sock.localAddr);
        uint32_t isLocal = 0;
        if (memcmp(&((const struct sockaddr_in *)addr)->sin_addr,
            &((const struct sockaddr_in *)&tcpSock->sock.localAddr)->sin_addr,
            sizeof(((const struct sockaddr_in *)addr)->sin_addr)) == 0) {
            isLocal = 1;
        }
        int status = UbrTrxConnect(listenerName, localName, (uint32_t)tcpSock->sock.fd, &trx, TCP_TRX, isLocal);
        FREE_PTR(listenerName);
        FREE_PTR(localName);
        if (status == HLC_ERR_TIMEOUT) {
            errno = ETIMEDOUT;
            return HLC_ERR;
        }
        if (status == UBR_ERR_ADDR_IN_USE) {
            errno = EADDRINUSE;
            return HLC_ERR;
        }
        if (status != HLC_OK || trx == NULL) {
            errno = ECONNREFUSED;
            HLC_LOG_ERROR("Connect failed with status=%d (system_errno=%d %s), fd=%d.",
                status, errno, HLC_STRERROR(errno), tcpSock->sock.fd);
            return HLC_ERR;
        }
        tcpSock->sock.status = SOCKET_STATUS_CONNECTED;
        if (TcpComSocketCreate(tcpSock, tcpSock->sock.fd, trx, SOCKET_TYPE_TCP_CLIENT) != HLC_OK) {
            HLC_LOG_ERROR("Failed to create TcpComSocket (fd=%d, errno=%d %s)",
                tcpSock->sock.fd, errno, HLC_STRERROR(errno));
            tcpSock->sock.status = SOCKET_STATUS_CONNECTING;
            // UbrTrxConnect 已成功分配 trx，失败时需关闭并释放，避免 trx 资源泄漏
            (void)UbrTrxClose(trx);
            return HLC_ERR;
        }
        // 创建成功时,拷贝; TcpComSocketCreate 内部已用 *tcpSock 拷贝并重新插入 socket 表,
        // 旧 tcpSock 已脱离表, 需对表内对象填充 remoteAddr
        TcpSocket *tableSock = GET_TCP_SOCKET(g_socketMgr.table[tcpSock->sock.fd]);
        errno_t err = memcpy_s(&tableSock->sock.remoteAddr, sizeof(tableSock->sock.remoteAddr), addr, addrLen);
        if (UNLIKELY(err != EOK)) {
            HLC_LOG_ERROR("Failed to store addr to remote addr. errno=%d, fd=%d.", err, tcpSock->sock.fd);
            FREE_PTR(tcpSock);
            return HLC_ERR;
        }
        tableSock->sock.remoteAddrLen = addrLen;
        FREE_PTR(tcpSock);
        return HLC_OK;
    }
    return TcpSocketPthreadCreate(tcpSock, addr, addrLen);
}

RETURN_CODE BeforeSocketClose(Socket* sock)
{
    if (sock == NULL) {
        return HLC_ERR;
    }
    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        TcpComSocket *tcpComSock = GET_TCP_COM_SOCKET(sock);
        ATOMIC_ADD(tcpComSock->closingCnt, 1);
    }
    sock->status = SOCKET_STATUS_CLOSING;
    sock->closeType = UBR_CALL_BACK_CLOSE;
    return HLC_OK;
}

RETURN_CODE AfterSocketClose(Socket* sock)
{
    if (sock == NULL) {
        HLC_LOG_ERROR("The peer TcpComSocket has been released.");
        return HLC_ERR;
    }

    sock->status = SOCKET_STATUS_CLOSED;
    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        TcpComSocket *tcpComSock = GET_TCP_COM_SOCKET(sock);
        ATOMIC_SUB(tcpComSock->closingCnt, 1);
    }
    return HLC_OK;
}

RETURN_CODE TcpListenSocketClose(TcpListenSocket *tcpListenSock)
{
    if (tcpListenSock->sock.sock.status == SOCKET_STATUS_CLOSING ||
        tcpListenSock->sock.sock.status == SOCKET_STATUS_CLOSED) {
        HLC_LOG_INFO("Socket already closing or closed (fd=%d, status=%d).",
            tcpListenSock->sock.sock.fd, tcpListenSock->sock.sock.status);
        return HLC_OK;
    }
    tcpListenSock->sock.sock.status = SOCKET_STATUS_CLOSING;
    tcpListenSock->sock.sock.closeType = UBR_SEND_CLOSE;
    if (tcpListenSock->listener != NULL) {
        if (UbrListenerDestroy(tcpListenSock->listener) != HLC_OK) {
            HLC_LOG_ERROR("Failed to destroy listener (fd=%d)", tcpListenSock->sock.sock.fd);
            tcpListenSock->sock.sock.status = SOCKET_STATUS_CLOSED;
            return HLC_ERR;
        }
        tcpListenSock->listener = NULL;
    }
    tcpListenSock->sock.sock.status = SOCKET_STATUS_CLOSED;
    return HLC_OK;
}

/* 等待在途 send/recv 退出：close 会 unmap trx 的 shm 并释放 fd，必须先确保没有线程
 * 还在这条连接的数据面上读写，否则会解引用已释放的映射。有界等待，超时后继续关闭。 */
static RETURN_CODE TcpWaitIoInFlight(TcpComSocket *tcpComSock, int fd)
{
    uint64_t start = GetCurNanoSeconds();
    while (ATOMIC_LOAD(tcpComSock->ioInFlightCnt) > 0) {
        if (GetCurNanoSeconds() - start >
            (uint64_t)(g_hlcConfig->disconnectTimeout + g_hlcConfig->flyingIoTimeOut) * SEC_TO_NSEC) {
            HLC_LOG_ERROR("Wait in-flight IO timeout, ioInFlightCnt=%d, fd=%d.",
                ATOMIC_LOAD(tcpComSock->ioInFlightCnt), fd);
            break;
        }
        usleep(WAIT_UNLOCK_TIME_US);
    }
    return HLC_OK;
}

static RETURN_CODE TcpComSocketClose(TcpComSocket *tcpComSock)
{
    if (tcpComSock->sock.sock.status == SOCKET_STATUS_CLOSING ||
        tcpComSock->sock.sock.status == SOCKET_STATUS_CLOSED) {
        HLC_LOG_INFO("Socket already closing or closed (fd=%d, status=%d).",
            tcpComSock->sock.sock.fd, tcpComSock->sock.sock.status);
        return HLC_OK;
    }
    tcpComSock->sock.sock.status = SOCKET_STATUS_CLOSING;
    /* 先等数据面在途 IO 退出，再关闭 trx/释放 fd。 */
    (void)TcpWaitIoInFlight(tcpComSock, tcpComSock->sock.sock.fd);
    if (tcpComSock->trx != NULL) {
        // fork 共享引用决策（UbrTrxForkCloseIsLast）：本 close 若为最后一个持有者则做完整断链
        // （UbrTrxClose：与对端握手、写 CLOSED）；否则仅本地清理（UbrTrxCloseLocal：unmap 本进程
        // SHM 引用 + 释放 trx 槽），连接由另一进程继续使用。父子两进程共享同一计数，恰有一个进程
        // （最后 close 者）做完整断链，其余只做本地清理，与二者 close 顺序无关（普通未 fork 连接
        // 计数为 0，恒判最后持有者走完整断链，保持原语义）。
        UbrTrx *trx = tcpComSock->trx;
        /* 已进入关闭/异步清理流程的 trx，其 localShm 可能正被异步线程 unmapping，不能再访问。 */
        if (trx->localShm.addr == NULL || ATOMIC_LOAD(trx->closeCnt) != MAX_CLOSE_COUNT ||
            ATOMIC_LOAD(trx->closeState) != UBR_CLOSE_FIRST) {
            HLC_LOG_INFO("Trx is already closing, skip duplicate cleanup. fd=%d", tcpComSock->sock.sock.fd);
            tcpComSock->trx = NULL;
            tcpComSock->sock.sock.status = SOCKET_STATUS_CLOSED;
            return HLC_OK;
        }
        RETURN_CODE rc;
        if (UbrTrxForkCloseIsLast(trx)) {
            tcpComSock->sock.sock.closeType = UBR_SEND_CLOSE;
            rc = UbrTrxClose(trx);
        } else {
            rc = UbrTrxCloseLocal(trx);
        }
        if (rc != HLC_OK) {
            HLC_LOG_ERROR("Failed to close UbrTrx (fd=%d)", tcpComSock->sock.sock.fd);
            tcpComSock->sock.sock.status = SOCKET_STATUS_CLOSED;
            return HLC_ERR;
        }
        tcpComSock->trx = NULL;
    }
    tcpComSock->sock.sock.status = SOCKET_STATUS_CLOSED;
    return HLC_OK;
}

static void *TcpAsyncClearCallback(void *args)
{
    TcpSocket* tcpSock = (TcpSocket *)args;
    switch (tcpSock->sock.type) {
        case SOCKET_TYPE_TCP_LISTEN:{
            TcpListenSocket *tcpListenSock = GET_TCP_LISTEN_SOCKET(&tcpSock->sock);
            FREE_PTR(tcpListenSock);
            break;
        }
        case SOCKET_TYPE_TCP_SERVER:
        case SOCKET_TYPE_TCP_CLIENT:{
            TcpComSocket *tcpComSock = GET_TCP_COM_SOCKET(&tcpSock->sock);
            FREE_PTR(tcpComSock);
            break;
        }
        default:{
            FREE_PTR(tcpSock);
        }
    }
    return NULL;
}
#ifndef UT
static RETURN_CODE TcpAddClearTimer(TcpSocket *tcpSock)
{
    if (UNLIKELY(tcpSock == NULL)) {
        HLC_LOG_ERROR("Tcp add close timer failed, the pointer is null.");
        return HLC_ERR;
    }

    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = g_hlcConfig->flyingIoTimeOut, .tv_nsec = 0}
    };
    int timerFd = TimerStart(&timeSpec, TcpAsyncClearCallback, (void*)tcpSock, NULL);
    if (UNLIKELY(timerFd == -1)) {
        HLC_LOG_ERROR("Start tcp close timer failed, tcp socket fd=%d", tcpSock->sock.fd);
        return HLC_ERR;
    }
    return HLC_OK;
}
#endif

static RETURN_CODE TcpWaitPeerCloseCallback(TcpComSocket *tcpComSock, int fd)
{
    uint64_t closeWaitStart = GetCurNanoSeconds();
    while (ATOMIC_LOAD(tcpComSock->closingCnt) > 0) {
        if (GetCurNanoSeconds() - closeWaitStart >
            (uint64_t)(g_hlcConfig->disconnectTimeout + g_hlcConfig->flyingIoTimeOut) * SEC_TO_NSEC) {
            HLC_LOG_ERROR("Wait peer close callback timeout, closingCnt=%d, fd=%d, timeout=%u s.",
                ATOMIC_LOAD(tcpComSock->closingCnt), fd, g_hlcConfig->disconnectTimeout);
            break;
        }
        usleep(WAIT_UNLOCK_TIME_US);
    }
    return HLC_OK;
}

static RETURN_CODE TcpWaitConnectThread(TcpComSocket *tcpComSock, int fd)
{
    uint64_t start = GetCurNanoSeconds();
    while (ATOMIC_LOAD(tcpComSock->connThreadCnt) > 0) {
        if (GetCurNanoSeconds() - start >
            (uint64_t)(g_hlcConfig->connectTimeout + g_hlcConfig->flyingIoTimeOut) * SEC_TO_NSEC) {
            HLC_LOG_ERROR("Wait connect thread timeout, connThreadCnt=%d, fd=%d.",
                ATOMIC_LOAD(tcpComSock->connThreadCnt), fd);
            break;
        }
        usleep(WAIT_UNLOCK_TIME_US);
    }
    return HLC_OK;
}

static RETURN_CODE TcpCloseComSocket(TcpComSocket *tcpComSock, int fd)
{
    RETURN_CODE ret = HLC_OK;
    // 先等待异步建链线程退出，避免其继续使用即将释放的 fd/对象
    if (TcpWaitConnectThread(tcpComSock, fd) != HLC_OK) {
        ret = HLC_ERR;
    }
    if (TcpComSocketClose(tcpComSock) != HLC_OK) {
        ret = HLC_ERR;
    }
    if (TcpWaitPeerCloseCallback(tcpComSock, fd) != HLC_OK) {
        ret = HLC_ERR;
    }
    return ret;
}

static RETURN_CODE TcpCloseSocketByType(TcpSocket *tcpSock, int fd)
{
    RETURN_CODE ret = HLC_OK;
    switch (tcpSock->sock.type) {
        case SOCKET_TYPE_TCP_LISTEN:{
            TcpListenSocket *tcpListenSock = GET_TCP_LISTEN_SOCKET(&tcpSock->sock);
            if (TcpListenSocketClose(tcpListenSock) != HLC_OK) {
                ret = HLC_ERR;
            }
            break;
        }
        case SOCKET_TYPE_TCP_SERVER:
        case SOCKET_TYPE_TCP_CLIENT:{
            TcpComSocket *tcpComSock = GET_TCP_COM_SOCKET(&tcpSock->sock);
            if (TcpCloseComSocket(tcpComSock, fd) != HLC_OK) {
                ret = HLC_ERR;
            }
            break;
        }
        case SOCKET_TYPE_TCP:{
            tcpSock->sock.status = SOCKET_STATUS_CLOSED;
            break;
        }
        default:{
            HLC_LOG_ERROR("Unsupported Tcp socket type for close: %d, fd=%d.", tcpSock->sock.type, tcpSock->sock.fd);
            ret = HLC_ERR;
        }
    }
    return ret;
}

// 断链
RETURN_CODE TcpSocketClose(TcpSocket *tcpSock)
{
    uint64_t start = LatencyStart();
    if (tcpSock == NULL) {
        HLC_LOG_ERROR("Tcp socket is NULL.");
        return HLC_ERR;
    }
    int fd = tcpSock->sock.fd;
    RETURN_CODE ret = TcpCloseSocketByType(tcpSock, fd);
#ifndef UT
    if (UNLIKELY(TcpAddClearTimer(tcpSock) != HLC_OK)) {
        sleep(g_hlcConfig->flyingIoTimeOut);
        TcpAsyncClearCallback(tcpSock);
    }
#else
    TcpAsyncClearCallback(tcpSock);
#endif
    LatencyEnd((uint32_t)fd, TCP_CLOSE_LATENCY, start);
    PrintfCloseDelay((uint32_t)fd, TCP_CLOSE_LATENCY);
    return ret;
}

RETURN_CODE TcpSocketShutdown(TcpSocket *tcpSock, int how)
{
    if (UNLIKELY(tcpSock == NULL)) {
        HLC_LOG_ERROR("Tcp socket shutdown failed, tcpSock is null.");
        return HLC_ERR;
    }

    TcpComSocket *tcpComSock = GET_TCP_COM_SOCKET(&tcpSock->sock);

    if (UNLIKELY(tcpComSock == NULL || tcpComSock->sock.sock.status >= SOCKET_STATUS_CLOSING)) {
        HLC_LOG_ERROR("Tcp socket shutdown failed, socket is already closing or closed, fd=%d.", tcpSock->sock.fd);
        errno = EBADF;
        return HLC_ERR;
    }

    if (UNLIKELY(tcpComSock->trx == NULL)) {
        HLC_LOG_ERROR("Tcp socket shutdown failed, trx is null, fd=%d.", tcpSock->sock.fd);
        errno = ENOTCONN;
        return HLC_ERR;
    }

    tcpComSock->sock.sock.closeType = UBR_SEND_SHUTDOWN;
    return UbrTrxShutdown(tcpComSock->trx, how);
}

// 此处不内联，均为异常场景
static RETURN_CODE WaitConnectingForSendRecv(Socket *innerSock, int isNonBlock)
{
    if (isNonBlock) { // 非阻塞模式
        errno = innerSock->bgErrno ? innerSock->bgErrno : EAGAIN; // 重试，正在建立连接
        HLC_LOG_ERROR("Tcp socket has not been connected, err=%d, fd=%d.", errno, innerSock->fd);
        return HLC_ERR;
    }
    while (innerSock->status == SOCKET_STATUS_CONNECTING) { // 等待建链完成
        usleep(1); // 暂时以usleep释放cpu
    }
    if (innerSock->status != SOCKET_STATUS_CONNECTED) {
        errno = EPIPE;
        HLC_LOG_ERROR("Socket connect failed, err=%d, fd=%d.", errno, innerSock->fd);
        return HLC_ERR;
    } else if (innerSock->bgErrno != 0) {
        errno = innerSock->bgErrno;
        HLC_LOG_ERROR("Socket connect failed, err=%d, fd=%d.", errno, innerSock->fd);
        return HLC_ERR;
    }
    return HLC_OK;
}

static inline RETURN_CODE CheckTcpConnectForSendRecv(Socket *innerSock, int isNonBlock)
{
    if (LIKELY(innerSock->status > SOCKET_STATUS_CONNECTING)) {
        return HLC_OK;
    }

    if (UNLIKELY(innerSock->status < SOCKET_STATUS_CONNECTING)) { // 错误使用情况，未建链时调用
        HLC_LOG_ERROR("Tcp connection has not been connected, fd=%d.", innerSock->fd);
        errno = ENOTCONN; // 确认是否有errno
        return HLC_ERR;
    }

    // 异常调用情况，正在建链时调用
    return WaitConnectingForSendRecv(innerSock, isNonBlock);
}

RETURN_CODE TcpSocketCreate(Socket **out, int fd, int domain, int sflag)
{
    if (out == NULL) {
        HLC_LOG_ERROR("Output socket ptr is NULL.");
        return HLC_ERR;
    }

    TcpSocket *sock = (TcpSocket*)calloc(1, sizeof(TcpSocket));
    if (sock == NULL) {
        HLC_LOG_ERROR("Allocate tcp socket failed, errno=%d.", errno);
        return HLC_ERR;
    }

    sock->sock.status = SOCKET_STATUS_CREATED;
    sock->sock.sflag = (uint32_t)sflag;
    sock->sock.type = SOCKET_TYPE_TCP;
    sock->sock.fd = fd;
    sock->sock.domain = domain;
    sock->sock.closeFlag = 0;
    ((struct sockaddr_in *)&sock->sock.localAddr)->sin_family = AF_INET;
    (void)inet_pton(AF_INET, g_hlcConfig->ip, &((struct sockaddr_in *)&sock->sock.localAddr)->sin_addr);
    ((struct sockaddr_in *)&sock->sock.localAddr)->sin_port = 0;
    *out = &(sock->sock);
    return HLC_OK;
}

static ssize_t TcpSendErrResult(TcpComSocket *sock, int fd, int isNonBlock)
{
    if (sock->trx->ubrTx.trxState >= UBR_STATE_CLOSING && sock->sock.sock.closeType == UBR_CALL_BACK_CLOSE) {
        HLC_LOG_WARN("%s, connection reset by peer, fd=%d.",
            isNonBlock ? "Non-blocking send msg is failed" : "Send msg failed", fd);
        errno = ECONNRESET;
        return HLC_ERR;
    }
    HLC_LOG_ERROR("%s, broken pipe, fd=%d.",
        isNonBlock ? "Non-blocking send msg is failed" : "Send msg failed", fd);
    errno = EPIPE;
    return HLC_ERR;
}

static ssize_t TcpSendBlock(TcpComSocket *sock, const void *buf, size_t buflen, Socket *innerSock, int savedErrno)
{
    int rc = 0;
    uint64_t sendEndNs = SockTimeoutEndNs(&innerSock->sntTimeout);
    while ((rc = UbrTrxSend(sock->trx, buf, (uint32_t)buflen)) == HLC_RETRY) {
        if (sock->trx->ubrTx.trxState == UBR_STATE_SHUTDOWN) {
            HLC_LOG_INFO("Send failed due to local SHUT_WR, return EPIPE, fd=%d.", innerSock->fd);
            errno = EPIPE;
            return HLC_ERR;
        }
        if (UNLIKELY(SockIsTimeoutExpired(sendEndNs))) {
            HLC_LOG_ERROR("Send timed out, fd=%d.", innerSock->fd);
            errno = EAGAIN;
            return HLC_ERR;
        }
    }
    if (UNLIKELY(rc == HLC_ERR)) {
        return TcpSendErrResult(sock, innerSock->fd, 0);
    }
    errno = savedErrno;
    return rc;
}

static ssize_t TcpSendImpl(TcpComSocket *sock, const void *buf, size_t buflen, int flags)
{
    if (sock->trx == NULL) {
        HLC_LOG_ERROR("Tcp connection has been closed, sock is NULL %u", errno);
        errno = EPIPE;
        return HLC_ERR;
    }
    __builtin_prefetch((void*)&(sock->trx->ubrTx.localMsgSpace), 1, 1); // 以写方式预取，访问为顺序读写
    // 不判断指针是否为空
    int lastErrno = errno;
    Socket *innerSock = &sock->sock.sock;
    int isNonBlock = IsSocketNonBlock(flags, (int)(innerSock->sflag));

    if (UNLIKELY(innerSock->status >= SOCKET_STATUS_CLOSING)) { // 错误使用情况，正在close或close后调用
        HLC_LOG_ERROR("Tcp connection has been closed normally, fd=%d.", innerSock->fd);
        errno = EPIPE;
        return HLC_ERR;
    }

    RETURN_CODE ret = CheckTcpConnectForSendRecv(innerSock, isNonBlock);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Tcp socket has not connected, fd=%d.", innerSock->fd);
        return ret;
    }

    // Non-block mode
    if (isNonBlock) {
        int rc = UbrTrxSend(sock->trx, buf, (uint32_t)buflen);
        if (UNLIKELY(rc == HLC_ERR)) {
            return TcpSendErrResult(sock, innerSock->fd, 1);
        } else if (UNLIKELY(rc == HLC_RETRY)) {
            errno = EAGAIN;
            return HLC_ERR;
        }
        return rc; // ret: sent data's byte n
    }

    // Block mode
    return TcpSendBlock(sock, buf, buflen, innerSock, lastErrno);
}

ssize_t TcpSend(TcpComSocket *sock, const void *buf, size_t buflen, int flags)
{
    if (UNLIKELY(sock == NULL)) {
        errno = EBADF;
        return HLC_ERR;
    }
    /* 先登记在途，再复查状态：close 先置 CLOSING 再等待计数归零，两边配合不会漏检。 */
    ATOMIC_ADD(sock->ioInFlightCnt, 1);
    if (UNLIKELY(sock->sock.sock.status >= SOCKET_STATUS_CLOSING)) {
        ATOMIC_SUB(sock->ioInFlightCnt, 1);
        HLC_LOG_ERROR("Tcp connection has been closed normally, fd=%d.", sock->sock.sock.fd);
        errno = EPIPE;
        return HLC_ERR;
    }
    ssize_t ret = TcpSendImpl(sock, buf, buflen, flags);
    ATOMIC_SUB(sock->ioInFlightCnt, 1);
    return ret;
}

static ssize_t TcpRecvImpl(TcpComSocket *sock, void *buf, size_t buflen, int flags)
{
    // 不判断指针是否为空
    int lastErrno = errno;
    Socket *innerSock = &sock->sock.sock;
    int isNonBlock = IsSocketNonBlock(flags, (int)(innerSock->sflag));

    if (UNLIKELY(innerSock->status >= SOCKET_STATUS_CLOSING)) { // close后调用, 链接被关闭
        HLC_LOG_ERROR("Tcp connection has been closed normally, fd=%d.", innerSock->fd);
        return 0; // 被正常关闭
    }

    RETURN_CODE ret = CheckTcpConnectForSendRecv(innerSock, isNonBlock);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Tcp socket has not connected, fd=%d.", innerSock->fd);
        return ret;
    }

    if (UNLIKELY(sock->trx->ubrRx.trxState == UBR_STATE_SHUTDOWN)) {
        // 本端主动关了读，直接返回 0
        return 0;
    }

    // SO_RCVTIMEO: 阻塞接收前设置等待截止时间, 由ubr收包等待路径判定超时; 0表示无超时
    sock->trx->ubrRx.recvEndNs = SockTimeoutEndNs(&innerSock->rcvTimeout);

    int rc = (isNonBlock == 1) ? UbrTrxRecv(sock->trx, buf, (uint32_t)buflen) :
        UbrTrxRecvBlockMode(sock->trx, (uint8_t *)buf, (uint32_t)buflen);
    if (UNLIKELY(rc == HLC_RETRY)) { // 非阻塞无数据或阻塞接收超时
        errno = EAGAIN;
        return HLC_ERR;
    }

    if (UNLIKELY(rc == HLC_ERR)) {
        if (sock->trx->ubrRx.trxState >= UBR_STATE_CLOSING && sock->sock.sock.closeType == UBR_CALL_BACK_CLOSE) {
            HLC_LOG_WARN("Recv msg is failed, connection reset by peer, fd=%d.", innerSock->fd);
            errno = ECONNRESET;
            return 0;
        }
        HLC_LOG_ERROR("Recv msg is failed, broken pipe, fd=%d.", innerSock->fd);
        errno = EPIPE;
        return HLC_ERR;
    }

    errno = lastErrno;
    return rc; // 返回发送的字节数
}

ssize_t TcpRecv(TcpComSocket *sock, void *buf, size_t buflen, int flags)
{
    if (UNLIKELY(sock == NULL)) {
        errno = EBADF;
        return HLC_ERR;
    }
    /* 先登记在途，再复查状态：close 先置 CLOSING 再等待计数归零，两边配合不会漏检。 */
    ATOMIC_ADD(sock->ioInFlightCnt, 1);
    if (UNLIKELY(sock->sock.sock.status >= SOCKET_STATUS_CLOSING)) {
        ATOMIC_SUB(sock->ioInFlightCnt, 1);
        return 0; // 被正常关闭
    }
    ssize_t ret = TcpRecvImpl(sock, buf, buflen, flags);
    ATOMIC_SUB(sock->ioInFlightCnt, 1);
    return ret;
}

ssize_t TcpWritev(TcpComSocket *sock, const struct iovec *iov, int iovcnt)
{
    if (UNLIKELY(iov == NULL || iovcnt <= 0 || iovcnt > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("Tcp writev invalid iovec, iov=%p, iovcnt=%d.", (const void *)iov, iovcnt);
        errno = (iov == NULL) ? EFAULT : EINVAL;
        return HLC_ERR;
    }
    if (sock->trx == NULL) {
        HLC_LOG_ERROR("Tcp connection has been closed, sock is NULL");
        errno = EPIPE;
        return HLC_ERR;
    }
    __builtin_prefetch((void*)&(sock->trx->ubrTx.localMsgSpace), 1, 1); // 以写方式预取，访问为顺序读写
    Socket *innerSock = &sock->sock.sock;

    if (UNLIKELY(innerSock->status >= SOCKET_STATUS_CLOSING)) { // 错误使用情况，正在close或close后调用
        HLC_LOG_ERROR("Tcp connection has been closed normally, fd=%d.", innerSock->fd);
        errno = EPIPE;
        return HLC_ERR;
    }

    int isNonBlock = innerSock->sflag & O_NONBLOCK;
    RETURN_CODE ret = CheckTcpConnectForSendRecv(innerSock, isNonBlock);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Tcp socket has not connected, fd=%d.", innerSock->fd);
        return ret;
    }

    // Non-block mode
    ssize_t rc = 0;
    if (isNonBlock) {
        rc = UbrTrxWritev(sock->trx, iov, iovcnt);
        if (UNLIKELY(rc == HLC_ERR)) {
            if (sock->trx->ubrTx.trxState >= UBR_STATE_CLOSING && sock->sock.sock.closeType == UBR_CALL_BACK_CLOSE) {
                HLC_LOG_WARN("Non-blocking writev msg is failed, connection reset by peer, fd=%d.", innerSock->fd);
                errno = ECONNRESET;
                return HLC_ERR;
            }
            HLC_LOG_ERROR("Non-blocking writev msg is failed, broken pipe, fd=%d.", innerSock->fd);
            errno = EPIPE;
            return HLC_ERR;
        } else if (UNLIKELY(rc == HLC_RETRY)) {
            errno = EAGAIN;
            return HLC_ERR;
        }
        return rc; // ret: sent data's byte n
    }

    // Block mode
    uint64_t sendEndNs = SockTimeoutEndNs(&innerSock->sntTimeout);
    while ((rc = UbrTrxWritev(sock->trx, iov, iovcnt)) == HLC_RETRY) {
        if (sock->trx->ubrTx.trxState == UBR_STATE_SHUTDOWN) {
            HLC_LOG_INFO("Send failed due to local SHUT_WR, return EPIPE, fd=%d.", innerSock->fd);
            errno = EPIPE;
            return HLC_ERR;
        }
        if (UNLIKELY(SockIsTimeoutExpired(sendEndNs))) {
            HLC_LOG_ERROR("Writev timed out, fd=%d.", innerSock->fd);
            errno = EAGAIN;
            return HLC_ERR;
        }
    }
    if (UNLIKELY(rc == HLC_ERR)) {
        if (sock->trx->ubrTx.trxState >= UBR_STATE_CLOSING && sock->sock.sock.closeType == UBR_CALL_BACK_CLOSE) {
            HLC_LOG_WARN("Writev msg is failed, connection reset by peer, fd=%d.", innerSock->fd);
            errno = ECONNRESET;
            return HLC_ERR;
        }
        HLC_LOG_ERROR("Writev msg is failed, broken pipe, fd=%d.", innerSock->fd);
        errno = EPIPE;
        return HLC_ERR;
    }

    return rc;
}

ssize_t TcpReadv(TcpComSocket *sock, const struct iovec *iov, int iovcnt)
{
    if (UNLIKELY(iov == NULL || iovcnt <= 0 || iovcnt > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("Tcp readv invalid iovec, iov=%p, iovcnt=%d.", (const void *)iov, iovcnt);
        errno = (iov == NULL) ? EFAULT : EINVAL;
        return HLC_ERR;
    }
    Socket *innerSock = &sock->sock.sock;
    if (sock->trx == NULL) {
        HLC_LOG_ERROR("Tcp connection has been closed, sock->trx is NULL");
        errno = EPIPE;
        return HLC_ERR;
    }

    if (UNLIKELY(innerSock->status >= SOCKET_STATUS_CLOSING)) { // close后调用, 链接被关闭
        HLC_LOG_ERROR("Tcp connection has been closed normally, fd=%d.", innerSock->fd);
        return 0; // 被正常关闭
    }

    int isNonBlock = innerSock->sflag & O_NONBLOCK;
    RETURN_CODE ret = CheckTcpConnectForSendRecv(innerSock, isNonBlock);
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Tcp socket has not connected, fd=%d.", innerSock->fd);
        return ret;
    }

    if (UNLIKELY(sock->trx->ubrRx.trxState == UBR_STATE_SHUTDOWN)) {
        // 本端主动关了读，直接返回 0
        return 0;
    }

    // SO_RCVTIMEO: 阻塞接收前设置等待截止时间, 由ubr收包等待路径判定超时; 0表示无超时
    sock->trx->ubrRx.recvEndNs = SockTimeoutEndNs(&innerSock->rcvTimeout);

    ssize_t rc = (bool)isNonBlock ? UbrTrxReadv(sock->trx, iov, iovcnt) :
                             UbrTrxReadvBlockMode(sock->trx, iov, iovcnt);
    if (UNLIKELY(rc == HLC_RETRY)) { // 非阻塞无数据或阻塞接收超时
        errno = EAGAIN;
        return HLC_ERR;
    }

    if (UNLIKELY(rc == HLC_ERR)) {
        if (sock->trx->ubrRx.trxState >= UBR_STATE_CLOSING && sock->sock.sock.closeType == UBR_CALL_BACK_CLOSE) {
            HLC_LOG_WARN("Readv msg is failed, connection reset by peer, fd=%d.", innerSock->fd);
            errno = ECONNRESET;
            return 0;
        }
        HLC_LOG_ERROR("Readv msg is failed, broken pipe, fd=%d.", innerSock->fd);
        errno = EPIPE;
        return HLC_ERR;
    }
    return rc; // 返回接收的字节数
}

ssize_t TcpSendmsg(TcpComSocket *sock, const struct msghdr *message, int flags)
{
    UNREFERENCE_PARAM(flags);

    if (sock == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket, sock is NULL.");
        return -1;
    }

    // msg_iovlen为size_t无符号类型，需避免“1 + msg_iovlen”在SIZE_MAX时回绕绕过检查
    if (UNLIKELY(message->msg_iovlen >= MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("The iov len exceeds the max supported length. iovlen:%lu, MAX_SUPPORTED:%d",
            (unsigned long)message->msg_iovlen, MAX_SUPPORTED_IOVEC_LEN);
        return HLC_ERR;
    }

    struct iovec iov[MAX_SUPPORTED_IOVEC_LEN] = {0};
    /* 目前该接口只适配了单一特殊场景，暂未考虑控制信息的存在
     * 后续需考虑iov[iovIndex].iov_base = msg->msg_control 的传输方式
     */
    for (size_t iovIndex = 0; iovIndex < message->msg_iovlen; iovIndex++) {
        iov[iovIndex].iov_base = message->msg_iov[iovIndex].iov_base;
        iov[iovIndex].iov_len = message->msg_iov[iovIndex].iov_len;
    }

    return TcpWritev(sock, iov, (int)message->msg_iovlen);
}

ssize_t TcpRecvmsg(TcpComSocket *sock, struct msghdr *message, int flags)
{
    UNREFERENCE_PARAM(flags);
    if (sock == NULL) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket, sock is NULL.");
        return -1;
    }

    // msg_iovlen超限时将导致栈数组iov越界写，需在拷贝前校验（避免uint32与size_t比较回绕）
    if (UNLIKELY(message->msg_iovlen >= MAX_SUPPORTED_IOVEC_LEN)) {
        errno = EINVAL;
        HLC_LOG_ERROR("The iov len exceeds the max supported length. iovlen:%lu, MAX_SUPPORTED:%d",
            (unsigned long)message->msg_iovlen, MAX_SUPPORTED_IOVEC_LEN);
        return HLC_ERR;
    }

    struct iovec iov[MAX_SUPPORTED_IOVEC_LEN] = {0};
    for (size_t iovIndex = 0; iovIndex < message->msg_iovlen; iovIndex++) {
        iov[iovIndex].iov_len = message->msg_iov[iovIndex].iov_len;
        iov[iovIndex].iov_base = message->msg_iov[iovIndex].iov_base;
    }

    return TcpReadv(sock, iov, (int)message->msg_iovlen);
}

