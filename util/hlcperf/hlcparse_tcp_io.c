/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/
#include <stdio.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <sys/uio.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include <errno.h>
#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sched.h>
#include "latency_mgr.h"
#include "common.h"
#include "hlcparse.h"
#include "securec.h"
#include "ubr_trx.h"
#include "statistics.h"
#include "tcp_socket_def.h"
#include "socket_mgr.h"
#include "hlcparse_tcp.h"

void DoWrite(DataExParam *p)
{
    // 构造数据：
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc Write buffer failed.\n");
        return;
    }

    for (uint32_t i = 0; i < p->buflen; i++) {
        buffer[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }

    ssize_t rc = 0;
    ssize_t sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    uint64_t startT = 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rc = write(p->fd, buffer, p->buflen);
        // 打点2
        if (rc < 0) {
            printf("Write to fd=%d fail, writeIdx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            LatencyEnd(p->fd, SEND_LATENCY, startT);
            sntBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Write to fd=%d, write cnt=%llu, write bytes=%zd.\n", p->fd, p->times, sntBytes);
    }
}

void DoSend(DataExParam *p)
{
    // 构造数据：
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc send buffer failed.\n");
        return;
    }

    for (uint32_t i = 0; i < p->buflen; i++) {
        buffer[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }

    ssize_t rc = 0;
    ssize_t sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    uint64_t startT = 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rc = send(p->fd, buffer, p->buflen, p->flag);
        // 打点2
        if (rc < 0) {
            printf("Send to fd=%d fail, sendIdx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            LatencyEnd(p->fd, SEND_LATENCY, startT);
            sntBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Send to fd=%d, send cnt=%llu, sent bytes=%zd.\n", p->fd, p->times, sntBytes);
    }
}

void DoRead(DataExParam *p)
{
    // 构造数据：
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc read buffer failed.\n");
        return;
    }
    ssize_t rc = 0;
    ssize_t rcvBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    uint64_t startT = 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rc = read(p->fd, buffer, p->buflen);
        // 打点2
        if (rc < 0) {
            printf("read to fd=%d fail, readIdx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
            isFail = 1;
            break;
        } else if (rc == 0) {
            printf("ReadLen=0, the peer closed the link. Will close the local commfd=%d.\n", p->fd);
            p->isNeedClose = 1;
            break;
        } else {
            LatencyEnd(p->fd, RECV_LATENCY, startT);
            rcvBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Read to fd=%d, recv cnt=%llu, recv bytes=%zd.\n", p->fd, p->times, rcvBytes);
    }
}

void DoRecv(DataExParam *p)
{
    p->isNeedClose = 0;
    // 构造数据：
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc recv buffer failed.\n");
        return;
    }
    ssize_t rc = 0;
    ssize_t rcvBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    uint64_t startT = 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rc = recv(p->fd, buffer, p->buflen, p->flag);
        // 打点2
        if (rc < 0) {
            printf("Recv to fd=%d fail, recvIdx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
            isFail = 1;
            break;
        } else if (rc == 0) {
            printf("RecvLen=0, the peer closed the link. Will close the local commfd=%d.\n", p->fd);
            p->isNeedClose = 1;
            break;
        } else {
            LatencyEnd(p->fd, RECV_LATENCY, startT);
            rcvBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Recv to fd=%d, recv cnt=%llu, recv bytes=%zd.\n", p->fd, p->times, rcvBytes);
    }
    if (p->isNeedClose) {
        char fdStr[PARAM_MAX_LENGTH];
        char *argv[] = {
            "close",      // argv[0]
            fdStr,        // argv[1] = fd 的字符串形式
            NULL          // 必须以 NULL 结尾
        };
        snprintf_s(fdStr, sizeof(fdStr), sizeof(fdStr) - 1, "%d", p->fd); // 将 int 转为字符串
        ExecuteClose(ARGS_NUM_2, argv);
    }
}

static RETURN_CODE ConstructRttcData(uint8_t **sntf, uint8_t **rcvf, int buflen)
{
    if (sntf == NULL || rcvf == NULL) {
        return HLC_ERR;
    }
    *sntf = (uint8_t*)calloc(1, buflen);
    if (*sntf == NULL) {
        printf("Calloc send buffer failed.\n");
        return HLC_ERR;
    }
    *rcvf = (uint8_t*)calloc(1, buflen);
    if (*rcvf == NULL) {
        FREE_PTR(*sntf);
        printf("Calloc recv buffer failed.\n");
        return HLC_ERR;
    }

    for (int i = 0; i < buflen; i++) {
        (*sntf)[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }

    // 预热recv buffer
    for (size_t i = 0; i < buflen; i++) {
        (*rcvf)[i] = 0;
    }
    return HLC_OK;
}

static uint32_t DoCalcWarmupIters(int fd, uint32_t buflen)
{
    if (fd < 0 || fd >= g_socketMgr.capacity) {
        return 0;
    }

    Socket *sock = g_socketMgr.table[fd];
    if (sock == NULL || buflen == 0 ||
        (sock->type != SOCKET_TYPE_TCP_CLIENT && sock->type != SOCKET_TYPE_TCP_SERVER)) {
        return 0;
    }

    TcpComSocket *tcpSock = GET_TCP_COM_SOCKET(sock);
    UbrTrx *trx = tcpSock->trx;
    uint32_t capTx = trx->ubrTx.capacity;
    uint32_t capRx = trx->ubrRx.capacity;
    uint32_t capacity = capTx > capRx ? capTx : capRx; // 取最大值
    uint32_t pkgN = (buflen + UBR_MSG_PAYLOAD_LEN - 1) / UBR_MSG_PAYLOAD_LEN;
    uint32_t iters = (capacity + pkgN - 1) / pkgN;
    iters = iters < DEFAULT_WARMUP_ITERS ? iters : DEFAULT_WARMUP_ITERS;
    return iters;
}

static RETURN_CODE DoPing(int fd, uint32_t buflen, uint8_t* sntf, uint8_t *rcvf)
{
    if (send(fd, sntf, buflen, 0) != buflen) {
        return HLC_ERR;
    }
    if (recv(fd, rcvf, buflen, 0) != buflen) {
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE DoPong(int fd, uint32_t buflen, uint8_t* sntf, uint8_t *rcvf)
{
    if (recv(fd, rcvf, buflen, 0) != buflen) {
        return HLC_ERR;
    }
    if (send(fd, sntf, buflen, 0) != buflen) {
        return HLC_ERR;
    }
    return HLC_OK;
}

static void DoPrePing(int fd, uint32_t buflen, uint8_t *sntf, uint8_t *rcvf)
{
    if (g_doWarmupMode != DO_WARMUP_ON) {
        return;
    }

    uint32_t iters = DoCalcWarmupIters(fd, buflen);
    for (int i = 0; i < iters; i++) {
        if (DoPing(fd, buflen, sntf, rcvf) != HLC_OK) {
            return; // 提前结束
        }
    }
}

static void DoPrePong(int fd, uint32_t buflen, uint8_t *buffer)
{
    if (g_doWarmupMode != DO_WARMUP_ON) {
        return;
    }

    uint32_t iters = DoCalcWarmupIters(fd, buflen);
    for (int i = 0; i < iters; i++) {
        if (DoPong(fd, buflen, buffer, buffer) != HLC_OK) {
            return; // 提前结束
        }
    }
}

static void FreeRttcData(uint8_t *sntf, uint8_t *rcvf)
{
    FREE_PTR(sntf);
    FREE_PTR(rcvf);
}

void DoRttc(DataExParam *p)
{
    // 构造数据：
    uint8_t *sntf = NULL;
    uint8_t *rcvf = NULL;
    if (ConstructRttcData(&sntf, &rcvf, p->buflen) != HLC_OK) {
        return;
    }

    ssize_t rcs = 0;
    ssize_t rcc = 0;
    uint64_t startT = 0;
    int isFail = 0;
    int fd = p->fd;
    int iops = p->iops >= 0 ? p->iops : 0;
    uint32_t buflen = p->buflen;
    uint64_t iters = p->times;
    int flag = p->flag;
    TokenBucket tb = {0};
    if (TokenBucketInit(&tb, iops, &g_hlcConfig->timerCpuCores) != HLC_OK) {
        printf("Initialize token bucket failed.\n");
        FreeRttcData(sntf, rcvf);
        return;
    }

    DoPrePing(fd, buflen, sntf, rcvf);
    for (uint64_t i = 0; i < iters; i++) {
        if (iops > 0) {
            TokenBucketGetToken(&tb);
        }
        // 打点1
        startT = LatencyStart();
        rcs = send(fd, sntf, buflen, flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rttc fd=%d send fail, idx=%llu, ret=%zd, errno=%d.\n", fd, i, rcs, errno);
            isFail = 1;
            break;
        }
        rcc = recv(fd, rcvf, buflen, flag);
        if (UNLIKELY(rcc <= 0)) {
            printf("Rttc fd=%d recv fail, idx=%llu, ret=%zd, errno=%d.\n", fd, i, rcc, errno);
            isFail = 1;
            break;
        }
        LatencyEnd(fd, TCP_RTT_LATENCY, startT);
        if (g_dataCheckSwitch == DATA_CHECK_ON && DataCheckWithFd(fd, sntf, rcs, rcvf, rcc) != HLC_OK) {
            isFail = 1;
            break;
        }
    }

    FreeRttcData(sntf, rcvf);
    TokenBucketDestroy(&tb);
    printf("Rttc %s.\n", isFail ? "failed" : "success");
}

void DoRtts(DataExParam *p)
{
    ssize_t rcs = 0;
    ssize_t rcc = 0;
    int isFail = 0;
    int fd = p->fd;
    uint32_t buflen = p->buflen;
    uint64_t iters = p->times;
    int flag = p->flag;

    uint8_t *buffer = (uint8_t*)malloc(buflen);
    if (buffer == NULL) {
        printf("Malloc recv buffer failed.\n");
        return;
    }
    for (uint32_t i = 0; i < buflen; i++) {
        buffer[i] = 0;
    }

    DoPrePong(fd, buflen, buffer);
    for (uint64_t i = 0; i < iters; i++) {
        rcc = recv(fd, buffer, buflen, flag);
        if (UNLIKELY(rcc <= 0)) {
            printf("Rtts fd=%d recv fail, idx=%llu, ret=%zd, errno=%d.\n", fd, i, rcc, errno);
            isFail = 1;
            break;
        }
        rcs = send(fd, buffer, (rcc <= buflen ? rcc : buflen), flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rtts fd=%d send fail, idx=%llu, ret=%zd, errno=%d\n", fd, i, rcs, errno);
            isFail = 1;
            break;
        }
    }

    FREE_PTR(buffer);
    printf("Rtts %s.\n", isFail ? "failed" : "success");
}

void DoWritev(DataExParam *p)
{
    // 构造数据：
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc writev buffer failed.\n");
        return;
    }

    for (uint32_t i = 0; i < p->buflen; i++) {
        buffer[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }

    size_t nvec = 1;
    struct iovec vec[1];
    vec[0].iov_base = buffer;
    vec[0].iov_len = p->buflen;

    ssize_t rc = 0;
    ssize_t sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    uint64_t startT = 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rc = writev(p->fd, vec, nvec);
        // 打点2
        if (rc < 0) {
            printf("Writev to fd=%d fail, sendIdx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            LatencyEnd(p->fd, WRITEV_LATENCY, startT);
            sntBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Writev to fd=%d, send cnt=%llu, sent bytes=%zd.\n", p->fd, p->times, sntBytes);
    }
}

void DoReadv(DataExParam *p)
{
    // 构造数据：
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc readv buffer failed.\n");
        return;
    }

    size_t nvec = 1;
    struct iovec vec[1];
    vec[0].iov_base = buffer;
    vec[0].iov_len = p->buflen;

    ssize_t rc = 0;
    ssize_t rcvBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    uint64_t startT = 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rc = readv(p->fd, vec, nvec);
        // 打点2
        if (rc < 0) {
            printf("Readv to fd=%d fail, recvIdx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
            isFail = 1;
            break;
        } else if (rc == 0) {
            printf("RecvLen=0, the peer closed the link. Will close the local commfd=%d.\n", p->fd);
            p->isNeedClose = 1;
            break;
        } else {
            LatencyEnd(p->fd, READV_LATENCY, startT);
            rcvBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Readv to fd=%d, recv cnt=%llu, recv bytes=%zd.\n", p->fd, p->times, rcvBytes);
    }
}

static int FillWritev(struct iovec *iov, size_t bodyLen)
{
    size_t headerLen = 28;  // hcom header为28 Byte
    uint8_t *header = (uint8_t*)calloc(1, headerLen);
    if (header == NULL) {
        printf("Calloc writev header failed.\n");
        return HLC_ERR;
    }
    iov[0].iov_base = header;
    iov[0].iov_len = headerLen;

    uint8_t *body = (uint8_t*)calloc(1, bodyLen);
    if (body == NULL) {
        printf("Calloc writev body failed.\n");
        FREE_PTR(header);
        return HLC_ERR;
    }
    iov[1].iov_base = body;
    iov[1].iov_len = bodyLen;
    for (int i = 0; i < iov[0].iov_len; ++i) {
        header[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }
    for (int i = 0; i < iov[1].iov_len; ++i) {
        body[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }
    return HLC_OK;
}

static void FreeWritev(struct iovec *iov, size_t nvec)
{
    for (int i = 0; i < nvec; ++i) {
        FREE_PTR(iov[i].iov_base);
        iov[i].iov_len = 0;
    }
}

AtomicBool g_rttcVQuit;
AtomicInt g_rttcVCbDone;
AtomicBool g_rttcVBroken;
static void *RttcVRecvMsg(void*)
{
    pthread_setname_np(pthread_self(), "RttcVRecvMsg");
    int recvHdrLen = 28;    // hcom header为28 Byte
    uint8_t *recvHdrBuf = (uint8_t*)calloc(1, recvHdrLen);
    if (recvHdrBuf == NULL) {
        printf("Malloc recv header buffer failed.\n");
        ATOMIC_STORE(g_rttcVBroken, true);
        return NULL;
    }
    int recvBodyLen = 4;    // mmsd ack为4 Byte
    uint8_t *recvBodyBuf = (uint8_t*)calloc(1, recvBodyLen);
    if (recvBodyBuf == NULL) {
        printf("Malloc recv body buffer failed.\n");
        FREE_PTR(recvHdrBuf);
        ATOMIC_STORE(g_rttcVBroken, true);
        return NULL;
    }

    struct epoll_event events[FD_SETSIZE];
    while (!ATOMIC_LOAD(g_rttcVQuit)) {
        int rdCnt = epoll_wait(g_epfd, events, FD_SETSIZE, 500);
        if (rdCnt < 0) {
            printf("Rttcv recv epoll_wait failed, errno=%d.\n", errno);
            ATOMIC_STORE(g_rttcVBroken, true);
            break;
        }
        for (int i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            ssize_t rhdrLen = recv(fd, recvHdrBuf, recvHdrLen, 0);
            if (UNLIKELY(rhdrLen <= 0)) {
                printf("Rttcv fd=%d recv header failed, ret=%zd, errno=%d.\n", fd, rhdrLen, errno);
                ATOMIC_STORE(g_rttcVBroken, true);
                ATOMIC_STORE(g_rttcVQuit, true);
                break;
            }
            ssize_t rBodyLen = recv(fd, recvBodyBuf, recvBodyLen, 0);
            if (UNLIKELY(rBodyLen <= 0)) {
                printf("Rttcv fd=%d recv body failed, ret=%zd, errno=%d.\n", fd, rBodyLen, errno);
                ATOMIC_STORE(g_rttcVBroken, true);
                ATOMIC_STORE(g_rttcVQuit, true);
                break;
            }
            ATOMIC_ADD(g_rttcVCbDone, 1);
        }
    }
    FREE_PTR(recvHdrBuf);
    FREE_PTR(recvBodyBuf);
    close(g_epfd);
    g_epfd = -1;
    return NULL;
}

static int RttcVCreateThread(pthread_t *recvThread)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    int mainCore = sched_getcpu();
    CPU_SET(mainCore + 1, &cpuset);
    if (pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset) != 0) {
        printf("Rttcv set thread affinity failed, cpuCore=%d, errno=%d.\n", mainCore + 1, errno);
        pthread_attr_destroy(&attr);
        return HLC_ERR;
    }
    if (pthread_create(recvThread, &attr, RttcVRecvMsg, NULL) != 0) {
        printf("Rttcv create thread failed. errno=%d.\n", errno);
        pthread_attr_destroy(&attr);
        return HLC_ERR;
    }
    pthread_attr_destroy(&attr);
    return HLC_OK;
}

static int RttcVEpollProc(void)
{
    g_epfd = epoll_create(1);
    if (g_epfd < 0) {
        printf("Rttcv create epoll fd fail, errno=%d.\n", errno);
        return 0;
    }
    int linkCnt = 0;
    for (int idx = 0; idx < MEMSTORE_MULTICAST_NUM; ++idx) {
        if (g_acceptFds[idx] == 0) {
            continue;
        }
        int fd = g_acceptFds[idx];
        ++linkCnt;

        struct epoll_event ev;
        ev.events = EPOLLIN;
        ev.data.fd = fd;
        if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, fd, &ev) < 0) {
            printf("Rttcv epoll add failed, epfd=%d, fd=%d.\n", g_epfd, fd);
            close(g_epfd);
            g_epfd = -1;
            return 0;
        }
    }
    return linkCnt;
}

static int InitRttcVParams(int *linkCnt, pthread_t *recvThread)
{
    static bool initialized = false;
    if (!initialized) {
        ATOMIC_INIT(g_rttcVQuit, false);
        ATOMIC_INIT(g_rttcVCbDone, 0);
        ATOMIC_INIT(g_rttcVBroken, false);
        initialized = true;
    } else {
        ATOMIC_STORE(g_rttcVQuit, false);
        ATOMIC_STORE(g_rttcVCbDone, 0);
        ATOMIC_STORE(g_rttcVBroken, false);
    }

    *linkCnt = RttcVEpollProc();
    if (*linkCnt <= 0) {
        return HLC_ERR;
    }

    if (RttcVCreateThread(recvThread) != HLC_OK) {
        close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }
    return HLC_OK;
}

void DoRttcV(DataExParam *p)
{
    int linkCnt = 0;
    pthread_t recvThread;
    if (InitRttcVParams(&linkCnt, &recvThread) != HLC_OK) {
        return;
    }

    TokenBucket tb = {0};
    if (TokenBucketInit(&tb, p->iops, &g_hlcConfig->timerCpuCores) != HLC_OK) {
        printf("Initialize token bucket failed.\n");
        ATOMIC_STORE(g_rttcVBroken, true);
        p->times = 0;
    }
    size_t nvec = 2;    // 消息构造分为 2 部分
    struct iovec writevec[2];    // 消息构造分为 2 部分
    if (FillWritev(writevec, p->buflen) != HLC_OK) {
        ATOMIC_STORE(g_rttcVBroken, true);
        p->times = 0;
    }
    for (int i = 0; i < p->times; ++i) {
        if (p->iops > 0) {
            TokenBucketGetToken(&tb);
        }
        uint64_t startT = LatencyStart();
        int fd = 0;
        for (int commFdIdx = 0; commFdIdx < MEMSTORE_MULTICAST_NUM; ++commFdIdx) {
            if (g_acceptFds[commFdIdx] == 0) {
                continue;
            }
            fd = g_acceptFds[commFdIdx];
            ssize_t writevLen = writev(fd, writevec, nvec);
            if (writevLen < 0) {
                printf("Rttcv fd=%d send fail, idx=%d, ret=%zd, errno=%d.\n", fd, i, writevLen, errno);
                ATOMIC_STORE(g_rttcVBroken, true);
                break;
            }
        }
        while (ATOMIC_LOAD(g_rttcVCbDone) != linkCnt && !ATOMIC_LOAD(g_rttcVBroken)) {}
        ATOMIC_STORE(g_rttcVCbDone, 0);
        if (ATOMIC_LOAD(g_rttcVBroken)) {
            break;
        }
        LatencyEnd((uint32_t)fd, TCP_RTT_V_LATENCY, startT);
    }
    ATOMIC_STORE(g_rttcVQuit, true);
    pthread_join(recvThread, NULL);
    FreeWritev(writevec, nvec);
    TokenBucketDestroy(&tb);
    printf("Rttcv %s.\n", ATOMIC_LOAD(g_rttcVBroken) ? "failed" : "success");
}

static int InitRttsVParams(DataExParam *p, uint8_t **recvHdrBuf, uint8_t **recvBodyBuf, struct iovec *iov)
{
    g_epfd = epoll_create(1);
    if (g_epfd < 0) {
        printf("Rttsv create epoll fd fail, errno=%d.\n", errno);
        return HLC_ERR;
    }
    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.fd = p->fd;
    if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, p->fd, &ev) < 0) {
        printf("Rttsv epoll add failed, epfd=%d, fd=%d\n", g_epfd, p->fd);
        close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }

    int recvHdrLen = 28;    // hcom header为28 Byte
    *recvHdrBuf = (uint8_t*)calloc(1, recvHdrLen);
    if (*recvHdrBuf == NULL) {
        printf("Malloc recv header buffer failed.\n");
        close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }
    int recvBodyLen = p->buflen;
    *recvBodyBuf = (uint8_t*)calloc(1, recvBodyLen);
    if (*recvBodyBuf == NULL) {
        printf("Malloc recv body buffer failed.\n");
        FREE_PTR(*recvHdrBuf);
        close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }

    if (FillWritev(iov, 4) != HLC_OK) {    // mmsd ack为4 Byte
        FREE_PTR(*recvHdrBuf);
        FREE_PTR(*recvBodyBuf);
        close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }
    return HLC_OK;
}

void DoRttsV(DataExParam *p)
{
    int recvHdrLen = 28;    // hcom header为28 Byte
    uint8_t *recvHdrBuf = NULL;
    int recvBodyLen = p->buflen;
    uint8_t *recvBodyBuf = NULL;
    size_t nvec = 2;    // 消息构造分为 2 部分
    struct iovec writevec[2];    // 消息构造分为 2 部分
    if (InitRttsVParams(p, &recvHdrBuf, &recvBodyBuf, writevec) != HLC_OK) {
        return;
    }

    int isFail = 0;
    int reaminTimes = 0;
    struct epoll_event events[FD_SETSIZE];
    while (reaminTimes < p->times && !isFail) {
        int rdCnt = epoll_wait(g_epfd, events, FD_SETSIZE, 500);
        if (rdCnt < 0) {
            printf("Rttsv recv epoll_wait failed, errno=%d.\n", errno);
            break;
        }
        for (int i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            ssize_t rHdrLen = recv(p->fd, recvHdrBuf, recvHdrLen, 0);
            if (rHdrLen <= 0) {
                printf("Rttcv fd=%d recv fail, idx=%d, ret=%zd, errno=%d.\n", p->fd, reaminTimes, rHdrLen, errno);
                isFail = 1;
                break;
            }
            ssize_t rBodyLen = recv(p->fd, recvBodyBuf, recvBodyLen, 0);
            if (rBodyLen <= 0) {
                printf("Rttcv fd=%d recv fail, idx=%d, ret=%zd, errno=%d.\n", p->fd, reaminTimes, rBodyLen, errno);
                isFail = 1;
                break;
            }
            ssize_t writevLen = writev(fd, writevec, nvec);
            if (writevLen < 0) {
                printf("Rttsv fd=%d send fail, idx=%u, ret=%d, errno=%d\n", fd, reaminTimes, writevLen, errno);
                isFail = 1;
                break;
            }
            ++reaminTimes;
        }
    }
    FREE_PTR(recvHdrBuf);
    FREE_PTR(recvBodyBuf);
    FreeWritev(writevec, nvec);
    close(g_epfd);
    g_epfd = -1;
    printf("Rttsv %s.\n", isFail ? "failed" : "success");
}

int CheckFd(int fd)
{
    if (UNLIKELY(fd < 0 || fd >= (int)g_socketMgr.capacity || g_socketMgr.table[fd] == NULL)) {
        return -1;
    }
    return 0;
}

static int ActiveStandbySwitchRttc(DataExParam *p, uint8_t *sntf, uint8_t *rcvf, uint32_t pos)
{
    ssize_t rcs = 0, rcc = 0, sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    uint64_t startT = 0;
    struct timespec t;
    if (p->fd < 0 || p->fd >= FD_SETSIZE) {
        return 1;
    }
    int standbyFd = g_activeStandbyFds[p->fd];
    if (UNLIKELY(CheckFd(standbyFd) < 0)) {
        printf("standby fd is invalid, fd=%d, standbyFd=%d.\n", p->fd, standbyFd);
        return 1;
    }
    uint64_t i = pos;
    for (i = pos; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rcs = send(standbyFd, sntf, p->buflen, p->flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rttcs fd=%d send fail, idx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rcs, errno);
            isFail = 1;
            break;
        }
        rcc = recv(standbyFd, rcvf, p->buflen, p->flag);
        if (UNLIKELY(rcc <= 0)) {
            printf("Rttcs fd=%d recv fail, idx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rcc, errno);
            isFail = 1;
            break;
        }
        LatencyEnd(standbyFd, TCP_RTT_LATENCY, startT);
        if (g_dataCheckSwitch == DATA_CHECK_ON && DataCheckWithFd(standbyFd, sntf, rcs, rcvf, rcc) != HLC_OK) {
            isFail = 1;
            break;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }
    if (isFail == 0) {
        sntf[0] = 0xFE; // 设置recv结束标志位
        rcs = send(standbyFd, sntf, p->buflen, p->flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rttcs fd=%d send fail, idx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rcs, errno);
            isFail = 1;
        }
    }
    return isFail;
}

void DoRttcS(DataExParam *p)
{
    // 构造数据：
    uint8_t *sntf = NULL;
    uint8_t *rcvf = NULL;
    if (ConstructRttcData(&sntf, &rcvf, p->buflen) != HLC_OK) {
        return;
    }

    ssize_t rcs = 0;
    ssize_t rcc = 0;
    uint64_t startT = 0;
    int isFail = 0;
    uint64_t i;
    TokenBucket tb = {0};
    if (TokenBucketInit(&tb, p->iops, &g_hlcConfig->timerCpuCores) != HLC_OK) {
        printf("Initialize token bucket failed.\n");
        FREE_PTR(sntf);
        FREE_PTR(rcvf);
        return;
    }
    for (i = 0; i < p->times; i++) {
        if (p->iops > 0) {
            TokenBucketGetToken(&tb);
        }
        // 打点1
        startT = LatencyStart();
        rcs = send(p->fd, sntf, p->buflen, p->flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rttcs fd=%d send fail, idx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rcs, errno);
            isFail = 1;
            break;
        }
        rcc = recv(p->fd, rcvf, p->buflen, p->flag);
        if (UNLIKELY(rcc <= 0)) {
            printf("Rttcs fd=%d recv fail, idx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rcc, errno);
            isFail = 1;
            break;
        }
        LatencyEnd(p->fd, TCP_RTT_LATENCY, startT);
        if (g_dataCheckSwitch == DATA_CHECK_ON && DataCheckWithFd(p->fd, sntf, rcs, rcvf, rcc) != HLC_OK) {
            isFail = 1;
            break;
        }
    }

    if (isFail == 1 && i < p->times) {
        printf("Current link failure, switch to standby link.\n");
        isFail = ActiveStandbySwitchRttc(p, sntf, rcvf, i);
    }
    FREE_PTR(sntf);
    FREE_PTR(rcvf);
    TokenBucketDestroy(&tb);
    printf("Rttcs %s.\n", isFail ? "failed" : "success");
}

void DoRttsS(DataExParam *p)
{
    uint8_t *rcvf = (uint8_t*)malloc(p->buflen);
    if (rcvf == NULL) {
        printf("Malloc recv buffer failed.\n");
        return;
    }
    for (uint32_t i = 0; i < p->buflen; i++) {
        rcvf[i] = 0;
    }

    ssize_t rcs = 0;
    ssize_t rcc = 0;
    int isFail = 0;
    for (uint64_t i = 0; i < p->times; i++) {
        rcc = recv(p->fd, rcvf, p->buflen, p->flag);
        if (UNLIKELY(rcc <= 0)) {
            printf("Rttss fd=%d recv fail, idx=%llu, ret=%zd, errno=%d.\n", p->fd, i, rcc, errno);
            isFail = 1;
            break;
        }
        if (UNLIKELY(rcvf[0] == 0xFE)) {
            printf("Rttss fd=%d recv end, idx=%llu\n", p->fd, i);
            isFail = 0;
            break;
        }
        rcs = send(p->fd, rcvf, (rcc <= p->buflen ? rcc : p->buflen), p->flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rttss fd=%d send fail, idx=%llu, ret=%zd, errno=%d\n", p->fd, i, rcs, errno);
            isFail = 1;
            break;
        }
    }

    FREE_PTR(rcvf);
    printf("Rttss %s.\n", isFail ? "failed" : "success");
}
