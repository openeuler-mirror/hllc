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
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/poll.h>
#include <stdbool.h>
#include <stdarg.h>
#include <linux/sockios.h>
#include "common.h"
#include "hlc_runtime.h"
#include "log.h"
#include "thread_lock.h"
#include "hlc_startup.h"
#include "hlc.h"
#include "ip_utils.h"
#include "latency_mgr.h"
#include "latency_mgr.h"
#include "tcp_mgr.h"
#include "udp_mgr.h"
#include "mpa_epoll.h"
#include "mpa_poll.h"
#include "socket_mgr.h"
#include "mpa_select.h"
#include "port_mgr.h"
#include "sock_dispatcher.h"
#include "dump_mgr.h"
#include "hlc_varg.h"

#define strong_alias(name, aliasname) \
    extern typeof (name) aliasname __attribute__ ((alias (#name), visibility("default")))

// 便于调试
#define HLC_INTERCEPT(ret, name, args) ret hlc_##name args

// 定义别名
#define HLC_MK_DECL(ret, fn, args) strong_alias(hlc_##fn, fn)
#include "declare_syscall.h.tmpl"


const int SUPPORTED_SOCKET_DOMAIN = AF_INET; // 当前仅考虑ipv4, 且不考虑AF_LOCAL
const int SUPPORTED_SOCKET_TYPE[] = {SOCK_STREAM, SOCK_DGRAM, SOCK_NONBLOCK, SOCK_CLOEXEC}; // SOCK_NONBLOCK
const int SUPPORTED_SOCKET_PROTOCOL[] = {IPPROTO_IP, IPPROTO_TCP, IPPROTO_UDP};

// setsockopt 支持的选项由hlc处理, 其余透传系统调用;
const int SUPPORTED_SOCKOPT_IP[] = {IP_ADD_MEMBERSHIP, IP_DROP_MEMBERSHIP, IP_MULTICAST_LOOP};
const int SUPPORTED_SOCKOPT_SOCKET[] = {SO_REUSEADDR, SO_RCVTIMEO, SO_SNDTIMEO};

static int IsSupportedSocketFields(int field, const int *supportedFieldList, size_t n)
{
    if (supportedFieldList == NULL || n == 0) {
        return 0;
    }
    int tempField = field;
    for (size_t i = 0; i < n; i++) {
        tempField &= ~supportedFieldList[i];
        if (tempField == 0) {
            break;
        }
    }

    return tempField == 0;
}

/* 从 HLC Socket 缓存（localAddr/remoteAddr）与调用侧对端地址构造四层元信息；
 * peer 为 NULL 时回退到 socket 缓存的对端地址（send/recv 无地址参数时）。 */
static inline void DumpFillMeta(DumpPktMeta *meta, const Socket *sock, const struct sockaddr *peer, DumpDirection dir,
                                const UdpRecvMeta *recvMeta)
{
    if (meta == NULL || sock == NULL) {
        return;
    }
    (void)memset(meta, 0, sizeof(*meta));
    const struct sockaddr_in *local = (const struct sockaddr_in *)&sock->localAddr;
    const struct sockaddr_in *remote =
        (peer != NULL) ? (const struct sockaddr_in *)peer : (const struct sockaddr_in *)&sock->remoteAddr;
    /* UDP 未 connect 时 socket 缓存的对端地址为空（sendto/recvfrom 场景），
     * 接收方向改用本次实际收到报文的发端地址，避免五元组退化为全 0。 */
    if (dir == DUMP_DIRECTION_RX && peer == NULL && recvMeta != NULL &&
        ((const struct sockaddr_in *)&recvMeta->srcAddr)->sin_family == AF_INET) {
        remote = (const struct sockaddr_in *)&recvMeta->srcAddr;
    }
    meta->protocol = (sock->type == SOCKET_TYPE_UDP) ? DUMP_PROTO_UDP : DUMP_PROTO_TCP;
    if (dir == DUMP_DIRECTION_RX && recvMeta != NULL && recvMeta->isMulticast != 0) {
        /* 组播接收：源为发端地址，目的为本端加入的组播域地址（而非本端单播地址） */
        const struct sockaddr_in *sender = (const struct sockaddr_in *)&recvMeta->srcAddr;
        const struct sockaddr_in *group = (const struct sockaddr_in *)&recvMeta->groupAddr;
        if (sender->sin_family != AF_INET || group->sin_family != AF_INET) {
            return;  // 非 IPv4 无法合成头，使用全 0 地址，仅记录载荷
        }
        meta->srcIp = sender->sin_addr.s_addr;
        meta->dstIp = group->sin_addr.s_addr;
        meta->srcPort = sender->sin_port;
        meta->dstPort = group->sin_port;
        return;
    }
    if (local->sin_family != AF_INET || remote->sin_family != AF_INET) {
        return; // 非 IPv4 无法合成头，使用全 0 地址，仅记录载荷
    }
    if (dir == DUMP_DIRECTION_TX) {
        meta->srcIp = local->sin_addr.s_addr;
        meta->dstIp = remote->sin_addr.s_addr;
        meta->srcPort = local->sin_port;
        meta->dstPort = remote->sin_port;
    } else {
        meta->srcIp = remote->sin_addr.s_addr;
        meta->dstIp = local->sin_addr.s_addr;
        meta->srcPort = remote->sin_port;
        meta->dstPort = local->sin_port;
    }
}

/* TX：发送尝试记录——入参有效且开启时，无论业务结果 HLC_OK/HLC_ERROR 都按请求 len 记录（R04）；
 * 诊断保存不改变业务返回值与 errno。 */
static inline void DumpTryRecordTx(Socket *sock, const void *data, size_t len,
    const struct sockaddr *peer)
{
    if (!DumpIsEnabled()) {
        return;
    }
    if (sock == NULL || data == NULL || len == 0) {
        return;
    }
    int savedErrno = errno;
    DumpPktMeta meta;
    DumpFillMeta(&meta, sock, peer, DUMP_DIRECTION_TX, NULL);
    (void)DumpPut(DUMP_DIRECTION_TX, &meta, data, len);
    errno = savedErrno;
}

/* RX：接收成功后按实际有效字节记录（ret>0），不越界读取未填充尾部和超出入参容量的数据（R04） */
static inline void DumpRecordRx(Socket *sock, ssize_t ret, const void *data, size_t cap,
    const struct sockaddr *peer, const UdpRecvMeta *recvMeta)
{
    if (!DumpIsEnabled()) {
        return;
    }
    if (sock == NULL || ret <= 0 || data == NULL) {
        return;
    }
    size_t recvLen = (size_t)ret;
    if (recvLen > cap) { // 特殊接收路径防御：实际复制范围不超过入参容量
        recvLen = cap;
    }
    if (recvLen == 0) {
        return;
    }
    int savedErrno = errno;
    DumpPktMeta meta;
    DumpFillMeta(&meta, sock, peer, DUMP_DIRECTION_RX, recvMeta);
    (void)DumpPut(DUMP_DIRECTION_RX, &meta, data, recvLen);
    errno = savedErrno;
}

static bool IsSupportedSockOpt(int level, int optName)
{
    if (level == IPPROTO_IP) {
        for (size_t i = 0; i < sizeof(SUPPORTED_SOCKOPT_IP) / sizeof(int); i++) {
            if (SUPPORTED_SOCKOPT_IP[i] == optName) {
                return true;
            }
        }
    } else if (level == SOL_SOCKET) {
        for (size_t i = 0; i < sizeof(SUPPORTED_SOCKOPT_SOCKET) / sizeof(int); i++) {
            if (SUPPORTED_SOCKOPT_SOCKET[i] == optName) {
                return true;
            }
        }
    }
    return false;
}

static int IsSupportedSocketDomain(int domain)
{
    return domain == SUPPORTED_SOCKET_DOMAIN;
}

static int IsSupportedSocketType(int type)
{
    return IsSupportedSocketFields(type, SUPPORTED_SOCKET_TYPE, sizeof(SUPPORTED_SOCKET_TYPE) / sizeof(int));
}

static int IsSupportedSocketProtocol(int protocol)
{
    return IsSupportedSocketFields(protocol, SUPPORTED_SOCKET_PROTOCOL,
        sizeof(SUPPORTED_SOCKET_PROTOCOL) / sizeof(int));
}

static int IsIpv4Socket(int domain)
{
    return domain == AF_INET;
}

static int IsIpv4TcpSocket(int domain, int type, int protocol)
{
    if (!IsIpv4Socket(domain)) {
        return 0;
    }

    if ((g_hlcConfig->hlcProtocol & HLC_IPV4_TCP) == 0) {
        return 0;
    }

    if ((type & SOCK_STREAM) == 0) {
        return 0;
    }

    if (protocol != IPPROTO_IP && protocol != IPPROTO_TCP) {
        return 0;
    }

    return 1;
}

static int IsIpv4UdpSocket(int domain, int type, int protocol)
{
    if (!IsIpv4Socket(domain)) {
        return 0;
    }

    if ((g_hlcConfig->hlcProtocol & HLC_IPV4_UDP) == 0) {
        return 0;
    }

    if ((type & SOCK_DGRAM) == 0) {
        return 0;
    }

    if (protocol != IPPROTO_IP && protocol != IPPROTO_UDP) {
        return 0;
    }

    return 1;
}

static int IsSupportedSocket(int domain, int type, int protocol)
{
    // every field of socket arguments must be supported
    if (!IsSupportedSocketDomain(domain) || !IsSupportedSocketType(type) || !IsSupportedSocketProtocol(protocol)) {
        return 0;
    }

    // check combination of type and protocol, the ipv4 sockets of "tcp" and "udp" are the supported modes.
    if (!IsIpv4TcpSocket(domain, type, protocol) && !IsIpv4UdpSocket(domain, type, protocol)) {
        return 0;
    }

    return 1;
}

static RETURN_CODE DoBind(uint32_t fd, const struct sockaddr *addr, socklen_t len)
{
    Socket *sock = g_socketMgr.table[fd];
    uint32_t port = ntohs(((const struct sockaddr_in *)(&sock->localAddr))->sin_port);
    if (port != 0 && SockAddrCmp(&sock->localAddr, addr) == 1 &&
        ((struct sockaddr_in*)(&sock->localAddr))->sin_addr.s_addr != htonl(INADDR_ANY)) {
        sock->status = SOCKET_STATUS_BIND;
        sock->localAddrLen = len;
        return HLC_OK;
    }

    int ret = BindAddrToSocket(sock, *addr);
    if (ret != HLC_OK) {
        return HLC_ERR;
    }

    sock->status = SOCKET_STATUS_BIND;
    sock->localAddrLen = len;
    return HLC_OK;
}

static inline int IsFdOutOfCapacity(int fd)
{
    return fd < 0 || fd >= (int)g_socketMgr.capacity;
}

/*
 * 对外接口长度校验。
 * isSend 为 true 表示 bufLen 是本次要发送的数据长度，false 表示调用方接收缓冲区容量。
 * - UDP 单包上限 UDP_MAX_PACK_SIZE 只约束发送方向（与内核超限返回 EMSGSIZE 一致）；
 *   接收方向的容量由调用方决定，内核不设上限，只需防止转 uint32_t 时截断。
 * - bufLen == 0 在内核语义下合法（零长报文），不在此拒绝。
 */
static RETURN_CODE CheckBufferLen(SOCKET_TYPE type, size_t bufLen, bool isSend)
{
    if (UNLIKELY(bufLen > (size_t)UINT32_MAX)) {
        HLC_LOG_ERROR("The buffer len is too large, len=%lu, limit=%lu.", bufLen, (size_t)UINT32_MAX);
        errno = EMSGSIZE;
        return HLC_ERR;
    }

    if (isSend && UNLIKELY(type == SOCKET_TYPE_UDP && bufLen > UDP_MAX_PACK_SIZE)) {
        HLC_LOG_ERROR("The udp package size is too large, len=%lu, limit=%u.", bufLen, UDP_MAX_PACK_SIZE);
        errno = EMSGSIZE;
        return HLC_ERR;
    }

    return HLC_OK;
}

/* 汇总 msghdr 中所有 iov 的长度。iovlen 上限与下游一致，避免越界遍历。 */
static RETURN_CODE GetMsgTotalLen(const struct msghdr *message, size_t *totalLen)
{
    if (UNLIKELY(message->msg_iovlen >= MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("The iov len exceeds the max supported length. iovlen:%lu, MAX_SUPPORTED:%d",
            (unsigned long)message->msg_iovlen, MAX_SUPPORTED_IOVEC_LEN);
        errno = EINVAL;
        return HLC_ERR;
    }

    if (UNLIKELY(message->msg_iovlen > 0 && message->msg_iov == NULL)) {
        HLC_LOG_ERROR("The iov is NULL while iovlen is %lu.", (unsigned long)message->msg_iovlen);
        errno = EFAULT;
        return HLC_ERR;
    }

    size_t total = 0;
    for (size_t i = 0; i < message->msg_iovlen; i++) {
        if (UNLIKELY(message->msg_iov[i].iov_len > 0 && message->msg_iov[i].iov_base == NULL)) {
            HLC_LOG_ERROR("The iov base is NULL while iov len is %zu, index=%zu.",
                message->msg_iov[i].iov_len, i);
            errno = EFAULT;
            return HLC_ERR;
        }
        if (UNLIKELY(message->msg_iov[i].iov_len > SIZE_MAX - total)) {
            HLC_LOG_ERROR("The iov total length overflows, iovlen:%lu.", (unsigned long)message->msg_iovlen);
            errno = EMSGSIZE;
            return HLC_ERR;
        }
        total += message->msg_iov[i].iov_len;
    }
    *totalLen = total;
    return HLC_OK;
}

/* 已接管的数据套接字类型（TCP 客户端/服务端、UDP）。
 * 零长短路只对这些类型生效，避免把未支持的类型也当成合法调用。 */
static inline bool IsHlcDataSocket(SOCKET_TYPE type)
{
    return type == SOCKET_TYPE_TCP_CLIENT || type == SOCKET_TYPE_TCP_SERVER || type == SOCKET_TYPE_UDP;
}

/* 回退到系统接口前，安全拆除 HLC 侧的接管状态。
 *
 * 与 MpaCloseFd 的区别：内核 fd 必须保留（调用方随后要用同一个 fd 走系统 bind/connect），
 * 因此这里只摘除影子表项并释放 Socket 对象，不调用 hlc_nic_close。
 *
 * 不能像旧实现那样在表锁外直接 free：并发 poll/epoll 读者可能已通过表锁取得该 Socket 引用
 * （cnt / epInUse），直接释放会造成 UAF；与并发 close 同时发生则是 double free。
 * 必须先在表锁内置 quit + 置空表项，再在锁外等待在途引用归零后才释放对象。
 * 返回 HLC_OK 表示已摘除；HLC_RETRY 表示该 fd 无 HLC 接管或已被其它线程摘除。 */
static RETURN_CODE DetachHlcSocketForSysFallback(int fd)
{
    if (UNLIKELY(IsFdOutOfCapacity(fd))) {
        return HLC_RETRY;
    }

    pthread_mutex_lock(&g_socketMgr.lock);
    Socket *sock = g_socketMgr.table[fd];
    if (sock == NULL) {
        pthread_mutex_unlock(&g_socketMgr.lock);
        return HLC_RETRY;
    }
    ATOMIC_STORE(sock->quit, true);
    g_socketMgr.table[fd] = NULL;
    pthread_mutex_unlock(&g_socketMgr.lock);

    /* 置空表项后新读者只会拿到 NULL，不会新增引用，等待一定能收敛 */
    while (ATOMIC_LOAD(sock->cnt) > 0 || ATOMIC_LOAD(sock->epInUse) > 0) {
        usleep(WAIT_UNLOCK_TIME_US);
    }

    HLC_LOG_WARN("Switch from hlc_interface to sys_interface. fd = %d, type = %d.", fd, sock->type);
    if (sock->type == SOCKET_TYPE_UDP) {
        /* UdpSocket 内部还持有 rdlist/trxTable/multitConnect 等堆资源，必须走完整析构，
         * 旧实现对 UDP 走 default 分支只 free 外层对象，内部资源全部泄漏。 */
        UdpSocketFree(GET_UDP_SOCKET(sock));
    } else if (sock->type == SOCKET_TYPE_EPOLL) {
        EpollSocket *epSocket = (EpollSocket *)sock;
        EpollListDestroy(epSocket->ep.rdllist);
        EpollListDestroy(epSocket->ep.waitList);
        FREE_PTR(epSocket);
    } else {
        /* TcpSocket 是各 TCP 派生结构的首成员，free 基址即释放整块分配 */
        free(GET_TCP_SOCKET(sock));
    }
    return HLC_OK;
}

RETURN_CODE EnsureHlcInit(void)
{
    if (g_hlcInitLevel >= HLC_INIT_ALL) {
        return HLC_OK;
    }

    if (HlcRuntimeEnter() != HLC_OK) {
        return HLC_ERR;
    }

    int rc = HlcInit();
    HlcRuntimeLeave();
    if (rc != HLC_OK) {
        HLC_LOG_ERROR("Init hlc modules failed, ret=%d.", rc);
        return HLC_ERR;
    }

    return HLC_OK;
}

#define ENSURE_HLC_INIT                 \
do {                                    \
    if (EnsureHlcInit() != HLC_OK) {    \
        return HLC_ERR;                 \
    }                                   \
} while (0)

static RETURN_CODE CheckGetsocknameArgsWithoutFd(struct sockaddr *addr, socklen_t *addrLen)
{
    if (addr == NULL || addrLen == NULL) {
        HLC_LOG_ERROR("Addr or addrLen is null.");
        errno = EFAULT;
        return HLC_ERR;
    }

    return HLC_OK;
}

static void GetHlcSocketname(Socket *sock, struct sockaddr *addr, socklen_t *addrLen)
{
    if (sock == NULL || addr == NULL || addrLen == NULL) {
        HLC_DEBUG_LOG("Input params is NULL.");
        return;
    }

    socklen_t inputLen = *addrLen;
    *addrLen = sizeof(struct sockaddr_in);
    if (inputLen < sizeof(struct sockaddr_in)) {
        HLC_LOG_ERROR("AddrLen is too small, need at least %zu, fd=%d", sizeof(struct sockaddr_in), sock->fd);
        return;
    }

    struct sockaddr_in *addrIn = (struct sockaddr_in*)addr;
    if (sock->status < SOCKET_STATUS_BIND) {
        // 返回0.0.0.0
        addrIn->sin_family = AF_INET;
        addrIn->sin_port = htons(0);
        addrIn->sin_addr.s_addr = htonl(INADDR_ANY);
    } else {
        struct sockaddr_in *localAddr = (struct sockaddr_in*)&sock->localAddr;
        addrIn->sin_family = localAddr->sin_family;
        addrIn->sin_addr.s_addr = localAddr->sin_addr.s_addr;
        addrIn->sin_port = localAddr->sin_port;
    }
}

static int GetHlcPeerSocketname(Socket *sock, struct sockaddr *addr, socklen_t *addrLen)
{
    if (sock == NULL || addr == NULL || addrLen == NULL) {
        HLC_LOG_ERROR("Input params is NULL, fd=%d.", sock == NULL ? -1 : sock->fd);
        return HLC_ERR;
    }

    socklen_t inputLen = *addrLen;
    *addrLen = sizeof(struct sockaddr_in);
    if (inputLen == 0) {
        HLC_LOG_ERROR("Input addrLen is 0, don't write input addr buffer.");
        return HLC_ERR;
    }
 
    struct sockaddr_in *addrIn = (struct sockaddr_in*)addr;
    // 包含 TCP 服务端accept 客户端
    if (sock->status < SOCKET_STATUS_CONNECTED && sock->type != SOCKET_TYPE_UDP) {
        HLC_LOG_ERROR("Can not write input addr buffer. fd=%d, type=%u, status=%u",
            sock->fd, sock->type, sock->status);
        return HLC_ERR;
    }
    if (sock->type == SOCKET_TYPE_UDP) {
        struct sockaddr_in *remoteAddr = (struct sockaddr_in*)&sock->remoteAddr;
        if (remoteAddr->sin_port == 0) {
            HLC_LOG_ERROR("UDP socket's remote port is 0, can't write input addr buffer. fd=%d", sock->fd);
            return HLC_ERR;
        }
    }
    struct sockaddr_in *remoteAddr = (struct sockaddr_in*)&sock->remoteAddr;
    addrIn->sin_family = remoteAddr->sin_family;
    addrIn->sin_addr.s_addr = remoteAddr->sin_addr.s_addr;
    addrIn->sin_port = remoteAddr->sin_port;
    return HLC_OK;
}

static bool IsPortOutOfRange(uint16_t port, SOCKET_TYPE type)
{
    return (!IsPortIntercepted(port, type)) || IsPortInBlackList(port);
}

static int HandleEpollEvents(EpollSocket *epSocket, int epfd, int op, int fd, struct epoll_event *event)
{
    int ret = -1;
    struct epoll_event oev = {0, {0}};
    /* waitList 是 epoll 线程与 epoll_ctl 共享的链表：HlcEpollProcess 全程持 spinLock 遍历/摘除，
     * EpollCtl 也持同一把锁。此处若不持锁就查找并 EpollListRemove，会与它们并发改链表，
     * 造成节点 UAF/双重释放。锁必须在调用 EpollCtlSysFd 之前释放（后者同样要取这把锁）。 */
    {
        SPIN_LOCK_GUARD(epSocket->ep.waitList->spinLock);
        if (IsExistInEpollList(epSocket->ep.waitList, fd, &oev) == HLC_OK) {
            HLC_LOG_WARN("EpollListRemove. fd=%d, oev.data.u64=%lu, oev.events=%u", fd, oev.data.u64, oev.events);
            (void)EpollListRemove(epSocket->ep.waitList, fd);
        }
    }

    bool isExist = (oev.events != 0 || oev.data.u64 != 0);
    if (isExist) {
        switch (op) {
            case EPOLL_CTL_ADD:
                hlc_nic_epoll_ctl(epfd, op, fd, &oev);
                ret = hlc_nic_epoll_ctl(epfd, op, fd, event);
                break;
            case EPOLL_CTL_MOD:
                ret = hlc_nic_epoll_ctl(epfd, EPOLL_CTL_ADD, fd, event);
                break;
            case EPOLL_CTL_DEL:
                errno = 0;
                ret = 0;
                break;
            default:
                HLC_LOG_ERROR("The op is invalid. op=%d", op);
                break;
        }
    } else {
        ret = hlc_nic_epoll_ctl(epfd, op, fd, event);
    }
    return ret;
}

HLC_INTERCEPT(int, socket, (int domain, int type, int protocol))
{
    ENSURE_HLC_INIT;
    if (IsSupportedSocket(domain, type, protocol) == 0) {
        // debug: unsupported socket
        int fd = hlc_nic_socket(domain, type, protocol);
        return fd;
    }

    int fd = hlc_nic_socket(domain, type, protocol); // 创建占位符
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
            HLC_LOG_ERROR("Create tcp socket failed, fd=%d, domain=%d, ret=%d.", fd, domain, ret);
        } else {
            HLC_LOG_INFO("Create tcp socket, fd=%d, domain=%d, type=%d, protocol=%d.", fd, domain, type, protocol);
        }
    } else if (type & SOCK_DGRAM) {
        /* 保留 socket() 传入的 SOCK_NONBLOCK/SOCK_CLOEXEC，UDP 下游按 sflag 判定非阻塞语义 */
        ret = UdpSocketCreate(&sock, fd, domain, type & ~SOCK_DGRAM);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Create udp socket failed, fd=%d, domain=%d, ret=%d.", fd, domain, ret);
        } else {
            HLC_LOG_INFO("Create udp socket, fd=%d, domain=%d, type=%d, protocol=%d.", fd, domain, type, protocol);
        }
    }

    if ((sock == NULL) || (ret != HLC_OK)) {
        hlc_nic_close(fd);
        return HLC_ERR;
    }
    sock->refCount = 1;
    ATOMIC_INIT(sock->isAsyncConnectFailed, false);
    int rc = pthread_mutex_init(&sock->lock, NULL);
    if (UNLIKELY(rc != 0)) {
        HLC_LOG_ERROR("Init socket mutex failed, fd=%d, errno=%d %s.", fd, errno, HLC_STRERROR(errno));
        hlc_nic_close(fd);
        if (sock->type == SOCKET_TYPE_UDP) {
            UdpSocketFree(GET_UDP_SOCKET(sock));
        } else {
            free(GET_TCP_SOCKET(sock));
        }
        return HLC_ERR;
    }
    // 写表需持表锁, 与epoll_ctl/prepare的表锁读取、close的表锁内置空互斥, 避免数据竞争
    LOCK_GUARD(g_socketMgr.lock);
    g_socketMgr.table[fd] = sock;
    return fd;
}

HLC_INTERCEPT(int, bind, (int fd, const struct sockaddr *addr, socklen_t len))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return hlc_nic_bind(fd, addr, len);
    }

    if (addr == NULL) {
        return hlc_nic_bind(fd, addr, len);
    }

    if (UNLIKELY(len < (socklen_t)sizeof(struct sockaddr_in) ||
        len > (socklen_t)sizeof(struct sockaddr_storage))) {
        HLC_LOG_ERROR("The addr len of bind is invalid, fd=%d, len=%u, min=%zu, max=%zu.", fd, (uint32_t)len,
            sizeof(struct sockaddr_in), sizeof(struct sockaddr_storage));
        errno = EINVAL;
        return HLC_ERR;
    }

    const struct sockaddr_in *iaddr = (const struct sockaddr_in*)(addr);
    uint16_t port = ntohs(iaddr->sin_port);
    if (IsPortOutOfRange(port, g_socketMgr.table[fd]->type)) {
        // debug: unsupported port.
        (void)DetachHlcSocketForSysFallback(fd);
        DestroyFdStats(fd);
        return hlc_nic_bind(fd, addr, len);
    }

    if (iaddr->sin_family != AF_INET) {
        HLC_LOG_WARN("Unsupported addr family=%d, fd=%d.", iaddr->sin_family, fd);
        return hlc_nic_bind(fd, addr, len);
    }
    // 设置localaddr.
    if (UNLIKELY(g_socketMgr.table[fd]->status >= SOCKET_STATUS_BIND)) {
        // 不允许重复bind
        errno = EINVAL;
        HLC_LOG_ERROR("Socket has been bound, fd=%d, status=%u.", fd, g_socketMgr.table[fd]->status); // 需要添加errno
        return HLC_ERR;
    }

    RETURN_CODE ret = DoBind((uint32_t)fd, addr, len);
    if (ret != HLC_OK) {
        return HLC_ERR;
    }

    return HLC_OK;
}

HLC_INTERCEPT(int, connect, (int fd, const struct sockaddr *addr, socklen_t len))
{
    ENSURE_HLC_INIT;

    if (UNLIKELY(addr == NULL)) {
        HLC_LOG_ERROR("The addr of connect is null, fd=%d", fd);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return hlc_nic_connect(fd, addr, len);
    }

    if (UNLIKELY(len < (socklen_t)sizeof(struct sockaddr_in) || len > (socklen_t)sizeof(struct sockaddr_storage))) {
        HLC_LOG_ERROR("Invalid connect addr len, fd=%d, len=%u, min=%zu, max=%zu.", fd, (uint32_t)len,
            sizeof(struct sockaddr_in), sizeof(struct sockaddr_storage));
        errno = EINVAL;
        return HLC_ERR;
    }

    if (UNLIKELY(g_socketMgr.table[fd]->status >= SOCKET_STATUS_CONNECTED)) {
        // 不允许重复connect, connect失败以后需要closed掉重新创建
        HLC_LOG_ERROR("Socket has been connected, fd=%d, status=%u.", fd, g_socketMgr.table[fd]->status); // 需要添加errno
        errno = EISCONN;
        return HLC_ERR;
    }

    const struct sockaddr_in *iaddr = (const struct sockaddr_in*)(addr);
    uint16_t port = ntohs(iaddr->sin_port);
    // unsupported port or not in white list
    if (IsPortOutOfRange(port, g_socketMgr.table[fd]->type) ||
        IsInList(addr, LIST_TYPE_BLACK) || !IsInList(addr, LIST_TYPE_WHITE)) {
        (void)DetachHlcSocketForSysFallback(fd);
        DestroyFdStats(fd);
        return hlc_nic_connect(fd, addr, len);
    }

    Socket *sock = g_socketMgr.table[fd];
    if (sock->type == SOCKET_TYPE_UDP) {
        RETURN_CODE ret = UdpSocketConnect(GET_UDP_SOCKET(sock), addr, len);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Udp Socket failed to connect, fd=%d, ret=%d.", fd, ret);
        }
        return ret;
    } else if (sock->type == SOCKET_TYPE_TCP) {
        return TcpSocketConnect(GET_TCP_SOCKET(g_socketMgr.table[fd]), addr, len);
    }

    HLC_LOG_ERROR("Socket type not supported yet, fd=%d, type=%d.", fd, sock->type);
    return HLC_ERR;
}

HLC_INTERCEPT(int, listen, (int fd, int n))
{
    ENSURE_HLC_INIT;

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return hlc_nic_listen(fd, n);
    }

    if (g_socketMgr.table[fd]->type != SOCKET_TYPE_TCP) {
        errno = ENOTSOCK;
        HLC_LOG_ERROR("Invalid socket type, listen support TCP socket only. fd=%d, type=%u",
            fd, g_socketMgr.table[fd]->type);
        return HLC_ERR;
    }

    return TcpListenSocketCreate(GET_TCP_SOCKET(g_socketMgr.table[fd]));
}

HLC_INTERCEPT(int, accept, (int fd, struct sockaddr *addr, socklen_t * addrLen))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        int ret = hlc_nic_accept(fd, addr, addrLen);
        if (ret >= 0 && !IsFdOutOfCapacity(ret)) { // 中科加速场景规避(preload顺序:hlc->yusur)
            (void)DetachHlcSocketForSysFallback(ret);
        }
        return ret;
    }

    if (g_socketMgr.table[fd]->type != SOCKET_TYPE_TCP_LISTEN) {
        errno = EBADF;
        HLC_LOG_ERROR("Invalid socket type, need TcoSocket only, fd=%d, type=%d.\n", fd, g_socketMgr.table[fd]->type);
        return HLC_ERR;
    }

    int acceptFd = TcpListenSocketAccept(GET_TCP_LISTEN_SOCKET(g_socketMgr.table[fd]), addr, addrLen);
    if (acceptFd >= 0 && !IsFdOutOfCapacity(acceptFd)) {
        Socket *newSock = g_socketMgr.table[acceptFd];
        if (newSock != NULL) {
            newSock->refCount = 1;
        }
    }
 
    return acceptFd;
}

HLC_INTERCEPT(ssize_t, sendto,
    (int fd, const void *buf, size_t n, int flags, const struct sockaddr *addr, socklen_t addrLen))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return hlc_nic_sendto(fd, buf, n, flags, addr, addrLen);
    }

    // check param
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Sendto failed, input buf is invalid. fd = %d", fd);
        errno = EFAULT;
        return HLC_ERR;
    }
    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Send failed, fd=%d, socket type=%d, which is invalid.", fd, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(CheckBufferLen(sock->type, n, true) != HLC_OK)) {
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        ssize_t sendRet = TcpSend(GET_TCP_COM_SOCKET(sock), buf, n, flags);
        DumpTryRecordTx(sock, buf, n, addr); // 发送尝试记录：输入有效且开启时，无论结果都按请求 len 记录
        return sendRet;
    } else if (sock->type == SOCKET_TYPE_UDP) {
        ssize_t sendRet = 0;
        {
            LOCK_GUARD(sock->lock);
            sendRet = UdpSocketSendTo(GET_UDP_SOCKET(sock), (const uint8_t *)buf, n, flags, addr, addrLen);
        }
        DumpTryRecordTx(sock, buf, n, addr);
        return sendRet;
    }

    HLC_LOG_ERROR("Protocal not supported yet");
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, send, (int fd, const void *buf, size_t n, int flags))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return hlc_nic_send(fd, buf, n, flags);
    }

    // check param
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Msg send failed, input buf is invalid, fd=%d.", fd);
        errno = EFAULT;
        return HLC_ERR;
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Send failed, fd=%d, socket type=%d, which is invalid.", fd, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(CheckBufferLen(sock->type, n, true) != HLC_OK)) {
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        ssize_t sendRet = TcpSend(GET_TCP_COM_SOCKET(sock), buf, n, flags);
        DumpTryRecordTx(sock, buf, n, NULL);
        return sendRet;
    } else if (sock->type == SOCKET_TYPE_UDP) {
        ssize_t sendRet = UdpSocketSend(GET_UDP_SOCKET(sock), (const uint8_t *)buf, n, flags);
        DumpTryRecordTx(sock, buf, n, NULL);
        return sendRet;
    }

    HLC_LOG_ERROR("Protocal not supported yet");
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, write, (int fd, const void *buf, size_t count))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return hlc_nic_write(fd, buf, count);
    }

    // check param
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Tcp write failed, input buf is invalid, fd=%d.", fd);
        errno = EFAULT;
        return HLC_ERR;
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Write failed, fd=%d, socket type=%d, which is invalid.", fd, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(CheckBufferLen(sock->type, count, true) != HLC_OK)) {
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpSend(GET_TCP_COM_SOCKET(sock), buf, count, 0);
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketSend(GET_UDP_SOCKET(sock), (const uint8_t *)buf, count, 0);
    }

    HLC_LOG_ERROR("Protocal not supported yet");
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, recvfrom,
    (int fd, void *buf, size_t n, int flags, struct sockaddr *addr, socklen_t *addrLen))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return hlc_nic_recvfrom(fd, buf, n, flags, addr, addrLen);
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Recvfrom failed, input buf is invalid. fd = %d", fd);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Socket type=%d, which is invalid, fd=%d.", sock->type, fd);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(IsHlcDataSocket(sock->type) && n == 0)) {
        return 0;   // 与内核一致：零长缓冲区直接返回 0
    }
    if (UNLIKELY(CheckBufferLen(sock->type, n, false) != HLC_OK)) {
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        if (UNLIKELY(addr != NULL && addrLen != NULL)) {  // 内核中addr异常仍会填充，可能会导致core
            // 填充地址, 按照AF_INET填充, 拷贝量受限于应用声明的缓冲容量
            size_t addrSize = sizeof(struct sockaddr_in);
            size_t copySize = (*addrLen < addrSize) ? *addrLen : addrSize;
            if (copySize > 0 && memcpy_s(addr, *addrLen, &sock->remoteAddr, copySize)) {
                HLC_LOG_ERROR("Fill recvfrom's socket addr failed.");
            }
            *addrLen = (socklen_t)addrSize;
        }
        ssize_t recvRet = TcpRecv(GET_TCP_COM_SOCKET(sock), buf, n, flags);  // 是否要拆开打印日志
        DumpRecordRx(sock, recvRet, buf, n, addr, NULL);                     // RX：ret>0 时按实际有效字节记录
        return recvRet;
    } else if (sock->type == SOCKET_TYPE_UDP) {
        UdpRecvMeta recvMeta = {0};
        ssize_t recvRet =
            UdpSocketRecvfromMeta(GET_UDP_SOCKET(sock), (uint8_t *)buf, n, flags, addr, addrLen, &recvMeta);
        DumpRecordRx(sock, recvRet, buf, n, addr, &recvMeta);
        return recvRet;
    }

    HLC_LOG_ERROR("Protocal not supported yet");
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, recv, (int fd, void *buf, size_t n, int flags))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return hlc_nic_recv(fd, buf, n, flags);
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Input buf is invalid, fd=%d.", fd);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Socket type=%d, which is invalid, fd=%d.", sock->type, fd);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(IsHlcDataSocket(sock->type) && n == 0)) {
        return 0;   // 与内核一致：零长缓冲区直接返回 0
    }
    if (UNLIKELY(CheckBufferLen(sock->type, n, false) != HLC_OK)) {
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        ssize_t recvRet = TcpRecv(GET_TCP_COM_SOCKET(sock), buf, n, flags); // 是否要拆开打印日志
        DumpRecordRx(sock, recvRet, buf, n, NULL, NULL);
        return recvRet;
    } else if (sock->type == SOCKET_TYPE_UDP) {
        UdpRecvMeta recvMeta = {0};
        ssize_t recvRet = UdpSocketRecvMeta(GET_UDP_SOCKET(sock), (uint8_t *)buf, n, flags, &recvMeta);
        DumpRecordRx(sock, recvRet, buf, n, NULL, &recvMeta);
        return recvRet;
    }

    HLC_LOG_ERROR("Protocal not supported yet, fd=%d, type=%d.", fd, sock->type);
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, read, (int fd, void *buf, size_t count))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return hlc_nic_read(fd, buf, count);
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(buf == NULL)) {
        HLC_LOG_ERROR("Input buf is invalid, fd=%d.", fd);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Socket type=%d, which is invalid, fd=%d.", sock->type, fd);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(IsHlcDataSocket(sock->type) && count == 0)) {
        return 0;   // 与内核一致：零长缓冲区直接返回 0
    }
    if (UNLIKELY(CheckBufferLen(sock->type, count, false) != HLC_OK)) {
        return HLC_ERR;
    }

    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpRecv(GET_TCP_COM_SOCKET(sock), buf, count, 0);  // read接口
    } else if (sock->type == SOCKET_TYPE_UDP) {
        /* read 无地址出参，但仍需接收元信息，否则组播收包 dump 的目的地址会退化 */
        UdpRecvMeta recvMeta = {0};
        ssize_t recvRet = UdpSocketRecvMeta(GET_UDP_SOCKET(sock), (uint8_t *)buf, count, 0, &recvMeta);
        DumpRecordRx(sock, recvRet, buf, count, NULL, &recvMeta);
        return recvRet;
    }

    HLC_LOG_ERROR("Protocal not supported yet, fd=%d, type=%d.", fd, sock->type);
    return HLC_ERR;
}

static inline void HlcDoDup(int oldfd, int newfd)
{
    if (g_socketMgr.table == NULL || IsFdOutOfCapacity(oldfd) || IsFdOutOfCapacity(newfd)) {
        return;
    }
    // refCount++与table挂载在表锁(独立于对象的锁)内完成，与MpaCloseFd的refCount--/置空互斥：
    // 避免并发close/dup对已释放对象递增引用；不再使用随对象释放的嵌入式sock->lock
    LOCK_GUARD(g_socketMgr.lock);
    Socket *sock = g_socketMgr.table[oldfd];
    if (sock != NULL) {
        sock->refCount++;
        g_socketMgr.table[newfd] = sock;
    }
}

HLC_INTERCEPT(int, dup, (int oldfd))
{
    ENSURE_HLC_INIT;
    if (g_socketMgr.table == NULL) {
        return hlc_nic_dup(oldfd);
    }
    int retfd = hlc_nic_dup(oldfd);
    if (retfd >= 0 && g_socketMgr.table != NULL) {
        HlcDoDup(oldfd, retfd);
    }
    return retfd;
}

HLC_INTERCEPT(int, dup2, (int oldfd, int newfd))
{
    ENSURE_HLC_INIT;
    if (g_socketMgr.table == NULL) {
        return hlc_nic_dup2(oldfd, newfd);
    }
    int retfd = hlc_nic_dup2(oldfd, newfd);
    if (retfd >= 0 && oldfd != newfd) {
        /* newfd 原先可能被 HLC 接管：内核在 dup2 内部已关闭旧的 newfd 并复制了 oldfd，
         * 此处只能拆除 HLC 侧状态，绝不能再次 close 内核 fd，否则会把刚复制出的描述符关掉。
         * 不预先读表判断是否需要清理：MpaDetachFd 对未接管/已被摘除的 fd 直接返回，避免 TOCTOU。 */
        (void)MpaDetachFd(newfd);
        HlcDoDup(oldfd, retfd);
    }
    return retfd;
}

HLC_INTERCEPT(int, dup3, (int oldfd, int newfd, int flags))
{
    ENSURE_HLC_INIT;
    if (g_socketMgr.table == NULL) {
        return hlc_nic_dup3(oldfd, newfd, flags);
    }
    int retfd = hlc_nic_dup3(oldfd, newfd, flags);
    if (retfd >= 0 && oldfd != newfd) {
        /* 同 dup2：内核已关闭旧 newfd，只拆 HLC 侧状态，不再 close 内核 fd。 */
        (void)MpaDetachFd(newfd);
        HlcDoDup(oldfd, retfd);
    }
    return retfd;
}

HLC_INTERCEPT(int, close, (int fd))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) { // 需要添加epollMgr's check
        // debug: unsupported fd or socket is clearified.
        return hlc_nic_close(fd);
    }
    return MpaCloseFd(fd);
}

HLC_INTERCEPT(int, epoll_create, (int size))
{
    ENSURE_HLC_INIT;
    int sysEpollFd = hlc_nic_epoll_create(size);
    if (UNLIKELY(sysEpollFd == -1)) {
        HLC_LOG_ERROR("Epoll create system call failed. errno=%d", errno);
        return HLC_ERR;
    }

    if (UNLIKELY(IsFdOutOfCapacity(sysEpollFd))) {
        HLC_LOG_ERROR("Epoll fd out of socket table capacity. epfd=%d, capacity=%u.",
            sysEpollFd, g_socketMgr.capacity);
        hlc_nic_close(sysEpollFd);
        errno = EMFILE;
        return HLC_ERR;
    }

    int rc = EpollCreate(sysEpollFd);
    if (UNLIKELY(rc == HLC_ERR)) {
        HLC_LOG_ERROR("Hlc epoll create failed, epfd=%d.", sysEpollFd);
        hlc_nic_close(sysEpollFd);
        return HLC_ERR;
    }
    return sysEpollFd;
}

// 当flags为EPOLL_CLOEXEC 时，新创建的epoll文件描述符在调用exec系列函数时会自动关闭
HLC_INTERCEPT(int, epoll_create1, (int flags))
{
    ENSURE_HLC_INIT;
    int sysEpollFd = hlc_nic_epoll_create1(flags);
    if (UNLIKELY(sysEpollFd == -1)) {
        HLC_LOG_ERROR("Epoll create 1 system call failed. errno=%d", errno);
        return HLC_ERR;
    }

    if (UNLIKELY(IsFdOutOfCapacity(sysEpollFd))) {
        HLC_LOG_ERROR("Epoll fd out of socket table capacity. epfd=%d, capacity=%u.",
            sysEpollFd, g_socketMgr.capacity);
        hlc_nic_close(sysEpollFd);
        errno = EMFILE;
        return HLC_ERR;
    }

    int rc = EpollCreate(sysEpollFd);
    if (UNLIKELY(rc == HLC_ERR)) {
        HLC_LOG_ERROR("Hlc epoll create failed, epfd=%d.", sysEpollFd);
        hlc_nic_close(sysEpollFd);
        return HLC_ERR;
    }
    return sysEpollFd;
}

static RETURN_CODE PrepareEpollCtl(int epfd, int op, int fd, struct epoll_event *event,
    EpollSocket **epSocket, Socket **targetSocket, int *fdNeedHandle)
{
    if (UNLIKELY(epfd < 0 || (uint32_t)epfd >= g_socketMgr.capacity ||
        fd < 0 || (uint32_t)fd >= g_socketMgr.capacity)) {
        HLC_LOG_ERROR("Invalid epoll ctl fd. epfd=%d, fd=%d.", epfd, fd);
        errno = EBADF;
        return HLC_ERR;
    }
    if (UNLIKELY(op != EPOLL_CTL_DEL && event == NULL)) {
        HLC_LOG_ERROR("The input event is NULL, epfd=%d, op=%d, fd=%d.", epfd, op, fd);
        errno = EFAULT;
        return HLC_ERR;
    }
    LOCK_GUARD(g_socketMgr.lock);
    Socket *socket = g_socketMgr.table[epfd];
    if (socket == NULL) {
        HLC_LOG_ERROR("The input epfd is not exist. epfd=%d.", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    if (socket->type != SOCKET_TYPE_EPOLL) {
        HLC_LOG_ERROR("This epfd is not epoll fd. epfd=%d, type=%d.", epfd, socket->type);
        errno = EPERM;
        return HLC_ERR;
    }
    *epSocket = GET_EPOLL_SOCKET(socket);
    if (*epSocket != NULL) {
        // 表锁内一次性读取并固定决策基准: targetSocket(目标fd的socket, 可能为NULL)
        // 与fdNeedHandle同源于同一次表锁内读取, 锁外不再重读table[fd], 避免TOCTOU与UAF
        *targetSocket = g_socketMgr.table[fd];
        *fdNeedHandle = (*targetSocket == NULL);
        ATOMIC_ADD((*epSocket)->ep.cnt, 1);
        if (*targetSocket != NULL) {
            // 对目标socket取引用, close(含epoll fd作为target)会等待引用归零后再释放
            ATOMIC_ADD((*targetSocket)->epInUse, 1);
        }
    }
    return HLC_OK;
}

HLC_INTERCEPT(int, epoll_ctl, (int epfd, int op, int fd, struct epoll_event *event))
{
    ENSURE_HLC_INIT;
    EpollSocket *epSocket = NULL;
    Socket *targetSocket = NULL;
    int fdNeedHandle = 0;
    if (PrepareEpollCtl(epfd, op, fd, event, &epSocket, &targetSocket, &fdNeedHandle) != HLC_OK) {
        return HLC_ERR;
    }
    if (epSocket == NULL) {
        return hlc_nic_epoll_ctl(epfd, op, fd, event);
    }
    if (fdNeedHandle) {
        (void)HandleEpollEvents(epSocket, epfd, op, fd, event);
    }
    int rc;
    if (UNLIKELY(ATOMIC_LOAD(epSocket->ep.quit))) {
        HLC_LOG_ERROR("Epoll ctl must be quit. epfd=%d.", epfd);
        errno = EBADF;
        rc = HLC_ERR;
    } else {
        // 使用表锁内获取的targetSocket引用作决策, 不使用锁外重读table[fd], 保持与fdNeedHandle一致
        rc = (targetSocket == NULL) ?
            EpollCtlSysFd(epfd, op) : EpollCtl(epfd, op, fd, targetSocket, event);
    }
    if (targetSocket != NULL) {
        ATOMIC_SUB(targetSocket->epInUse, 1);
    }
    ATOMIC_SUB(epSocket->ep.cnt, 1);
    return rc;
}

HLC_INTERCEPT(int, epoll_wait, (int epfd, struct epoll_event *events, int maxevents, int timeout))
{
    ENSURE_HLC_INIT;

    return epoll_pwait(epfd, events, maxevents, timeout, NULL);
}

static RETURN_CODE PrepareEpollPwait(int epfd, struct epoll_event *events,
    int maxevents, int timeout, EpollSocket **epSocket)
{
    if (UNLIKELY(epfd < 0 || (uint32_t)epfd >= g_socketMgr.capacity)) {
        HLC_LOG_ERROR("The input epfd is invalid. epfd=%d.", epfd);
        errno = EBADF;
        return HLC_ERR;
    }
    if (UNLIKELY(events == NULL)) {
        HLC_LOG_ERROR("The input events is NULL, epfd=%d.", epfd);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(maxevents <= 0 || timeout < -1)) {
        HLC_LOG_ERROR("Invalid epoll wait parameters. maxevents=%d, timeout=%d, epfd=%d.",
            maxevents, timeout, epfd);
        errno = EINVAL;
        return HLC_ERR;
    }
    LOCK_GUARD(g_socketMgr.lock);
    Socket *socket = g_socketMgr.table[epfd];
    if (socket == NULL) {
        return HLC_OK;
    }
    if (socket->type != SOCKET_TYPE_EPOLL) {
        HLC_LOG_ERROR("This epfd is not epoll fd. epfd=%d, type=%d.", epfd, socket->type);
        errno = EPERM;
        return HLC_ERR;
    }
    *epSocket = GET_EPOLL_SOCKET(socket);
    ATOMIC_ADD((*epSocket)->ep.cnt, 1);
    return HLC_OK;
}

/* 无加速fd时透传系统接口的重查周期(ms): 加速fd可能在 epoll_wait 阻塞期间被 epoll_ctl 动态加入,
 * 而加入动作只更新用户态 waitList, 无法唤醒阻塞在内核 epoll 上的线程, 故需周期性回到HLC复查。 */
#define EPOLL_EMPTY_WAIT_RECHECK_MS 10

static bool IsEpollAccelListEmpty(EpollSocket *epSocket)
{
    SPIN_LOCK_GUARD(epSocket->ep.waitList->spinLock);
    return epSocket->ep.waitList->length == 0;
}

HLC_INTERCEPT(int, epoll_pwait,
    (int epfd, struct epoll_event *events, int maxevents, int timeout, const sigset_t *sigmask))
{
    ENSURE_HLC_INIT;
    EpollSocket *epSocket = NULL;
    if (PrepareEpollPwait(epfd, events, maxevents, timeout, &epSocket) != HLC_OK) {
        return HLC_ERR;
    }
    if (epSocket == NULL) {
        HLC_LOG_ERROR("Could not run here. epfd=%d.", epfd);
        return hlc_nic_epoll_pwait(epfd, events, maxevents, timeout, sigmask);
    }
    int rc;
    if (UNLIKELY(ATOMIC_LOAD(epSocket->ep.quit))) {
        HLC_LOG_ERROR("Epoll wait must be quit. epfd=%d.", epfd);
        errno = EBADF;
        rc = HLC_ERR;
    } else if (IsEpollAccelListEmpty(epSocket) && timeout >= 0) {
        // 无加速fd且有限超时, 直接透传系统接口; 返回后调用方会重新进入并看到新加入的加速fd
        ATOMIC_SUB(epSocket->ep.cnt, 1);
        return hlc_nic_epoll_pwait(epfd, events, maxevents, timeout, sigmask);
    } else if (IsEpollAccelListEmpty(epSocket)) {
        // 无加速fd且无限阻塞: 以有限周期透传系统接口并复查, 否则阻塞期间动态加入的加速fd
        // (如 listen fd) 因无法唤醒内核 epoll 而永远得不到处理, 表现为对端建链一直超时
        while (1) {
            rc = hlc_nic_epoll_pwait(epfd, events, maxevents, EPOLL_EMPTY_WAIT_RECHECK_MS, sigmask);
            if (rc != 0) { // 系统fd就绪或出错
                ATOMIC_SUB(epSocket->ep.cnt, 1);
                return rc;
            }
            if (UNLIKELY(ATOMIC_LOAD(epSocket->ep.quit))) {
                HLC_LOG_ERROR("Epoll wait must be quit. epfd=%d.", epfd);
                errno = EBADF;
                ATOMIC_SUB(epSocket->ep.cnt, 1);
                return HLC_ERR;
            }
            if (!IsEpollAccelListEmpty(epSocket)) {
                break;
            }
        }
        rc = EpollWait(epfd, events, maxevents, timeout, sigmask);
    } else {
        rc = EpollWait(epfd, events, maxevents, timeout, sigmask);
    }
    ATOMIC_SUB(epSocket->ep.cnt, 1);
    return rc;
}

HLC_INTERCEPT(int, select, (int maxfd, fd_set *rdset, fd_set *wrset, fd_set *exset, struct timeval *timeout))
{
    ENSURE_HLC_INIT;
    if (HlcRuntimeEnter() != HLC_OK) {
        return HLC_ERR;
    }
    if (ValidateSelectArgs(maxfd, timeout) != HLC_OK) {
        HlcRuntimeLeave();
        return HLC_ERR;
    }
    HLC_FD_SET hlcFdset = {0};
    SYS_SELECT_PARAMS selectArgs = {0};
    int readyFd = 0;
    InitSelectArgs(maxfd, rdset, wrset, exset, timeout, &selectArgs, &hlcFdset);

    // hlc select, 包括阻塞与非阻塞模式
    int rc = HlcSelect(&selectArgs, &hlcFdset);
    if (rc >= 0) {
        readyFd += rc;
        HlcRuntimeLeave();
        return readyFd;
    }

    HLC_LOG_ERROR("select() error, maxfd=%d, ret=%d.", maxfd, rc);
    HlcRuntimeLeave();
    return rc;
}

HLC_INTERCEPT(int, poll, (struct pollfd *fds, nfds_t nfds, int timeout))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(fds == NULL)) {
        HLC_LOG_ERROR("The input fds is NULL for hlc_poll, nfds=%lu.", (unsigned long)nfds);
        errno = EFAULT;
        return HLC_ERR;
    }
    // poll的毫秒超时归一化为ppoll的timespec语义, timeout为负表示无限阻塞
    struct timespec ts = {0};
    if (timeout >= 0) {
        ts.tv_sec = timeout / MSEC_TO_SEC;
        ts.tv_nsec = (timeout % MSEC_TO_SEC) * MSEC_TO_NSEC;
        return Poll(fds, nfds, &ts, NULL);
    }
    return Poll(fds, nfds, NULL, NULL);
}

HLC_INTERCEPT(int, ppoll, (struct pollfd *fds, nfds_t nfds, const struct timespec *timeout, const sigset_t *sigmask))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(fds == NULL)) {
        HLC_LOG_ERROR("The input fds is NULL for hlc_poll, nfds=%lu.", (unsigned long)nfds);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (timeout != NULL) {
        /* tv_nsec 需在 [0, 1e9) 内；tv_sec 需限制上界，避免换算纳秒时溢出回绕。
         * 负 tv_sec 按 ppoll 语义等价于无限等待，直接置 -1，避免负数乘法溢出。 */
        if (UNLIKELY(timeout->tv_nsec < 0 || timeout->tv_nsec >= SEC_TO_NSEC)) {
            HLC_LOG_ERROR("Invalid ppoll timeout tv_nsec=%ld.", (long)timeout->tv_nsec);
            errno = EINVAL;
            return HLC_ERR;
        }
        if (timeout->tv_sec >= 0) {
            if (UNLIKELY((uint64_t)timeout->tv_sec > (uint64_t)(INT64_MAX / SEC_TO_NSEC))) {
                HLC_LOG_ERROR("Invalid ppoll timeout tv_sec=%ld, which is too large.", (long)timeout->tv_sec);
                errno = EINVAL;
                return HLC_ERR;
            }
        }
    }
    int rc = Poll(fds, nfds, timeout, sigmask);
    return rc;
}

HLC_INTERCEPT(int, setsockopt, (int socket, int level, int option_name,
    const void *option_value, socklen_t option_len))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(socket) || g_socketMgr.table[socket] == NULL)) {
        // debug: unsupported fd or socket is clearified.
        return hlc_nic_setsockopt(socket, level, option_name, option_value, option_len);
    }

    if (UNLIKELY(level != IPPROTO_IP && level != SOL_SOCKET)) {
        return hlc_nic_setsockopt(socket, level, option_name, option_value, option_len);
    }

    if (UNLIKELY(!IsSupportedSockOpt(level, option_name))) {
        return hlc_nic_setsockopt(socket, level, option_name, option_value, option_len);
    }

    Socket *sock = g_socketMgr.table[socket];
    if (sock->type == SOCKET_TYPE_UDP) {
        RETURN_CODE ret = UdpSetSockOpt(GET_UDP_SOCKET(sock), level, option_name, option_value, option_len);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to set udp sock opt, fd=%d, level=%d, optname=%d, ret=%d.",
                socket, level, option_name, ret);
            return HLC_ERR;
        }
    }

    // 记录接收/发送超时, 供阻塞IO路径使用; 数据面不走内核, 无需透传底层fd
    if (level == SOL_SOCKET && (option_name == SO_RCVTIMEO || option_name == SO_SNDTIMEO)) {
        if (UNLIKELY(option_value == NULL || option_len < (socklen_t)sizeof(struct timeval))) {
            HLC_LOG_ERROR("Failed to set sock timeout, option_value or option_len is invalid, fd=%d.", socket);
            errno = EINVAL;
            return HLC_ERR;
        }
        const struct timeval *timeout = (const struct timeval *)option_value;
        if (UNLIKELY(timeout->tv_sec < 0 || timeout->tv_usec < 0 ||
            timeout->tv_usec >= (suseconds_t)SEC_TO_USEC)) {
            HLC_LOG_ERROR("Failed to set sock timeout, timeout value is invalid, fd=%d.", socket);
            errno = EINVAL;
            return HLC_ERR;
        }
        if (option_name == SO_RCVTIMEO) {
            sock->rcvTimeout = *timeout;
        } else {
            sock->sntTimeout = *timeout;
        }
    }

    if (option_name != SO_REUSEADDR) {
        return HLC_OK;
    }
    return hlc_nic_setsockopt(socket, level, option_name, option_value, option_len);
}

HLC_INTERCEPT(int, shutdown, (int fd, int how))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(how != SHUT_RD && how != SHUT_WR && how != SHUT_RDWR)) {
        HLC_LOG_ERROR("Shutdown failed, invalid how argument: %d, fd=%d.", how, fd);
        errno = EINVAL;
        return -1;
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return hlc_nic_shutdown(fd, how);
    }

    Socket *sock = g_socketMgr.table[fd];
    
    if (sock->type == SOCKET_TYPE_TCP_SERVER || sock->type == SOCKET_TYPE_TCP_CLIENT) {
        return TcpSocketShutdown(GET_TCP_SOCKET(sock), how);
    }

    return hlc_nic_shutdown(fd, how);
}

HLC_INTERCEPT(int, getsockopt, (int fd, int level, int optname, void *optval, socklen_t* optlen))
{
    ENSURE_HLC_INIT;
 
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        // debug: unsupported fd or socket is cleared.
        return hlc_nic_getsockopt(fd, level, optname, optval, optlen);
    }

    if (optval == NULL || optlen == NULL) {
        return hlc_nic_getsockopt(fd, level, optname, optval, optlen);
    }
    if (level == SOL_SOCKET && (optname == SO_RCVTIMEO || optname == SO_SNDTIMEO)) {
        // 返回setsockopt保存的超时值, 数据面不走内核, 避免查询与设置不一致
        Socket *sock = g_socketMgr.table[fd];
        if (*optlen < (socklen_t)sizeof(struct timeval)) {
            HLC_LOG_ERROR("getsockopt socket timeout failed, optlen too small.");
            return HLC_ERR;
        }
        *optlen = (socklen_t)sizeof(struct timeval);
        *(struct timeval *)optval =
            (optname == SO_RCVTIMEO) ? sock->rcvTimeout : sock->sntTimeout;
        return HLC_OK;
    }
    if (level == SOL_SOCKET && optname == SO_ERROR) {
        Socket *sock = g_socketMgr.table[fd];
        switch (sock->type) {
            case SOCKET_TYPE_TCP_CLIENT:
            case SOCKET_TYPE_TCP_SERVER:
            case SOCKET_TYPE_TCP:
                if (*optlen < sizeof(int)) {
                    HLC_LOG_ERROR("getsockopt SO_ERROR failed, optlen too small, fd=%d, optlen=%u.",
                        fd, (unsigned)*optlen);
                    return HLC_ERR;
                }
                *optlen = sizeof(int);
                if (sock->status != SOCKET_STATUS_CONNECTED) {
                    *(int *)optval = sock->bgErrno;
                    return HLC_OK;
                }
                *(int *)optval = 0;
                return HLC_OK;
            default:
                HLC_LOG_ERROR("Protocol not supported yet, fd=%d, type=%d", fd, sock->type);
                return HLC_ERR;
        }
    }
    return hlc_nic_getsockopt(fd, level, optname, optval, optlen);
}

HLC_INTERCEPT(ssize_t, writev, (int fd, const struct iovec *iov, int iovcnt))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL || iovcnt <= 0)) {
        return hlc_nic_writev(fd, iov, iovcnt);
    }
    if (UNLIKELY(iov == NULL)) {
        HLC_LOG_ERROR("Tcp writev failed, input iovec is NULL, fd=%d.", fd);
        errno = EFAULT;
        return HLC_ERR;
    }
    /* 内核仅接受 iovcnt <= IOV_MAX(1024)；HLC 接管后必须在此兜底，避免下游按超界
     * iovcnt 遍历调用方 iovec 数组造成越界读/任意地址访问。 */
    if (UNLIKELY(iovcnt > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("Tcp writev failed, iovcnt=%d exceeds limit=%d, fd=%d.",
            iovcnt, MAX_SUPPORTED_IOVEC_LEN, fd);
        errno = EINVAL;
        return HLC_ERR;
    }
    for (int i = 0; i < iovcnt; i++) {
        if (UNLIKELY(iov[i].iov_len > 0 && iov[i].iov_base == NULL)) {
            HLC_LOG_ERROR("Tcp writev failed, iov base is NULL, index=%d, fd=%d.", i, fd);
            errno = EFAULT;
            return HLC_ERR;
        }
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Writev failed, fd=%d, socket type=%d, which is invalid.", fd, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpWritev(GET_TCP_COM_SOCKET(sock), iov, iovcnt);
    }

    HLC_LOG_ERROR("Protocal not supported yet, fd=%d, type=%d.", fd, sock->type);
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, readv, (int fd, const struct iovec *iov, int iovcnt))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL || iovcnt <= 0)) {
        return hlc_nic_readv(fd, iov, iovcnt);
    }
    if (UNLIKELY(iov == NULL)) {
        HLC_LOG_ERROR("Tcp readv failed, input iovec is NULL, fd=%d.", fd);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (UNLIKELY(iovcnt > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("Tcp readv failed, iovcnt=%d exceeds limit=%d, fd=%d.",
            iovcnt, MAX_SUPPORTED_IOVEC_LEN, fd);
        errno = EINVAL;
        return HLC_ERR;
    }
    for (int i = 0; i < iovcnt; i++) {
        if (UNLIKELY(iov[i].iov_len > 0 && iov[i].iov_base == NULL)) {
            HLC_LOG_ERROR("Tcp readv failed, iov base is NULL, index=%d, fd=%d.", i, fd);
            errno = EFAULT;
            return HLC_ERR;
        }
    }

    Socket *sock = g_socketMgr.table[fd];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Readv failed, fd=%d, socket type=%d, which is invalid.", fd, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpReadv(GET_TCP_COM_SOCKET(sock), iov, iovcnt);
    }
    HLC_LOG_ERROR("Protocal not supported yet, fd=%d, type=%d.", fd, sock->type);
    return HLC_ERR;
}

HLC_INTERCEPT(int, fcntl, (int fd, int cmd, ...))
{
    va_list args;
    unsigned long arg = 0;
    bool argOk;

    va_start(args, cmd);
    argOk = HlcTakeFcntlArg(cmd, args, &arg);
    if (UNLIKELY(!argOk)) {
        /* 未收录的命令（平台/内核新增，或本表条件编译未开启）不能返回 EINVAL：HLC 以
         * LD_PRELOAD 劫持全部 fcntl，直接失败会破坏宿主合法调用。按通用整型/指针宽度读取
         * 第三参数后透传给真实 fcntl，由内核按 cmd 语义解释。 */
        arg = (unsigned long)va_arg(args, unsigned long);
    }
    va_end(args);

    ENSURE_HLC_INIT;
    int ret = hlc_nic_fcntl(fd, cmd, arg);

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return ret;
    }
    if (cmd == F_SETFL && ret == 0) {
        Socket *sock = g_socketMgr.table[fd];
        sock->sflag = (uint32_t)arg;
    }
    return ret;
}

HLC_INTERCEPT(int, fcntl64, (int fd, int cmd, ...))
{
    va_list args;
    enum HlcArgKind kind = HlcFcntlArgKind(cmd);
    int ret;

    va_start(args, cmd);
    switch (kind) {
        case HLC_ARG_NONE:
            /* 无第三参数，不执行 va_arg。 */
            ret = fcntl(fd, cmd);
            break;
        case HLC_ARG_INT:
            ret = fcntl(fd, cmd, va_arg(args, int));
            break;
        case HLC_ARG_PTR:
            ret = fcntl(fd, cmd, va_arg(args, void *));
            break;
        case HLC_ARG_UNKNOWN:
        default:
            /* 未收录命令透传给真实 fcntl，避免拦截层把宿主合法调用判为 EINVAL */
            ret = fcntl(fd, cmd, va_arg(args, unsigned long));
            break;
    }
    va_end(args);
    return ret;
}

HLC_INTERCEPT(int, getsockname, (int fd, struct sockaddr *addr, socklen_t *__restrict addrLen))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return hlc_nic_getsockname(fd, addr, addrLen);
    }

    if (CheckGetsocknameArgsWithoutFd(addr, addrLen) != HLC_OK) {
        HLC_LOG_ERROR("Getsockname args is error, fd=%d.", fd);
        return HLC_ERR;
    }

    GetHlcSocketname(g_socketMgr.table[fd], addr, addrLen);
    return HLC_OK;
}

HLC_INTERCEPT(int, getpeername, (int fd, struct sockaddr *addr, socklen_t *__restrict addrLen))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return hlc_nic_getpeername(fd, addr, addrLen);
    }

    if (CheckGetsocknameArgsWithoutFd(addr, addrLen) != HLC_OK) {
        HLC_LOG_ERROR("GetPeersockname args is error, fd=%d.", fd);
        return HLC_ERR;
    }

    int ret = GetHlcPeerSocketname(g_socketMgr.table[fd], addr, addrLen);
    if (ret < 0) {
        errno = ENOTCONN;
        return HLC_ERR;
    }
    return HLC_OK;
}

HLC_INTERCEPT(int, ioctl, (int fd, unsigned long int op, ...))
{
    // 先完成初始化检查，避免 ENSURE_HLC_INIT 提前返回时 va_list 未调用 va_end 造成资源泄漏
    ENSURE_HLC_INIT;
    enum HlcIoctlArgKind argKind = HlcIoctlArgKind(op);
    va_list args;
    void *param = NULL;

    va_start(args, op);
    switch (argKind) {
        case HLC_IOCTL_ARG_NONE:
            /* 无第三参数，不执行 va_arg。 */
            break;
        case HLC_IOCTL_ARG_PTR:
            param = va_arg(args, void *);
            break;
        case HLC_IOCTL_ARG_INT: {
            /* 按值传递的 int 参数按 int 取出，再保留位模式交给底层。 */
            int value = va_arg(args, int);
            param = (void *)(intptr_t)value;
            break;
        }
        case HLC_IOCTL_ARG_RAW: {
            /* 未识别 op：不猜测参数是指针还是标量，直接取 ABI 参数槽位原样透传。
             * 64 位下指针/整数均占一个 8 字节槽位，保持位模式不变交给底层 ioctl；
             * 该值仅透传，绝不在 HLC 内解引用。 */
            param = (void *)va_arg(args, unsigned long);
            break;
        }
        case HLC_IOCTL_ARG_UNKNOWN:
        default:
            va_end(args);
            errno = ENOTTY;
            return -1;
    }
    va_end(args);

    int ret = hlc_nic_ioctl(fd, op, param);
    if (ret < 0) {
        return ret;
    }

    if (UNLIKELY(IsFdOutOfCapacity(fd) || g_socketMgr.table[fd] == NULL)) {
        return ret;
    }

#ifdef FIONBIO
    if (op == FIONBIO) {
        /* 复用第一次取出的参数，避免对 va_list 二次读取。 */
        int *flag = (int *)param;
        if (flag != NULL && *flag == 1) {
            g_socketMgr.table[fd]->sflag |= O_NONBLOCK;
        }
    }
#endif
    return ret;
}

HLC_INTERCEPT(ssize_t, sendmsg, (int socket, const struct msghdr *message, int flags))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(socket) || g_socketMgr.table[socket] == NULL)) {
        return hlc_nic_sendmsg(socket, message, flags);
    }

    if (UNLIKELY(message == NULL)) {
        HLC_LOG_ERROR("Sendmsg failed, input message is NULL, socket fd=%d", socket);
        errno = EFAULT;
        return HLC_ERR;
    }

    Socket *sock = g_socketMgr.table[socket];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Sendmsg failed, socket fd=%d, socket type=%d which is invalid.", socket, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    size_t msgLen = 0;
    if (UNLIKELY(GetMsgTotalLen(message, &msgLen) != HLC_OK)) {
        return HLC_ERR;
    }
    if (UNLIKELY(CheckBufferLen(sock->type, msgLen, true) != HLC_OK)) {
        return HLC_ERR;
    }
    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpSendmsg(GET_TCP_COM_SOCKET(sock), message, flags);
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketSendmsg(GET_UDP_SOCKET(sock), message, flags);
    }
    HLC_LOG_ERROR("Protocal not supported yet.");
    return HLC_ERR;
}

HLC_INTERCEPT(ssize_t, recvmsg, (int socket, struct msghdr *message, int flags))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(socket) || g_socketMgr.table[socket] == NULL)) {
        return hlc_nic_recvmsg(socket, message, flags);
    }

    if (UNLIKELY(message == NULL)) {
        HLC_LOG_ERROR("Recvmsg failed, input message is NULL, socket fd=%d", socket);
        errno = EFAULT;
        return HLC_ERR;
    }

    Socket *sock = g_socketMgr.table[socket];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Recvmsg failed, socket fd=%d, socket type=%d which is invalid.", socket, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    size_t msgLen = 0;
    if (UNLIKELY(GetMsgTotalLen(message, &msgLen) != HLC_OK)) {
        return HLC_ERR;
    }
    if (UNLIKELY(CheckBufferLen(sock->type, msgLen, false) != HLC_OK)) {
        return HLC_ERR;
    }
    if (UNLIKELY(IsHlcDataSocket(sock->type) && msgLen == 0)) {
        return 0;   // 与内核一致：零长缓冲区直接返回 0
    }
    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
        return TcpRecvmsg(GET_TCP_COM_SOCKET(sock), message, flags);
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketRecvmsg(GET_UDP_SOCKET(sock), message, flags);
    }
    HLC_LOG_ERROR("Protocal not supported yet.");
    return HLC_ERR;
}

HLC_INTERCEPT(int, sendmmsg, (int socket, struct mmsghdr *msgvec, unsigned int vlen, int flags))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(socket) || g_socketMgr.table[socket] == NULL)) {
        return hlc_nic_sendmmsg(socket, msgvec, vlen, flags);
    }

    if (UNLIKELY(msgvec == NULL)) {
        HLC_LOG_ERROR("Sendmmsg failed, input message is NULL, socket fd=%d", socket);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (UNLIKELY(vlen > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("Sendmmsg failed, vlen=%u exceeds limit=%d, socket fd=%d.",
            vlen, MAX_SUPPORTED_IOVEC_LEN, socket);
        errno = EINVAL;
        return HLC_ERR;
    }

    Socket *sock = g_socketMgr.table[socket];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Sendmmsg failed, socket fd=%d, socket type=%d which is invalid.", socket, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    for (unsigned int i = 0; i < vlen; i++) {
        size_t msgLen = 0;
        if (UNLIKELY(GetMsgTotalLen(&msgvec[i].msg_hdr, &msgLen) != HLC_OK)) {
            return HLC_ERR;
        }
        if (UNLIKELY(CheckBufferLen(sock->type, msgLen, true) != HLC_OK)) {
            return HLC_ERR;
        }
    }
    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketSendmmsg(GET_UDP_SOCKET(sock), msgvec, vlen, flags);
    }
    HLC_LOG_ERROR("Protocal not supported yet, fd=%d, type=%d.", socket, sock->type);
    return HLC_ERR;
}

HLC_INTERCEPT(int, recvmmsg,
    (int socket, struct mmsghdr *msgvec, unsigned int vlen, int flags, struct timespec *timeout))
{
    ENSURE_HLC_INIT;
    if (UNLIKELY(IsFdOutOfCapacity(socket) || g_socketMgr.table[socket] == NULL)) {
        return hlc_nic_recvmmsg(socket, msgvec, vlen, flags, timeout);
    }

    if (UNLIKELY(msgvec == NULL)) {
        HLC_LOG_ERROR("Recvmmsg failed, input msgvec is NULL, socket fd=%d", socket);
        errno = EFAULT;
        return HLC_ERR;
    }

    if (UNLIKELY(vlen > MAX_SUPPORTED_IOVEC_LEN)) {
        HLC_LOG_ERROR("Recvmmsg failed, vlen=%u exceeds limit=%d, socket fd=%d.",
            vlen, MAX_SUPPORTED_IOVEC_LEN, socket);
        errno = EINVAL;
        return HLC_ERR;
    }

    Socket *sock = g_socketMgr.table[socket];
    if (UNLIKELY(sock->type < SOCKET_TYPE_TCP_SERVER)) {
        HLC_LOG_ERROR("Recvmmsg failed, socket fd=%d, socket type=%d which is invalid.", socket, sock->type);
        errno = EFAULT;
        return HLC_ERR;
    }
    for (unsigned int i = 0; i < vlen; i++) {
        size_t msgLen = 0;
        if (UNLIKELY(GetMsgTotalLen(&msgvec[i].msg_hdr, &msgLen) != HLC_OK)) {
            return HLC_ERR;
        }
        if (UNLIKELY(CheckBufferLen(sock->type, msgLen, false) != HLC_OK)) {
            return HLC_ERR;
        }
    }
    if (sock->type == SOCKET_TYPE_TCP_CLIENT || sock->type == SOCKET_TYPE_TCP_SERVER) {
    } else if (sock->type == SOCKET_TYPE_UDP) {
        return UdpSocketRecvmmsg(GET_UDP_SOCKET(sock), msgvec, vlen, flags, timeout);
    }
    HLC_LOG_ERROR("Protocal not supported yet, fd=%d, type=%d.", socket, sock->type);
    return HLC_ERR;
}