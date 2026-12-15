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
#include <sys/socket.h>
#include <sys/epoll.h>
#include <sys/select.h>
#include <sys/eventfd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <string.h>
#include <signal.h>
#include <fcntl.h>
#include <readline/readline.h>
#include <sys/uio.h>
#include <inttypes.h>
#include "latency_mgr.h"
#include "common.h"
#include "hlcparse.h"
#include "securec.h"
#include "ubr_trx.h"
#include "statistics.h"
#include "tcp_socket_def.h"
#include "socket_mgr.h"

#define MAX_BYTE_NUM 255
#define PARAM_MAX_LENGTH 32
#define MEMSTORE_MULTICAST_NUM 7
#define MAX_ACCEPT_CONCURRENT_THREAD_NUM 128  // accept并发线程数上限

typedef enum {
    SOCK_MODE_BLOCK = 0,
    SOCK_MODE_NONBLOCK = 1,
    SOCK_MODE_CNT,
} SOCK_MODE;

typedef struct {
    int fd;
    int buflen;
    int iops;
    uint64_t times;
    int flag;
    int isNeedClose;
    DATA_OPERATION operation;
} DataExParam;

DataCheckSwitch g_dataCheckSwitch = DATA_CHECK_OFF;
SOCK_MODE g_sockMode = SOCK_MODE_BLOCK;
MUXER_MODE g_muxerMode = MUXER_NONE;
int g_muxerTimeout = 0;
MUXER_TGR_MODE g_muxerTrgMode = MUXER_TGR_LT;
int g_epfd = -1;
uint8_t g_lstFds[FD_SETSIZE] = {0};
uint8_t g_commFds[FD_SETSIZE] = {0};
uint8_t g_acceptFds[MEMSTORE_MULTICAST_NUM] = {0};
int g_activeStandbyFds[FD_SETSIZE] = {0};  // fd 可达 FD_SETSIZE-1，不能用 uint8_t 存(>255 会截断)
pthread_mutex_t g_commMutexs[FD_SETSIZE] = {[0 ... FD_SETSIZE - 1] = PTHREAD_MUTEX_INITIALIZER};
struct timeval g_selectTimeout = {0};
int g_selectWakeFd = -1;  // 唤醒select线程的eventfd，fd集合变化时写入
pthread_mutex_t g_selectMutex = PTHREAD_MUTEX_INITIALIZER;  // 仅保护fd集合，select期间不持锁
pthread_mutex_t g_acceptMutex = PTHREAD_MUTEX_INITIALIZER;  // 用于防止多线程accept并发执行
#define DEFAULT_WARMUP_ITERS 100000
#define RTTCS_RCV_TIMEOUT_MS 5000  // rttcs阻塞recv接收超时时间，单位ms，超时视为链路故障切换到备链路
typedef enum {
    DO_WARMUP_ON = 0,
    DO_WARMUP_OFF,
} WarmupMode;
WarmupMode g_doWarmupMode = DO_WARMUP_ON;

static void WakeSelectThread(void);

void ExecuteSwitchDataCheck(int argc, char *argv[]);
void ExecuteSetSockMode(int argc, char *argv[]);
void ExecuteConnect(int argc, char *argv[]);
void ExecuteListen(int argc, char *argv[]);
void ExecuteSetMode(int argc, char *argv[]);
void ExecuteAccept(int argc, char *argv[]);
void ExecuteClose(int argc, char *argv[]);
void ExecuteShutdown(int argc, char *argv[]);
void ExecuteSend(int argc, char *argv[]);
void ExecuteRecv(int argc, char *argv[]);
void ExecuteRttc(int argc, char *argv[]);
void ExecuteRtts(int argc, char *argv[]);
void ExecuteWritev(int argc, char *argv[]);
void ExecuteReadv(int argc, char *argv[]);
void ExecuteRttcV(int argc, char *argv[]);
void ExecuteRttsV(int argc, char *argv[]);
void ExecuteTimeout(int argc, char *argv[]);
void ExecuteSetStandby(int argc, char *argv[]);
void ExecuteRttcStandby(int argc, char *argv[]);
void ExecuteRttsStandby(int argc, char *argv[]);
void ExecuteSetWarmup(int argc, char *argv[]);
void ExecuteWrite(int argc, char *argv[]);
void ExecuteRead(int argc, char *argv[]);

Command g_tcpCommands[] = {
    {"switchcheck", ExecuteSwitchDataCheck, "switchcheck [on/off]"},
    {"setsockmode", ExecuteSetSockMode, "setsockmode [nonblock/block]"},
    {"connect", ExecuteConnect, "connect [client_ip:client_port] [server_ip:server_port]->connectfd"},
    {"listen", ExecuteListen, "listen [server_ip:server_port]->listenfd"},
    {"setmode", ExecuteSetMode, "setmode [none/select/epoll/epoll1] [lt/et] [timeout]"},
    {"accept", ExecuteAccept, "accept [listenfd]->acceptfd [concurrent] [threadNum]"},
    {"close", ExecuteClose, "close [connectfd/acceptfd/listenfd/epfd]"},
    {"shutdown", ExecuteShutdown, "shutdown [connectfd/acceptfd/listenfd] [how: 0:RD/1:WR/2:RDWR]"},
    {"send", ExecuteSend, "send [connectfd/acceptfd] [blocksize] [iops] [times] [nonblock/block]"},
    {"recv", ExecuteRecv, "recv [connectfd/acceptfd] [buflen] [iops] [times] [nonblock/block]"},
    {"rttc", ExecuteRttc, "rttc [connectfd/acceptfd] [blocksize] [iops] [times] [nonblock/block]"},
    {"rtts", ExecuteRtts, "rtts [connectfd/acceptfd] [buflen] [iops] [times] [nonblock/block]"},
    {"rttcs", ExecuteRttcStandby, "rttcs [connectfd/acceptfd] [blocksize] [iops] [times] [nonblock/block]"},
    {"rttss", ExecuteRttsStandby, "rttss [connectfd/acceptfd] [buflen] [iops] [times] [nonblock/block]"},
    {"writev", ExecuteWritev, "writev [connectfd/acceptfd] [blocksize] [iops] [times] [nonblock/block]"},
    {"readv", ExecuteReadv, "readv [connectfd/acceptfd] [buflen] [iops] [times] [nonblock/block]"},
    {"rttcv", ExecuteRttcV, "rttcv [connectfd/acceptfd] [blocksize] [iops] [times] [nonblock/block]"},
    {"rttsv", ExecuteRttsV, "rttsv [connectfd/acceptfd] [buflen] [iops] [times] [nonblock/block]"},
    {"timeout", ExecuteTimeout, "timeout [0:connect front map/1:connect after map/2:accept front map"
        "/3:connect after map/4:close] [time]"},
    {"setstandby", ExecuteSetStandby, "setstandby [activefd] [standbyfd]"},
    {"getshmaddr", ExcuteGetShmAddr, "getshmaddr [shmname]"},
    {"switchwarmup", ExecuteSetWarmup, "switchwarmup [on/off]"},
    {"read", ExecuteRead, "read [connectfd/acceptfd] [buflen] [iops] [times] [nonblock/block]"},
    {"write", ExecuteWrite, "write [connectfd/acceptfd] [buflen] [iops] [times] [nonblock/block]"},
    {NULL, NULL, NULL} // 结束标记
};

static int CheckDataExchangeParam(int argc, char *argv[], DataExParam *out)
{
    if (argc != ARGS_NUM_5 && argc != ARGS_NUM_6) {
        printf("Invalid arg num.\n");
        return HLC_ERR; // 参数错误
    }

    // 参数1表示fd
    if (StrToInt(argv[1], &out->fd) != HLC_OK || out->fd < 0 || out->fd >= FD_SETSIZE) {
        printf("Invalid argument: \"%s\".\n", argv[1]);
        return HLC_ERR;
    }
    // 参数2表示buffer的大小
    if (StrToInt(argv[2], &out->buflen) != HLC_OK || out->buflen <= 0) {
        printf("Invalid argument: \"%s\".\n", argv[2]);
        return HLC_ERR;
    }
    // 参数3表示iops
    if (StrToInt(argv[3], &out->iops) != HLC_OK || out->iops < 0) {
        printf("Invalid argument: \"%s\".\n", argv[3]);
        return HLC_ERR;
    }
    const char *timesStr = argv[ARGS_NUM_4];
    if (timesStr == NULL || timesStr[0] == '\0' || timesStr[0] < '0' || timesStr[0] > '9') {
        printf("Invalid argument: \"%s\".\n", argv[ARGS_NUM_4]);
        return HLC_ERR;
    }
    char *endptr;
    errno = 0;
    unsigned long long val = strtoull(timesStr, &endptr, DECIMAL_BASE);  // 参数4表示times
    if (errno == ERANGE || *endptr != '\0' || val > UINT64_MAX) {
        printf("Invalid argument: \"%s\".\n", argv[ARGS_NUM_4]);
        return HLC_ERR;
    }
    out->times = (uint64_t)val;

    if (argc == ARGS_NUM_5 || strcmp(argv[5], "block") == 0) { // 参数5表示阻塞
        out->flag = 0;
        return HLC_OK;
    } else if (strcmp(argv[5], "nonblock") == 0) { // 参数5表示是否为非阻塞
        out->flag = MSG_DONTWAIT;
        return HLC_OK;
    }

    printf("Invalid argument: \"%s\".\n", argv[5]); // 参数5为非法输入
    return HLC_ERR;
}

static inline void PrintShm(int fd)
{
    TcpComSocket *tcpComSocket = GET_TCP_COM_SOCKET(g_socketMgr.table[fd]);
    if (tcpComSocket == NULL) {
        printf("Socket is null.\n");
        return;
    }
    printf("Export addr: %p, name: %s.\n", tcpComSocket->trx->localShm.addr, tcpComSocket->trx->localShm.name);
    printf("Import addr: %p, name: %s.\n", tcpComSocket->trx->remoteShm.addr, tcpComSocket->trx->remoteShm.name);
    return;
}

static inline uint64_t GetCurrentNsTime(struct timespec *t)
{
    if (UNLIKELY(t == NULL)) {
        struct timespec newT;
        clock_gettime(CLOCK_MONOTONIC, &newT);
        return newT.tv_sec * SEC_TO_NANOSEC + newT.tv_nsec;
    }
    clock_gettime(CLOCK_MONOTONIC, t);
    return t->tv_sec * SEC_TO_NANOSEC + t->tv_nsec;
}

static inline void SpinSleep(uint64_t timeNs, struct timespec *t)
{
    if (timeNs == 0) {
        return;
    }

    uint64_t lastTime = GetCurrentNsTime(t);
    while (GetCurrentNsTime(t) < lastTime + timeNs) {
        // isNeedSleep
    }; // spin
}

static int CreateTcpSocketAndBind(struct sockaddr_in *addr)
{
    // assert addr != NULL, 内部使用传参用栈变量，不会为空
    int type = (g_sockMode == SOCK_MODE_NONBLOCK) ? (SOCK_STREAM | SOCK_NONBLOCK) : SOCK_STREAM;
    int fd = socket(AF_INET, type, 0);
    if (fd < 0) {
        printf("Create socket failed, errno=%d.\n", errno);
        return fd;
    }

    // reuseip
    int opt = 1;
    int rc = setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    if (rc < 0) {
        printf("set reuse socket fail, errno=%d.\n", errno);
        (void)close(fd);
        fd = -1;
        return rc;
    }
    rc = bind(fd, (struct sockaddr*)addr, sizeof(struct sockaddr_in));
    if (rc < 0) {
        printf("Bind client addr failed, errno=%d.\n", errno);
        (void)close(fd);
        fd = -1;
        return rc;
    }
    return fd;
}

void AttachTcpCommand(Command **out)
{
    if (out != NULL) {
        *out = g_tcpCommands;
    }
}

void ExecuteSetSockMode(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    if (strcmp(argv[1], "nonblock") == 0) {
        g_sockMode = SOCK_MODE_NONBLOCK;
    } else if (strcmp(argv[1], "block") == 0) {
        g_sockMode = SOCK_MODE_BLOCK;
    } else {
        printf("Invalid sock mode, \"nonblock\" or \"block\" are needed.\n");
        return;
    }

    printf("Set socket mode to \"%s\".\n", argv[1]);
}

void ExecuteSwitchDataCheck(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    if (strcmp(argv[1], "on") == 0) {
        g_dataCheckSwitch = DATA_CHECK_ON;
    } else if (strcmp(argv[1], "off") == 0) {
        g_dataCheckSwitch = DATA_CHECK_OFF;
    } else {
        printf("Invalid status, \"on\" or \"off\" are needed.\n");
        return;
    }

    printf("Data Check switch is \"%s\".\n", argv[1]);
}

static int CheckIpAndPort(char *argv[], char *clientIp, char *serverIp, uint16_t *clientPort, uint16_t *serverPort)
{
    if ((CheckIpport(argv[1], clientIp, clientPort, 0, SOCKET_TYPE_TCP) != HLC_OK) ||
        (CheckIpport(argv[2], serverIp, serverPort, 0, SOCKET_TYPE_TCP) != HLC_OK)) {  // 索引为2的参数
        printf("Invalid [ip:port] format.\n");
        return -1;
    }

    if (strncmp(clientIp, g_hlcConfig->ip, MAX_IP_LENGTH) != 0) {
        printf("Request ip not match hlc config ip, ipStr=%s, ipconfig=%s\n", clientIp, g_hlcConfig->ip);
        return -1;
    }
    return 0;
}

void ExecuteConnect(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Invalid arg num.\n");
        return;
    }

    char clientIp[MAX_IP_LENGTH] = {0};
    uint16_t clientPort = 0;
    char serverIp[MAX_IP_LENGTH] = {0};
    uint16_t serverPort = 0;
    if (CheckIpAndPort(argv, clientIp, serverIp, &clientPort, &serverPort) != 0) {
        return;
    }

    struct sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(serverPort);
    serverAddr.sin_addr.s_addr = inet_addr(serverIp);
    struct sockaddr_in clientAddr;
    clientAddr.sin_family = AF_INET;
    clientAddr.sin_port = htons(clientPort);
    clientAddr.sin_addr.s_addr = inet_addr(clientIp);
    int fd = CreateTcpSocketAndBind(&clientAddr);
    if (fd < 0) { // 不加回显，内部已经添加
        return;
    }

    (void)InitFdStats(fd); // 确保创建好

    errno_t lastErrno = errno;
    errno = 0;
    uint64_t startT = LatencyStart();
    int rc = connect(fd, (struct sockaddr*)&serverAddr, sizeof(struct sockaddr_in));
    while (rc != HLC_OK && (errno == EINPROGRESS || errno == EALREADY)) {
        rc = connect(fd, (struct sockaddr*)&serverAddr, sizeof(struct sockaddr_in));
    }
    LatencyEnd(fd, TCP_CONNECT_LATENCY, startT);
    if (rc < 0 && (errno != 0 && errno != EISCONN)) {
        printf("Connect to sever failed, errno=%d\n", errno);
        (void)close(fd);
        fd = -1;
        return;
    }
    errno = lastErrno;
    printf("Connect to server success, fd=%d.\n", fd);
    PrintShm(fd);
    PrintfConnectDelay(fd, TCP_CONNECT_LATENCY);
}

static inline void PrintListenShm(int fd)
{
    TcpListenSocket *tcpListenSocket = GET_TCP_LISTEN_SOCKET(g_socketMgr.table[fd]);
    if (tcpListenSocket == NULL || tcpListenSocket->listener == NULL) {
        return;
    }

    printf("addr: %p, name: %s.\n", tcpListenSocket->listener->listenerShm.addr,
        tcpListenSocket->listener->listenerShm.name);

    return;
}

static void AddListenFdToMuxer(int fd)
{
    // 在此之前已完成bind、listen操作，确保listenFd为可用的fd
    if (g_muxerMode == MUXER_EPOLL || g_muxerMode == MUXER_EPOLL1 || g_muxerMode == MUXER_EPOLL_PWAIT) {
        struct epoll_event ev;
        ev.events = EPOLLIN;
        ev.data.fd = fd;
        if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, fd, &ev) == -1) {
            printf("Add fd to epoll failed, epfd=%d, fd=%d, errno=%d\n", g_epfd, fd, errno);
            (void)close(fd);
            return;
        }
        g_lstFds[fd] = 1;
    } else if (g_muxerMode == MUXER_SELECT) {
        (void)pthread_mutex_lock(&g_selectMutex);
        g_lstFds[fd] = 1;
        (void)pthread_mutex_unlock(&g_selectMutex);
        WakeSelectThread();
    }
}

void ExecuteListen(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    char serverIp[MAX_IP_LENGTH] = {0};
    uint16_t serverPort = 0;
    if (CheckIpport(argv[1], serverIp, &serverPort, 0, SOCKET_TYPE_TCP) != HLC_OK) {
        printf("Invalid [ip:port] format\n");
        return;
    }

    if (strncmp(serverIp, g_hlcConfig->ip, MAX_IP_LENGTH) != 0) {
        printf("Request ip not match hlc config ip, ipStr=%s, ipconfig=%s\n", serverIp, g_hlcConfig->ip);
        return;
    }

    struct sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(serverPort);
    if (inet_pton(AF_INET, serverIp, &serverAddr.sin_addr) != 1) {
        printf("Invalid [ip:port] format\n");
        return;
    }

    int fd = CreateTcpSocketAndBind(&serverAddr);
    if (fd < 0) { // 不加回显，内部已经添加
        return;
    }

    int rc = listen(fd, 0);
    if (rc < 0) {
        printf("Server listen failed, errno=%d.\n", errno);
        (void)close(fd);
        fd = -1;
        return;
    }
    printf("Listen fd: %d.\n", fd);
    PrintListenShm(fd);

    if (fd < 0 || fd >= FD_SETSIZE) {
        printf("Listen fd=%d out of range [0, %d), close it.\n", fd, FD_SETSIZE);
        (void)close(fd);
        return;
    }
    AddListenFdToMuxer(fd);
}

static int IsListenFd(int fd)
{
    if (g_lstFds[fd]) {
        return 1;
    }

    return 0;
}

static int EpollListenFdProcess(int listenFd)
{
    struct sockaddr_in remoteAddr;
    socklen_t addrLen = (socklen_t)sizeof(struct sockaddr_in);
    printf("[Server] start accept. listenFd=%d\n", listenFd);
    int cfd = accept(listenFd, (struct sockaddr*)&remoteAddr, &addrLen);
    if (cfd < 0) {
        printf("[Server] accept failed, errno=%d.\n", errno);
        return HLC_ERR;
    }
    printf("[Server] commFd=%d, accept success.\n", cfd);
    PrintShm(cfd);
    (void)InitFdStats(cfd);
    struct epoll_event ev;
    if (g_muxerTrgMode == MUXER_TGR_ET) {
        ev.events = EPOLLIN | EPOLLET; // 边缘触发模式
        ev.data.fd = cfd;
    } else {
        ev.events = EPOLLIN;           // 水平触发模式
        ev.data.fd = cfd;
    }
    if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, cfd, &ev) == -1) {
        printf("[Server] epoll_ctl add client failed. epfd=%d, commFd=%d, errno=%d\n", g_epfd, cfd, errno);
        (void)close(cfd);
        return HLC_ERR;
    }
    return HLC_OK;
}

void DoRecv(DataExParam *p);
static void *ExecuteDoRecv(void *arg)
{
    DataExParam *param = (DataExParam *)arg;
    DoRecv(param);
    (void)sleep(1);   // 等待1s，确保所有数据状态已刷新
    (void)pthread_mutex_unlock(&g_commMutexs[param->fd]);
    FREE_PTR(param);
}

void TcpCommFdProcess(char *input)
{
    char funcName[PARAM_MAX_LENGTH] = {0};
    char commfd[PARAM_MAX_LENGTH] = {0};
    char bufLen[PARAM_MAX_LENGTH] = {0};
    char iops[PARAM_MAX_LENGTH] = {0};
    char times[PARAM_MAX_LENGTH] = {0};
    char sockMode[PARAM_MAX_LENGTH] = {0};

    int rc = sscanf_s(input, "%s %s %s %s %s %s", funcName, sizeof(funcName), commfd, sizeof(commfd),
        bufLen, sizeof(bufLen), iops, sizeof(iops), times, sizeof(times), sockMode, sizeof(sockMode));
    if (rc != (ARGS_NUM_6)) {
        printf("Invalid input format.\n");
        return;
    }

    if (strcmp(funcName, "recv") != 0 || (strcmp(sockMode, "block") != 0 && strcmp(sockMode, "nonblock") != 0)) {
        printf("Error command.\n");
        return;
    }

    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }
    char *args[ARGS_NUM_6] = {funcName, commfd, bufLen, iops, times, sockMode};
    if (CheckDataExchangeParam(ARGS_NUM_6, args, arg) != HLC_OK) {
        FREE_PTR(arg);
        return;
    }
    if (arg->fd < 0 || arg->fd >= FD_SETSIZE) {
        printf("Invalid commFd=%d, out of range [0, %d).\n", arg->fd, FD_SETSIZE);
        FREE_PTR(arg);
        return;
    }
    pthread_t tid;
    (void)pthread_mutex_lock(&g_commMutexs[arg->fd]);
    rc = pthread_create(&tid, NULL, ExecuteDoRecv, arg);
    if (rc != 0) {
        printf("Failed to create recv thread. rc=%d, err=%s.\n", rc, HLC_STRERROR(rc));
        (void)pthread_mutex_unlock(&g_commMutexs[arg->fd]);
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(tid);
}

static void *DoTcpEpoll(void *arg)
{
    struct epoll_event events[FD_SETSIZE];
    while (1) {
        int rdCnt = epoll_wait(g_epfd, events, FD_SETSIZE, g_muxerTimeout);
        if (rdCnt < 0) {
            printf("epoll_wait failed, errno=%d.\n", errno);
            break;
        }
        int rc = HLC_OK;
        for (int i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            if (fd < 0 || fd >= FD_SETSIZE) {
                printf("Event fd=%d out of range [0, %d), skip.\n", fd, FD_SETSIZE);
                continue;
            }
            if (IsListenFd(fd)) {
                rc = EpollListenFdProcess(fd);
            } else {
                if (pthread_mutex_trylock(&g_commMutexs[fd]) != 0) {
                    continue;
                }
                (void)pthread_mutex_unlock(&g_commMutexs[fd]);
                printf("[Server] ready to recv, commFd=%d. Please enter the recv command.\n", fd);
                atomic_store(&g_readlineType, MUXER_READ);   // 改变状态，交由主线程处理
                while (atomic_load(&g_readlineType) != MAIN_READ) {  // 等待处理完成
                    sleep(1);
                }
            }
            if (rc == HLC_ERR) {
                printf("Commend failed.\n");
                break;
            }
        }
    }
    printf("epoll wait quit.");
    return NULL;
}

static void *DoTcpEpollPwait(void *arg)
{
    struct epoll_event events[FD_SETSIZE];

    sigset_t mask;
    (void)sigemptyset(&mask);
    (void)sigaddset(&mask, SIGUSR1); // 在等待期间临时阻塞 SIGUSR1

    while (1) {
        int rdCnt = epoll_pwait(g_epfd, events, FD_SETSIZE, g_muxerTimeout, &mask);
        if (rdCnt < 0) {
            printf("epoll_pwait failed, errno=%d.\n", errno);
            break;
        }
        int rc = HLC_OK;
        for (int i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            if (fd < 0 || fd >= FD_SETSIZE) {
                printf("Event fd=%d out of range [0, %d), skip.\n", fd, FD_SETSIZE);
                continue;
            }
            if (IsListenFd(fd)) {
                rc = EpollListenFdProcess(fd);
            } else {
                if (pthread_mutex_trylock(&g_commMutexs[fd]) != 0) {
                    continue;
                }
                (void)pthread_mutex_unlock(&g_commMutexs[fd]);
                printf("[Server] ready to recv, commFd=%d. Please enter the recv command.\n", fd);
                atomic_store(&g_readlineType, MUXER_READ);   // 改变状态，交由主线程处理
                while (atomic_load(&g_readlineType) != MAIN_READ) {  // 等待处理完成
                    sleep(1);
                }
            }
            if (rc == HLC_ERR) {
                printf("Commend failed.\n");
                break;
            }
        }
    }
    printf("epoll pwait quit.");
    return NULL;
}

static int SelectListenFdProcess(int listenFd)
{
    printf("[Server] start accept. listenFd=%d\n", listenFd);
    struct sockaddr_in remoteAddr;
    socklen_t addrLen = sizeof(remoteAddr);
    int cfd = accept(listenFd, (struct sockaddr*)&remoteAddr, &addrLen);
    if (cfd < 0) {
        printf("[Server] accept failed, errno=%d.\n", errno);
        return HLC_ERR;
    }
    if (cfd < 0 || cfd >= FD_SETSIZE) {
        printf("[Server] commFd=%d out of range [0, %d), close it.\n", cfd, FD_SETSIZE);
        (void)close(cfd);
        return HLC_ERR;
    }
    printf("[Server] commFd=%d, accept success.\n", cfd);
    PrintShm(cfd);
    (void)InitFdStats(cfd);
    (void)pthread_mutex_lock(&g_selectMutex);
    g_commFds[cfd] = 1;
    (void)pthread_mutex_unlock(&g_selectMutex);
    return HLC_OK;
}

static int FillRdSet(fd_set *rdset)
{
    int maxFd = -1;
    FD_ZERO(rdset);
    for (int fd = 0; fd < FD_SETSIZE; fd++) {
        if (g_lstFds[fd] == 0) {
            continue;
        }
        FD_SET(fd, rdset);
        if (fd > maxFd) {
            maxFd = fd;
        }
    }

    for (int fd = 0; fd < FD_SETSIZE; fd++) {
        if (g_commFds[fd] == 0) {
            continue;
        }
        FD_SET(fd, rdset);
        if (fd > maxFd) {
            maxFd = fd;
        }
    }

    return maxFd;
}

static int ProcessReadyFd(int fd)
{
    if (IsListenFd(fd)) {
        return SelectListenFdProcess(fd);
    } else {
        if (pthread_mutex_trylock(&g_commMutexs[fd]) != 0) {
            return HLC_OK;
        }
        (void)pthread_mutex_unlock(&g_commMutexs[fd]);
        printf("[Server] ready to recv, commFd=%d. Please enter the recv command.\n", fd);
        atomic_store(&g_readlineType, MUXER_READ);   // 改变状态，交由主线程处理
        while (atomic_load(&g_readlineType) != MAIN_READ) {  // 等待处理完成
            sleep(1);
        }
        return HLC_OK;
    }
}

static void WakeSelectThread(void)
{
    if (g_selectWakeFd < 0) {
        return;
    }
    uint64_t one = 1;
    ssize_t ret = write(g_selectWakeFd, &one, sizeof(one));
    (void)ret;
}

static int IsFdRegistered(int fd)
{
    return (g_lstFds[fd] != 0 || g_commFds[fd] != 0);
}

/* 只在构建fd集合时持锁，select期间不持锁，避免阻塞期间长期占用锁；返回-1表示无已注册fd */
static int SelectBuildFdSet(fd_set *rdset)
{
    (void)pthread_mutex_lock(&g_selectMutex);
    int maxFd = FillRdSet(rdset);
    (void)pthread_mutex_unlock(&g_selectMutex);
    if (maxFd < 0) {
        return -1;
    }
    if (g_selectWakeFd >= 0) {
        FD_SET(g_selectWakeFd, rdset);
        if (g_selectWakeFd > maxFd) {
            maxFd = g_selectWakeFd;
        }
    }
    return maxFd;
}

/* fd集合变化时会被eventfd唤醒，排空计数后丢弃本轮结果重新构建 */
static int SelectDrainWakeup(fd_set *rdset)
{
    if (g_selectWakeFd < 0 || !FD_ISSET(g_selectWakeFd, rdset)) {
        return 0;
    }
    uint64_t wakeCnt = 0;
    ssize_t ret = read(g_selectWakeFd, &wakeCnt, sizeof(wakeCnt));
    (void)ret;
    return 1;
}

/* 处理本轮就绪fd；返回1表示需要退出select线程 */
static int SelectProcessReadyFds(fd_set *rdset, int maxFd)
{
    for (int fd = 0; fd < maxFd + 1; fd++) {
        if (!FD_ISSET(fd, rdset)) {
            continue;
        }
        // fd可能在select返回后被close，处理前确认仍处于注册态
        (void)pthread_mutex_lock(&g_selectMutex);
        int registered = IsFdRegistered(fd);
        (void)pthread_mutex_unlock(&g_selectMutex);
        if (!registered) {
            continue;
        }
        if (ProcessReadyFd(fd) == HLC_ERR) {
            printf("Command failed.\n");
            return 1;
        }
    }
    return 0;
}

static void *DoTcpSelect(void *arg)
{
    fd_set rdset;
    while (1) {
        int maxFd = SelectBuildFdSet(&rdset);
        if (maxFd < 0) {
            (void)usleep(1000); // 无已注册fd时短暂休眠，避免CPU空转
            continue;
        }

        // 调用select。阻塞模式传入NULL即可，fd集合变化时会通过g_selectWakeFd唤醒
        int activity = select(maxFd + 1, &rdset, NULL, NULL,
                              (g_selectTimeout.tv_sec < 0 ? NULL : &g_selectTimeout));
        if (activity < 0) {
            if (errno == EINTR) {
                continue;
            }
            printf("select failed, errno=%d.\n", errno);
            break;
        }

        if (SelectDrainWakeup(&rdset)) {
            continue;
        }
        if (SelectProcessReadyFds(&rdset, maxFd)) {
            break;
        }
    }

    printf("Tcp select quit.");
    return NULL;
}

int CheckSelectParams(int argc, char *argv[])
{
    int triggerIdx = 2;
    int timeoutIdx = 3;
    if (argc != ARGS_NUM_4) {
        printf("Invalid arg num, the amount of parameters must be 3 in select mode.\n");
        return HLC_ERR;
    }
    if (strcmp(argv[triggerIdx], "lt") != 0) {
        printf("The trigger method for select mode must be \"lt\".\n");
        return HLC_ERR;
    }
    g_muxerTrgMode = MUXER_TGR_LT;

    char *endptr;
    long value = strtol(argv[timeoutIdx], &endptr, 10);
    if (endptr == argv[timeoutIdx] || *endptr != '\0' || value < -1 || value > INT32_MAX) {
        printf("Invalid timeout value, must be greater than or equal to -1.\n");
        return HLC_ERR;
    }

    // 设置超时，传入timeou单位为ms，转换为timeval，传入-1表示阻塞模式
    if (value >= 0) {
        g_selectTimeout.tv_sec = value / MSEC_TO_SEC;
        g_selectTimeout.tv_usec = (value % MSEC_TO_SEC) * MSEC_TO_SEC;
    } else {
        g_selectTimeout.tv_sec = -1;
    }

    g_muxerTimeout = (int)value;
    g_muxerMode = MUXER_SELECT;
    return HLC_OK;
}

int CheckEpollParams(int argc, char *argv[])
{
    int triggerIdx = 2;
    int timeoutIdx = 3;
    if (argc != ARGS_NUM_4) {
        printf("Invalid arg num, the amount of parameters must be 3 in epoll mode.\n");
        return HLC_ERR;
    }
    if (strcmp(argv[triggerIdx], "lt") == 0) {
        g_muxerTrgMode = MUXER_TGR_LT;
    } else if (strcmp(argv[triggerIdx], "et") == 0) {
        g_muxerTrgMode = MUXER_TGR_ET;
    } else {
        printf("The trigger method for epoll mode must be \"lt\" or \"et\".\n");
        return HLC_ERR;
    }
    char *endptr;
    long value = strtol(argv[timeoutIdx], &endptr, 10);
    if (endptr == argv[timeoutIdx] || *endptr != '\0' || value < -1 || value > INT32_MAX) {
        printf("Invalid timeout value, must be greater than or equal to -1.\n");
        return HLC_ERR;
    }
    g_muxerTimeout = (int)value;
    g_muxerMode = MUXER_EPOLL;
    return HLC_OK;
}

int CheckEpoll1Params(int argc, char *argv[])
{
    int triggerIdx = 2;
    int timeoutIdx = 3;
    if (argc != ARGS_NUM_4) {
        printf("Invalid arg num, the amount of parameters must be 3 in epoll mode.\n");
        return HLC_ERR;
    }
    if (strcmp(argv[triggerIdx], "lt") == 0) {
        g_muxerTrgMode = MUXER_TGR_LT;
    } else if (strcmp(argv[triggerIdx], "et") == 0) {
        g_muxerTrgMode = MUXER_TGR_ET;
    } else {
        printf("The trigger method for epoll mode must be \"lt\" or \"et\".\n");
        return HLC_ERR;
    }
    char *endptr;
    long value = strtol(argv[timeoutIdx], &endptr, 10);
    if (endptr == argv[timeoutIdx] || *endptr != '\0' || value < -1 || value > INT32_MAX) {
        printf("Invalid timeout value, must be greater than or equal to -1.\n");
        return HLC_ERR;
    }
    g_muxerTimeout = (int)value;
    g_muxerMode = MUXER_EPOLL1;
    return HLC_OK;
}

int CheckEpollPwaitParams(int argc, char *argv[])
{
    int triggerIdx = 2;
    int timeoutIdx = 3;
    if (argc != ARGS_NUM_4) {
        printf("Invalid arg num, the amount of parameters must be 3 in epoll mode.\n");
        return HLC_ERR;
    }
    if (strcmp(argv[triggerIdx], "lt") == 0) {
        g_muxerTrgMode = MUXER_TGR_LT;
    } else if (strcmp(argv[triggerIdx], "et") == 0) {
        g_muxerTrgMode = MUXER_TGR_ET;
    } else {
        printf("The trigger method for epoll mode must be \"lt\" or \"et\".\n");
        return HLC_ERR;
    }
    char *endptr;
    long value = strtol(argv[timeoutIdx], &endptr, 10);
    if (endptr == argv[timeoutIdx] || *endptr != '\0' || value < -1 || value > INT32_MAX) {
        printf("Invalid timeout value, must be greater than or equal to -1.\n");
        return HLC_ERR;
    }
    g_muxerTimeout = (int)value;
    g_muxerMode = MUXER_EPOLL_PWAIT;
    return HLC_OK;
}

static void StartTcpSelectThread(void)
{
    g_selectWakeFd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (g_selectWakeFd < 0 || g_selectWakeFd >= FD_SETSIZE) {
        printf("Failed to create select wake eventfd, errno=%d, fd=%d.\n", errno, g_selectWakeFd);
        if (g_selectWakeFd >= 0) {
            (void)close(g_selectWakeFd);
        }
        g_selectWakeFd = -1;
        return;
    }
    pthread_t selectTid;
    int rc = pthread_create(&selectTid, NULL, DoTcpSelect, NULL);
    if (rc != 0) {
        printf("Failed to create tcp select thread. rc=%d, err=%s.\n", rc, HLC_STRERROR(rc));
        (void)close(g_selectWakeFd);
        g_selectWakeFd = -1;
        return;
    }
    (void)pthread_detach(selectTid);
}

void ExecuteSetMode(int argc, char *argv[])
{
    if (argc < ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }
    if (g_muxerMode != MUXER_NONE) {
        printf("Not support switching muxer mode.\n");
        return;
    }
    if (strcmp(argv[1], "none") == 0) {
        printf("SetMode success. Muxer mode=%s.\n", argv[1]);
        return;
    } else if (strcmp(argv[1], "select") == 0) {
        if (CheckSelectParams(argc, argv) != HLC_OK) {
            return;
        }
    } else if (strcmp(argv[1], "epoll") == 0) {
        if (CheckEpollParams(argc, argv) != HLC_OK) {
            return;
        }
    } else if (strcmp(argv[1], "epoll1") == 0) {
        if (CheckEpoll1Params(argc, argv) != HLC_OK) {
            return;
        }
    } else if (strcmp(argv[1], "epoll_pwait") == 0) {
        if (CheckEpollPwaitParams(argc, argv) != HLC_OK) {
            return;
        }
    } else {
        printf("The input muxer type is error, must be in [none/select/epoll/epoll1/epoll_pwait].\n");
        return;
    }
    pthread_t epollTid;
    int ret;
    switch (g_muxerMode) {
        case MUXER_SELECT:
            StartTcpSelectThread();
            break;
        case MUXER_EPOLL:
            g_epfd = epoll_create(1);
            if (g_epfd < 0) {
                printf("Create epoll failed, errno=%d.\n", errno);
                return;
            }
            ret = pthread_create(&epollTid, NULL, DoTcpEpoll, NULL);
            if (ret != 0) {
                printf("Create tcp epoll thread failed.\n");
                (void)close(g_epfd);
                g_epfd = -1;
                return;
            }
            (void)pthread_detach(epollTid);
            break;
        case MUXER_EPOLL1:
            g_epfd = epoll_create1(EPOLL_CLOEXEC);
            if (g_epfd < 0) {
                printf("Create epoll1 failed, errno=%d.\n", errno);
                return;
            }
            ret = pthread_create(&epollTid, NULL, DoTcpEpoll, NULL);
            if (ret != 0) {
                printf("Create epoll1 thread failed. ret=%d, err=%s.\n", ret, HLC_STRERROR(ret));
                (void)close(g_epfd);
                g_epfd = -1;
                return;
            }
            (void)pthread_detach(epollTid);
            break;
        case MUXER_EPOLL_PWAIT:
            g_epfd = epoll_create(1);
            if (g_epfd < 0) {
                printf("Create epoll pwait failed, errno=%d.\n", errno);
                return;
            }
            ret = pthread_create(&epollTid, NULL, DoTcpEpollPwait, NULL);
            if (ret != 0) {
                printf("Create epoll pwait thread failed. ret=%d, err=%s.\n", ret, HLC_STRERROR(ret));
                (void)close(g_epfd);
                g_epfd = -1;
                return;
            }
            (void)pthread_detach(epollTid);
            break;
        default:
            printf("Error muxer mode, value=%d\n", g_muxerMode);
            break;
    }
    char *trigger = argv[2];    // 2: io多路复用触发方式
    if (g_muxerMode == MUXER_EPOLL) {
        printf("SetMode success. Muxer mode=%s, epfd=%d, trigger=%s, timeout: %d.\n",
            argv[1], g_epfd, trigger, g_muxerTimeout);
    } else {
        printf("SetMode success. Muxer mode=%s, trigger=%s, timeout: %d.\n", argv[1], trigger, g_muxerTimeout);
    }
}

static void *DoTcpAccept(void *argc)
{
    int *serverFdPtr = (int *)argc;
    int serverFd = *serverFdPtr;
    struct sockaddr_in clientAddr;
    socklen_t addrLen = sizeof(clientAddr);
    errno_t lastErrno = errno;
    errno = 0;
    int fd = accept(serverFd, (struct sockaddr*)&clientAddr, &addrLen);
    while (fd < 0 && errno == EAGAIN) {
        fd = accept(serverFd, (struct sockaddr*)&clientAddr, &addrLen);
    }
    if (fd < 0) {
        printf("Accept serverFd=%d fail, ret=%d, errno=%d.\n", serverFd, fd, errno);
        FREE_PTR(serverFdPtr);
        return NULL;
    }
    (void)InitFdStats(fd); // 确保创建好
    {
        LOCK_GUARD(g_acceptMutex);
        for (int i = 0; i < MEMSTORE_MULTICAST_NUM; ++i) {
            if (g_acceptFds[i] == 0) {
                g_acceptFds[i] = fd;
                break;
            }
        }
        printf("Accept serverFd=%d success, acceptFd=%d, client addr=\"%s\" port=%u.\n",
            serverFd, fd, inet_ntoa(clientAddr.sin_addr), ntohs(clientAddr.sin_port));
    }
    errno = lastErrno;
    PrintShm(fd);
    free(argc);
    argc = NULL;
    return NULL;
}

static RETURN_CODE StartAcceptConcurrent(int serverfd, int threadNum)
{
    printf("StartAcceptConcurrent, serverfd=%d, threadNum=%d.\n", serverfd, threadNum);
    if (threadNum <= 0 || threadNum > MAX_ACCEPT_CONCURRENT_THREAD_NUM) {
        return HLC_ERR;
    }
    for (int i = 0; i < threadNum; i++) {
        pthread_t acceptTid;
        int *fd = (int *)malloc(sizeof(int));
        if (fd == NULL) {
            return HLC_ERR;
        }
        *fd = serverfd;
        if (pthread_create(&acceptTid, NULL, DoTcpAccept, fd) != 0) {
            free(fd);
            fd = NULL;
            return HLC_ERR;
        }
        (void)pthread_detach(acceptTid);
    }
    return HLC_OK;
}

void ExecuteAccept(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2 && argc != ARGS_NUM_4) {
        printf("Invalid arg num.\n");
        return;
    }

    int *serverFd = (int *)malloc(sizeof(int));
    if (serverFd == NULL) {  // 符合: 对返回值进行合法性检查
        printf("Memory allocation failed\n");
        return;  // 或者其他适当的错误处理
    }
    char *endptr = NULL;
    errno = 0;
    long fdVal = strtol(argv[1], &endptr, DECIMAL_BASE);
    if (errno == ERANGE || endptr == argv[1] || *endptr != '\0' ||
        fdVal <= 0 || fdVal > INT_MAX) {
        printf("Invalid listen fd: \"%s\", should be a positive integer.\n", argv[1]);
        FREE_PTR(serverFd);
        return;
    }
    *serverFd = (int)fdVal;
    if (argc == ARGS_NUM_4 && !(strcmp(argv[ARGS_NUM_2], "block") == 0 ||
                strcmp(argv[ARGS_NUM_2], "concurrent") == 0)) {
        free(serverFd);
        serverFd = NULL;
        printf("Invalid argument: \"%s\".\n", argv[ARGS_NUM_2]);
        return;
    } else if (argc == ARGS_NUM_4 && strcmp(argv[ARGS_NUM_2], "concurrent") == 0) {
        // 开启多个线程同时accept
        char *threadEnd = NULL;
        errno = 0;
        long threadNum = strtol(argv[ARGS_NUM_3], &threadEnd, DECIMAL_BASE);
        if (errno == ERANGE || threadEnd == argv[ARGS_NUM_3] || *threadEnd != '\0' ||
            threadNum <= 0 || threadNum > MAX_ACCEPT_CONCURRENT_THREAD_NUM) {
            printf("Invalid threadNum: \"%s\", should be positive integer no more than %d.\n",
                argv[ARGS_NUM_3], MAX_ACCEPT_CONCURRENT_THREAD_NUM);
            FREE_PTR(serverFd);
            return;
        }
        RETURN_CODE rc = StartAcceptConcurrent(*serverFd, (int)threadNum);
        if (rc != 0) {
            printf("StartAcceptConcurrent failed.\n");
        }
        FREE_PTR(serverFd);
        return;
    }

    DoTcpAccept((void *)serverFd);
    return;
}

void ExecuteClose(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = 0;
    if (StrToInt(argv[1], &fd) != HLC_OK || fd < 0 || fd >= FD_SETSIZE) {
        printf("Invalid fd=%d, out of range [0, %d).\n", fd, FD_SETSIZE);
        return;
    }
    int rc = 0;
    // 短临界区：只摘除fd，select线程不持锁，无需等待其阻塞返回
    (void)pthread_mutex_lock(&g_selectMutex);
    g_lstFds[fd] = 0;
    g_commFds[fd] = 0;
    for (int i = 0; i < MEMSTORE_MULTICAST_NUM; ++i) {
        if (g_acceptFds[i] == fd) {
            g_acceptFds[i] = 0;
        }
    }
    (void)pthread_mutex_unlock(&g_selectMutex);
    rc = close(fd);
    WakeSelectThread();    // 唤醒select线程重建fd集合，避免继续等待已关闭的fd
    if (rc < 0) {
        printf("Close fd=%d fail, ret=%d, errno=%d.\n", fd, rc, errno);
        fd = -1;
        return;
    }
    printf("Close fd=%d success.\n", fd);
    fd = -1;
}

void ExecuteShutdown(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Usage: shutdown <fd> <how>\n");
        return;
    }

    int fd = 0;
    int how = 0;
    if (StrToInt(argv[1], &fd) != HLC_OK || fd < 0 || fd >= FD_SETSIZE) {
        printf("Invalid argument: \"%s\".\n", argv[1]);
        return;
    }
    if (StrToInt(argv[ARGS_NUM_2], &how) != HLC_OK || how < 0 || how > 2) {
        printf("Invalid argument: \"%s\", valid range [0, 2].\n", argv[ARGS_NUM_2]);
        return;
    }
    int rc = 0;

    // shutdown 不改变fd集合，无需持锁；唤醒select线程使其重新检查该fd状态
    rc = shutdown(fd, how);
    WakeSelectThread();

    if (rc < 0) {
        printf("Shutdown fd=%d fail, errno=%d.\n", fd, errno);
    } else {
        printf("Shutdown fd=%d success.\n", fd);
    }
}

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
            printf("Write to fd=%d fail, writeIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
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
        printf("Write to fd=%d, write cnt=%" PRIu64 ", write bytes=%zd.\n", p->fd, p->times, sntBytes);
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
            printf("Send to fd=%d fail, sendIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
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
        printf("Send to fd=%d, send cnt=%" PRIu64 ", sent bytes=%zd.\n", p->fd, p->times, sntBytes);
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
            printf("read to fd=%d fail, readIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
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
        printf("Read to fd=%d, recv cnt=%" PRIu64 ", recv bytes=%zd.\n", p->fd, p->times, rcvBytes);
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
            printf("Recv to fd=%d fail, recvIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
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
        printf("Recv to fd=%d, recv cnt=%" PRIu64 ", recv bytes=%zd.\n", p->fd, p->times, rcvBytes);
    }
    if (p->isNeedClose) {
        char fdStr[PARAM_MAX_LENGTH];
        char *argv[] = {
            "close",      // argv[0]
            fdStr,        // argv[1] = fd 的字符串形式
            NULL          // 必须以 NULL 结尾
        };
        (void)snprintf_s(fdStr, sizeof(fdStr), sizeof(fdStr) - 1, "%d", p->fd); // 将 int 转为字符串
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
            printf("Rttc fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", fd, i, rcs, errno);
            isFail = 1;
            break;
        }
        rcc = recv(fd, rcvf, buflen, flag);
        if (UNLIKELY(rcc <= 0)) {
            printf("Rttc fd=%d recv fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", fd, i, rcc, errno);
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
            printf("Rtts fd=%d recv fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", fd, i, rcc, errno);
            isFail = 1;
            break;
        }
        rcs = send(fd, buffer, (rcc <= buflen ? rcc : buflen), flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rtts fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d\n", fd, i, rcs, errno);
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
            printf("Writev to fd=%d fail, sendIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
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
        printf("Writev to fd=%d, send cnt=%" PRIu64 ", sent bytes=%zd.\n", p->fd, p->times, sntBytes);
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
            printf("Readv to fd=%d fail, recvIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rc, errno);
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
        printf("Readv to fd=%d, recv cnt=%" PRIu64 ", recv bytes=%zd.\n", p->fd, p->times, rcvBytes);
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
    (void)pthread_setname_np(pthread_self(), "RttcVRecvMsg");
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
    (void)close(g_epfd);
    g_epfd = -1;
    return NULL;
}


/* 从 mainCore 往后循环找一个不同的在线核；只有单核时返回 -1，由调用方决定不绑核。 */
static int GetNextAllowedCore(int curCore)
{
    long cpuNum = sysconf(_SC_NPROCESSORS_ONLN);
    if (cpuNum <= 1) {
        return -1;
    }
    if (curCore < 0) {
        return 0;
    }
    return (int)((curCore + 1) % cpuNum);
}

static int RttcVCreateThread(pthread_t *recvThread)
{
    pthread_attr_t attr;
    int rc = pthread_attr_init(&attr);
    if (rc != 0) {
        printf("Rttcv attr init failed. rc=%d.\n", rc);
        return HLC_ERR;
    }
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    int mainCore = sched_getcpu();
    int targetCore = GetNextAllowedCore(mainCore);
    if (targetCore < 0 || targetCore == mainCore) {
        /* 没有不同的核可用时不显式绑核，交给调度器。 */
        printf("Rttcv no distinct cpu available, mainCore=%d, run recv thread unpinned.\n", mainCore);
    } else {
        CPU_SET(targetCore, &cpuset);
        rc = pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
        if (rc != 0) {
            printf("Rttcv set thread affinity failed, cpuCore=%d, rc=%d, reason=%s, fallback unpinned.\n",
                targetCore, rc, HLC_STRERROR(rc));
            (void)pthread_attr_destroy(&attr);
            if (pthread_attr_init(&attr) != 0) {
                printf("Rttcv attr reinit failed.\n");
                return HLC_ERR;
            }
        }
    }
    rc = pthread_create(recvThread, &attr, RttcVRecvMsg, NULL);
    if (rc != 0) {
        printf("Rttcv create thread failed. rc=%d, reason=%s.\n", rc, HLC_STRERROR(rc));
        pthread_attr_destroy(&attr);
        return HLC_ERR;
    }
    (void)pthread_attr_destroy(&attr);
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
            (void)close(g_epfd);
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
        (void)close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }
    return HLC_OK;
}

static int RttcVSendAll(const struct iovec *writevec, size_t nvec, int *fd, int idx)
{
    for (int commFdIdx = 0; commFdIdx < MEMSTORE_MULTICAST_NUM; ++commFdIdx) {
        if (g_acceptFds[commFdIdx] == 0) {
            continue;
        }
        *fd = g_acceptFds[commFdIdx];
        ssize_t writevLen = writev(*fd, writevec, nvec);
        if (writevLen < 0) {
            printf("Rttcv fd=%d send fail, idx=%d, ret=%zd, errno=%d.\n", *fd, idx, writevLen, errno);
            return HLC_ERR;
        }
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
        if (RttcVSendAll(writevec, nvec, &fd, i) != HLC_OK) {
            ATOMIC_STORE(g_rttcVBroken, true);
            break;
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
        (void)close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }

    int recvHdrLen = 28;    // hcom header为28 Byte
    *recvHdrBuf = (uint8_t*)calloc(1, recvHdrLen);
    if (*recvHdrBuf == NULL) {
        printf("Malloc recv header buffer failed.\n");
        (void)close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }
    int recvBodyLen = p->buflen;
    *recvBodyBuf = (uint8_t*)calloc(1, recvBodyLen);
    if (*recvBodyBuf == NULL) {
        printf("Malloc recv body buffer failed.\n");
        FREE_PTR(*recvHdrBuf);
        (void)close(g_epfd);
        g_epfd = -1;
        return HLC_ERR;
    }

    if (FillWritev(iov, 4) != HLC_OK) {    // mmsd ack为4 Byte
        FREE_PTR(*recvHdrBuf);
        FREE_PTR(*recvBodyBuf);
        (void)close(g_epfd);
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
                printf("Rttsv fd=%d send fail, idx=%d, ret=%zd, errno=%d\n", fd, reaminTimes, writevLen, errno);
                isFail = 1;
                break;
            }
            ++reaminTimes;
        }
    }
    FREE_PTR(recvHdrBuf);
    FREE_PTR(recvBodyBuf);
    FreeWritev(writevec, nvec);
    (void)close(g_epfd);
    g_epfd = -1;
    printf("Rttsv %s.\n", isFail ? "failed" : "success");
}

static int CheckFd(int fd)
{
    if (UNLIKELY(fd < 0 || fd >= (int)g_socketMgr.capacity || g_socketMgr.table[fd] == NULL)) {
        return -1;
    }
    return 0;
}

/* 设置rttcs的SO_RCVTIMEO: 对端无响应时recv按超时(EAGAIN)返回, 避免无限阻塞, 使recv超时也能触发主备切换 */
static void SetRttcsRecvTimeout(int fd)
{
    struct timeval tv = {
        .tv_sec = RTTCS_RCV_TIMEOUT_MS / MSEC_TO_SEC,
        .tv_usec = (RTTCS_RCV_TIMEOUT_MS % MSEC_TO_SEC) * MSEC_TO_SEC,
    };
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
        printf("Rttcs set recv timeout failed, fd=%d, errno=%d.\n", fd, errno);
    }
}

static int ActiveStandbySwitchRttc(DataExParam *p, uint8_t *sntf, uint8_t *rcvf, uint32_t pos)
{
    ssize_t rcs = 0, rcc = 0;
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
    SetRttcsRecvTimeout(standbyFd);  // 备链路同样设置SO_RCVTIMEO，避免备链路recv长时间阻塞
    uint64_t i = pos;
    for (i = pos; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rcs = send(standbyFd, sntf, p->buflen, p->flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rttcs fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rcs, errno);
            isFail = 1;
            break;
        }
        rcc = recv(standbyFd, rcvf, p->buflen, p->flag);
        if (UNLIKELY(rcc <= 0)) {
            printf("Rttcs fd=%d recv fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rcc, errno);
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
            printf("Rttcs fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rcs, errno);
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

    ssize_t rcs = 0, rcc = 0;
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
    SetRttcsRecvTimeout(p->fd);  // 设置SO_RCVTIMEO: 主链路recv超时(对端无响应)时也能触发切换
    for (i = 0; i < p->times; i++) {
        if (p->iops > 0) {
            TokenBucketGetToken(&tb);
        }
        // 打点1
        startT = LatencyStart();
        rcs = send(p->fd, sntf, p->buflen, p->flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rttcs fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rcs, errno);
            isFail = 1;
            break;
        }
        rcc = recv(p->fd, rcvf, p->buflen, p->flag);
        if (UNLIKELY(rcc <= 0)) {
            printf("Rttcs fd=%d recv fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rcc, errno);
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
            printf("Rttss fd=%d recv fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", p->fd, i, rcc, errno);
            isFail = 1;
            break;
        }
        if (UNLIKELY(rcvf[0] == 0xFE)) {
            printf("Rttss fd=%d recv end, idx=%" PRIu64 "\n", p->fd, i);
            isFail = 0;
            break;
        }
        rcs = send(p->fd, rcvf, (rcc <= p->buflen ? rcc : p->buflen), p->flag);
        if (UNLIKELY(rcs < 0)) {
            printf("Rttss fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d\n", p->fd, i, rcs, errno);
            isFail = 1;
            break;
        }
    }

    FREE_PTR(rcvf);
    printf("Rttss %s.\n", isFail ? "failed" : "success");
}

void *ExecuteDataExchange(void *args)
{
    DataExParam *p = (DataExParam*)args;
    if (p == NULL) {
        printf("malloc arg fail.\n");
        return NULL;
    }
    switch (p->operation) {
        case SEND:
            DoSend(p);
            break;
        case RECV:
            DoRecv(p);
            break;
        case RTTC:
            DoRttc(p);
            break;
        case RTTS:
            DoRtts(p);
            break;
        case WRITEV:
            DoWritev(p);
            break;
        case READV:
            DoReadv(p);
            break;
        case RTTCV:
            DoRttcV(p);
            break;
        case RTTSV:
            DoRttsV(p);
            break;
        case RTTCS:
            DoRttcS(p);
            break;
        case RTTSS:
            DoRttsS(p);
            break;
        case WRITE:
            DoWrite(p);
            break;
        case READ:
            DoRead(p);
            break;
        default:
            printf("Unsupported operation.\n");
            break;
    }

    if (p != NULL) {
        free(p);
    }
    return NULL;
}

void ExecuteSend(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = SEND;

    pthread_t tid;
    int ret = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (ret != 0) {
        printf("Create send thread failed.\n");
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(tid);
}

void ExecuteWrite(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = WRITE;
    pthread_t tid;
    int rc = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (rc != 0) {
        printf("Failed to create write thread. rc=%d, err=%s.\n", rc, HLC_STRERROR(rc));
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(tid);
}

void ExecuteRecv(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RECV;
    pthread_t tid;
    int ret = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (ret != 0) {
        printf("Create recv thread failed.\n");
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(tid);
}

void ExecuteRead(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = READ;
    pthread_t tid;
    int rc = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (rc != 0) {
        printf("Failed to create read thread. rc=%d, err=%s.\n", rc, HLC_STRERROR(rc));
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(tid);
}

void ExecuteRttc(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTC;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteRtts(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTS;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteWritev(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = WRITEV;

    pthread_t tid;
    int ret = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (ret != 0) {
        printf("Create writev thread failed.\n");
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(tid);
}

void ExecuteReadv(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = READV;
    pthread_t tid;
    int ret = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (ret != 0) {
        printf("Create readv thread failed.\n");
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(tid);
}

void ExecuteRttcV(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTCV;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteRttsV(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTSV;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteTimeout(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Invalid arg num.\n");
        return;
    }
    int ret = 0;
    int timeout = 0;
    int timeoutType = 0;
    if (StrToInt(argv[1], &timeoutType) != HLC_OK || timeoutType < 0 ||
        StrToInt(argv[ARGS_NUM_2], &timeout) != HLC_OK || timeout < 0) {
        printf("Invalid input\n");
        return;
    }
    ret = UbrSetTimeout(timeoutType, timeout);
    if (ret != HLC_OK) {
        printf("Set timeout failed.\n");
        return;
    }
    printf("Set timeout success, timeout=%d.\n", timeout);
}

void ExecuteSetStandby(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Invalid arg num.\n");
        return;
    }
    int activeFd = 0;
    int standbyFd = 0;
    if (StrToInt(argv[1], &activeFd) != HLC_OK || StrToInt(argv[ARGS_NUM_2], &standbyFd) != HLC_OK ||
        activeFd < 0 || activeFd >= FD_SETSIZE || standbyFd < 0 || standbyFd >= FD_SETSIZE) {
        printf("Invalid fd.\n");
        return;
    }
    if (CheckFd(activeFd) == -1) {
        printf("Active fd is invalid.\n");
        return;
    }

    if (CheckFd(standbyFd) == -1) {
        printf("Standby fd is invalid.\n");
        return;
    }
    g_activeStandbyFds[activeFd] = standbyFd;
    printf("Set standby success, activeFd=%d, standbyFd=%d.\n", activeFd, standbyFd);
}

void ExecuteRttcStandby(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTCS;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteRttsStandby(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTSS;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteSetWarmup(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    if (strcmp(argv[1], "on") == 0) {
        g_doWarmupMode = DO_WARMUP_ON;
    } else if (strcmp(argv[1], "off") == 0) {
        g_doWarmupMode = DO_WARMUP_OFF;
    } else {
        printf("Invalid status, \"on\" or \"off\" are needed.\n");
        return;
    }

    printf("Warm up switch is \"%s\".\n", argv[1]);
}
