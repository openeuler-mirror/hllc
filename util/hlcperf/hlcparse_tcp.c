/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/
#include <stdio.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include <errno.h>
#include <stdint.h>
#include <pthread.h>
#include <stdatomic.h>
#include <signal.h>
#include <fcntl.h>
#include <readline/readline.h>
#include <sys/uio.h>
#include "latency_mgr.h"
#include "common.h"
#include "hlcparse.h"
#include "securec.h"
#include "ubr_trx.h"
#include "statistics.h"
#include "tcp_socket_def.h"
#include "socket_mgr.h"
#include "hlcparse_tcp.h"

#define PARAM_MAX_LENGTH 32

DataCheckSwitch g_dataCheckSwitch = DATA_CHECK_OFF;
SOCK_MODE g_sockMode = SOCK_MODE_BLOCK;
MUXER_MODE g_muxerMode = MUXER_NONE;
int g_muxerTimeout = 0;
MUXER_TGR_MODE g_muxerTrgMode = MUXER_TGR_LT;
int g_epfd = -1;
uint8_t g_lstFds[FD_SETSIZE] = {0};
uint8_t g_commFds[FD_SETSIZE] = {0};
uint8_t g_acceptFds[MEMSTORE_MULTICAST_NUM] = {0};
uint8_t g_activeStandbyFds[FD_SETSIZE] = {0};
pthread_mutex_t g_commMutexs[FD_SETSIZE] = {[0 ... FD_SETSIZE - 1] = PTHREAD_MUTEX_INITIALIZER};
struct timeval g_selectTimeout = {0};
pthread_mutex_t g_selectMutex = PTHREAD_MUTEX_INITIALIZER;  // 用于防止select和close fd并发执行
pthread_mutex_t g_acceptMutex = PTHREAD_MUTEX_INITIALIZER;  // 用于防止多线程accept并发执行
WarmupMode g_doWarmupMode = DO_WARMUP_ON;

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

int CheckDataExchangeParam(int argc, char *argv[], DataExParam *out)
{
    if (argc != ARGS_NUM_5 && argc != ARGS_NUM_6) {
        printf("Invalid arg num.\n");
        return HLC_ERR; // 参数错误
    }

    if (StrToInt(argv[1], &out->fd) != HLC_OK) { // 参数1表示fd
        printf("Invalid fd.\n");
        return HLC_ERR;
    }
    if (StrToInt(argv[2], &out->buflen) != HLC_OK) { // 参数2表示buffer的大小
        printf("Invalid buflen.\n");
        return HLC_ERR;
    }
    if (StrToInt(argv[3], &out->iops) != HLC_OK) { // 参数3表示iops
        printf("Invalid iops.\n");
        return HLC_ERR;
    }
    char *endptr;
    errno = 0;
    unsigned long long val = strtoull(argv[4], &endptr, DECIMAL_BASE);  // 参数4表示times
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
        close(fd);
        fd = -1;
        return rc;
    }
    rc = bind(fd, (struct sockaddr*)addr, sizeof(struct sockaddr_in));
    if (rc < 0) {
        printf("Bind client addr failed, errno=%d.\n", errno);
        close(fd);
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
    if ((CheckIpport(argv[1], clientIp, clientPort, 0) != HLC_OK) ||
        (CheckIpport(argv[2], serverIp, serverPort, 0) != HLC_OK)) {  // 索引为2的参数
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

    InitFdStats(fd); // 确保创建好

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
        close(fd);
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

void ExecuteListen(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    char serverIp[MAX_IP_LENGTH] = {0};
    uint16_t serverPort = 0;
    if (CheckIpport(argv[1], serverIp, &serverPort, 0) != HLC_OK) {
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
    inet_pton(AF_INET, serverIp, &serverAddr.sin_addr);

    int fd = CreateTcpSocketAndBind(&serverAddr);
    if (fd < 0) { // 不加回显，内部已经添加
        return;
    }

    int rc = listen(fd, 0);
    if (rc < 0) {
        printf("Server listen failed, errno=%d.\n", errno);
        close(fd);
        fd = -1;
        return;
    }
    printf("Listen fd: %d.\n", fd);
    PrintListenShm(fd);

    if (g_muxerMode == MUXER_EPOLL) {   // 在此之前去创建listenFd，并完成系统调用中的bind、listen操作，确保listenFd为可用的fd
        struct epoll_event ev;
        ev.events = EPOLLIN;
        ev.data.fd = fd;
        if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, fd, &ev) == -1) {
            printf("Add fd to epoll failed, epfd=%d, fd=%d, errno=%d\n", g_epfd, fd, errno);
            close(fd);
            return;
        }
        g_lstFds[fd] = 1;
    }

    if (g_muxerMode == MUXER_SELECT) { // 在此之前去创建listenFd，并完成系统调用中的bind、listen操作，确保listenFd为可用的fd
        g_lstFds[fd] = 1;
    }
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
    InitFdStats(cfd);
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
        close(cfd);
        return HLC_ERR;
    }
    return HLC_OK;
}

void DoRecv(DataExParam *p);
static void *ExecuteDoRecv(void *arg)
{
    DataExParam *param = (DataExParam *)arg;
    DoRecv(param);
    sleep(1);   // 等待1s，确保所有数据状态已刷新
    pthread_mutex_unlock(&g_commMutexs[param->fd]);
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
    pthread_t tid;
    pthread_mutex_lock(&g_commMutexs[arg->fd]);
    pthread_create(&tid, NULL, ExecuteDoRecv, arg);
    pthread_detach(tid);
}

static int EpollReadyFdProcess(int fd)
{
    if (IsListenFd(fd)) {
        return EpollListenFdProcess(fd);
    }
    if (pthread_mutex_trylock(&g_commMutexs[fd]) != 0) {
        return HLC_OK;
    }
    pthread_mutex_unlock(&g_commMutexs[fd]);
    printf("[Server] ready to recv, commFd=%d. Please enter the recv command.\n", fd);
    atomic_store(&g_readlineType, MUXER_READ);   // 改变状态，交由主线程处理
    while (atomic_load(&g_readlineType) != MAIN_READ) {  // 等待处理完成
        sleep(1);
    }
    return HLC_OK;
}

static void *DoTcpEpollWait(void *arg)
{
    struct epoll_event events[FD_SETSIZE];
    int usePwait = (g_muxerMode == MUXER_EPOLL_PWAIT);

    sigset_t mask;
    if (usePwait) {
        sigemptyset(&mask);
        sigaddset(&mask, SIGUSR1); // 在等待期间临时阻塞 SIGUSR1
    }

    while (1) {
        int rdCnt;
        if (usePwait) {
            rdCnt = epoll_pwait(g_epfd, events, FD_SETSIZE, g_muxerTimeout, &mask);
        } else {
            rdCnt = epoll_wait(g_epfd, events, FD_SETSIZE, g_muxerTimeout);
        }
        if (rdCnt < 0) {
            if (usePwait) {
                printf("epoll_pwait failed, errno=%d.\n", errno);
            } else {
                printf("epoll_wait failed, errno=%d.\n", errno);
            }
            break;
        }
        int rc = HLC_OK;
        for (int i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            rc = EpollReadyFdProcess(fd);
            if (rc == HLC_ERR) {
                printf("Commend failed.\n");
                break;
            }
        }
    }
    if (usePwait) {
        printf("epoll pwait quit.");
    } else {
        printf("epoll wait quit.");
    }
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
    printf("[Server] commFd=%d, accept success.\n", cfd);
    PrintShm(cfd);
    InitFdStats(cfd);
    g_commFds[cfd] = 1;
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
        pthread_mutex_unlock(&g_commMutexs[fd]);
        printf("[Server] ready to recv, commFd=%d. Please enter the recv command.\n", fd);
        atomic_store(&g_readlineType, MUXER_READ);   // 改变状态，交由主线程处理
        while (atomic_load(&g_readlineType) != MAIN_READ) {  // 等待处理完成
            sleep(1);
        }
        return HLC_OK;
    }
}

static void *DoTcpSelect(void *arg)
{
    fd_set rdset;
    int maxFd = -1;
    while (1) {
        {
            LOCK_GUARD(g_selectMutex);
            maxFd = FillRdSet(&rdset);
            if (maxFd < 0) {
                continue;
            }

            // 调用select
            int activity = select(maxFd + 1, &rdset, NULL, NULL,
                                  (g_selectTimeout.tv_sec < 0 ? NULL : &g_selectTimeout));
            if (activity < 0) {
                printf("select failed, errno=%d.\n", errno);
                break;
            }
        }

        int breakFlag = 0;
        for (int fd = 0; fd < maxFd + 1; fd++) {
            if (!FD_ISSET(fd, &rdset)) {
                continue;
            }
            int rc = ProcessReadyFd(fd);
            if (rc == HLC_ERR) {
                printf("Command failed.\n");
                breakFlag = 1;
                break;
            }
        }

        if (breakFlag) {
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
    pthread_t selectTid;
    pthread_create(&selectTid, NULL, DoTcpSelect, NULL);
    pthread_detach(selectTid);
}

static void ExecuteSwitchMode()
{
    pthread_t epollTid;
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
            int ret = pthread_create(&epollTid, NULL, DoTcpEpollWait, NULL);
            if (ret != 0) {
                printf("Create tcp epoll thread failed.\n");
                close(g_epfd);
                g_epfd = -1;
                return;
            }
            pthread_detach(epollTid);
            break;
        case MUXER_EPOLL1:
            g_epfd = epoll_create1(EPOLL_CLOEXEC);
            if (g_epfd < 0) {
                printf("Create epoll1 failed, errno=%d.\n", errno);
                return;
            }
            pthread_create(&epollTid, NULL, DoTcpEpollWait, NULL);
            pthread_detach(epollTid);
            break;
        case MUXER_EPOLL_PWAIT:
            g_epfd = epoll_create(1);
            if (g_epfd < 0) {
                printf("Create epoll pwait failed, errno=%d.\n", errno);
                return;
            }
            pthread_create(&epollTid, NULL, DoTcpEpollWait, NULL);
            pthread_detach(epollTid);
            break;
        default:
            printf("Error muxer mode, value=%d\n", g_muxerMode);
            break;
    }
}

static int SetModeDispatch(int argc, char *argv[])
{
    if (strcmp(argv[1], "select") == 0) {
        return CheckSelectParams(argc, argv);
    }
    if (strcmp(argv[1], "epoll") == 0) {
        return CheckEpollParams(argc, argv);
    }
    if (strcmp(argv[1], "epoll1") == 0) {
        return CheckEpoll1Params(argc, argv);
    }
    if (strcmp(argv[1], "epoll_pwait") == 0) {
        return CheckEpollPwaitParams(argc, argv);
    }
    printf("The input muxer type is error, must be in [none/select/epoll/epoll1/epoll_pwait].\n");
    return HLC_ERR;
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
    }
    if (SetModeDispatch(argc, argv) != HLC_OK) {
        return;
    }
    ExecuteSwitchMode();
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
    InitFdStats(fd); // 确保创建好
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
    if (threadNum <= 0) {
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
        pthread_detach(acceptTid);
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
    int serverFdTmp;
    if (StrToInt(argv[1], &serverFdTmp) != HLC_OK) { // 第一个参数为fd
        printf("Invalid fd.\n");
        free(serverFd);
        serverFd = NULL;
        return;
    }
    *serverFd = serverFdTmp;
    if (argc == ARGS_NUM_4 && !(strcmp(argv[ARGS_NUM_2], "block") == 0 ||
                strcmp(argv[ARGS_NUM_2], "concurrent") == 0)) {
        free(serverFd);
        serverFd = NULL;
        printf("Invalid argument: \"%s\".\n", argv[ARGS_NUM_2]);
        return;
    } else if (argc == ARGS_NUM_4 && strcmp(argv[ARGS_NUM_2], "concurrent") == 0) {
        // 开启多个线程同时accept
        int threadNum;
        if (StrToInt(argv[ARGS_NUM_3], &threadNum) != HLC_OK) {
            printf("Invalid threadNum.\n");
            FREE_PTR(serverFd);
            return;
        }
        RETURN_CODE rc = StartAcceptConcurrent(*serverFd, threadNum);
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
    int fd;
    if (StrToInt(argv[1], &fd) != HLC_OK) { // 第一个参数为fd
        printf("Invalid fd.\n");
        return;
    }
    g_lstFds[fd] = 0;
    g_commFds[fd] = 0;
    for (int i = 0; i < MEMSTORE_MULTICAST_NUM; ++i) {
        if (g_acceptFds[i] == fd) {
            g_acceptFds[i] = 0;
        }
    }
    int rc = 0;
    if (g_muxerTimeout == -1) {
        struct timespec lockTimeout;
        clock_gettime(CLOCK_MONOTONIC, &lockTimeout);
        lockTimeout.tv_sec = 1;   // 等待1秒
        lockTimeout.tv_nsec = 0;
        int ret = pthread_mutex_timedlock(&g_selectMutex, &lockTimeout);
        rc = close(fd);
        if (ret == 0) {
            pthread_mutex_unlock(&g_selectMutex);
        }
    } else {
        LOCK_GUARD(g_selectMutex);
        rc = close(fd);
    }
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

    int fd;
    if (StrToInt(argv[1], &fd) != HLC_OK) {
        printf("Invalid fd.\n");
        return;
    }
    int how;
    if (StrToInt(argv[2], &how) != HLC_OK) {
        printf("Invalid how.\n");
        return;
    }
    int rc = 0;

    if (g_muxerTimeout == -1) {
        struct timespec timeout = { .tv_sec = 1, .tv_nsec = 0 };
        int ret = pthread_mutex_timedlock(&g_selectMutex, &timeout);
        rc = shutdown(fd, how);
        if (ret == 0) {
            pthread_mutex_unlock(&g_selectMutex);
        }
    } else {
        LOCK_GUARD(g_selectMutex);
        rc = shutdown(fd, how);
    }

    if (rc < 0) {
        printf("Shutdown fd=%d fail, errno=%d.\n", fd, errno);
    } else {
        printf("Shutdown fd=%d success.\n", fd);
    }
}
