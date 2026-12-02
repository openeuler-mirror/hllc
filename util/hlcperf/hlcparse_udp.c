/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdio.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include <pthread.h>
#include <errno.h>
#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include <signal.h>
#include <fcntl.h>
#include <inttypes.h>
#include "latency_mgr.h"
#include "socket_def.h"
#include "socket_mgr.h"
#include "udp_sock_def.h"
#include "common.h"
#include "ip_utils.h"
#include "statistics.h"
#include "hlcparse.h"

#define MAX_BYTE_NUM 255
/* recvfrom 同步阻塞模式下的默认接收超时(秒)，超时后退出收包循环，避免永久阻塞 */
#define DEFAULT_RECV_TIMEOUT_SEC 10
static inline void ConstructAddr(struct sockaddr_in *addr, const char *ip, uint16_t port);
static RETURN_CODE DoConnect(const struct sockaddr_in *bindAddr, const struct sockaddr_in *connectAddr);
typedef enum {
    SOCK_MODE_MULIT,
    SOCK_MODE_NORMAL,
    SOCK_MODE_CNT,
} SOCK_MODE;

typedef enum {
    UDP_SEND,
    SENDTO,
    UDP_RECV,
    RECVFROM,
    DATA_OPERATION_CNT,
    NORMAL_RTTC,
    NORMAL_RTTS,
    MULTI_RTTC,
    MULTI_RTTS,
    UDP_DUP,
    UDP_WRITE,
    UDP_READ
} UDP_DATA_OPERATION;

typedef struct {
    uint32_t localPort;
    uint32_t remotePort;
    char localIp[MAX_IP_LENGTH];
    char remoteIp[MAX_IP_LENGTH];
    int buflen;
    int iops;
    uint64_t times;
    int nodeInGroup;
    UDP_DATA_OPERATION operation;
} UdpDataExParam;

int g_sockfd = -1;
uint64_t g_recvFromIndex = 0;
SOCK_MODE g_udpSockMode = SOCK_MODE_NORMAL;
SOCKET_STATUS g_sockStatus = SOCKET_STATUS_CREATED;
struct sockaddr g_connectedAddr = {0};

#define DEFAULT_WARMUP_ITERS 100000
typedef enum {
    DO_WARMUP_ON = 0,
    DO_WARMUP_OFF,
} WarmupMode;
WarmupMode g_udpDoWarmupMode = DO_WARMUP_ON;

void ExecuteUdpSetMode(int argc, char *argv[]);
void ExecuteUdpSetSockOpt(int argc, char *argv[]);
void ExecuteUdpSend(int argc, char *argv[]);
void ExecuteUdpSendTo(int argc, char *argv[]);
void ExecuteUdpRecv(int argc, char *argv[]);
void ExecuteUdpRecvFrom(int argc, char *argv[]);
void ExecuteUdpClose(int argc, char *argv[]);
void ExecuteBind(int argc, char *argv[]);
void ExecuteUdpNormalRttc(int argc, char *argv[]);
void ExecuteUdpNormalRtts(int argc, char *argv[]);
void ExecuteMultiRttc(int argc, char *argv[]);
void ExecuteMultiRtts(int argc, char *argv[]);
void ExecutePrintShm(int argc, char *argv[]);
void ExecuteUdpSetWarmup(int argc, char *argv[]);
void ExecuteGetRecvFromIndex(int argc, char *argv[]);
void ExecuteUdpWrite(int argc, char *argv[]);
void ExecuteUdpRead(int argc, char *argv[]);


static uint8_t *ConstructSendBuf(size_t size);
static int SetUdpMultiMode(char *argv[]);
static void SetUdpPortReuse(void);
static void SetUdpTimeout(char *argv[]);
static void SetUdpMultiloop(char *argv[]);

Command g_udpCommands[] = {
    {"setmode", ExecuteUdpSetMode, "setmode [none/select/epoll/epoll1] [lt/et] [timeout]"},
    {"setsockopt", ExecuteUdpSetSockOpt, "setsockopt [multi] [multicast ip]\n"
                          "                          [reuse] [on/off]\n"
                          "                          [multiloop] [1/0]\n"
                          "                          [timeout] [recv/send] [value(s)]"},
    {"bind", ExecuteBind, "bind [local_ip:port]"},
    {"send", ExecuteUdpSend,
        "send [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {"sendto", ExecuteUdpSendTo, "sendto [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {"recv", ExecuteUdpRecv, "recv [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {"recvfrom", ExecuteUdpRecvFrom, "recvfrom [blocksize] [iops] [times]"},
    {"close", ExecuteUdpClose, "close"},
    {"rttc", ExecuteUdpNormalRttc, "rttc [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {"rtts", ExecuteUdpNormalRtts, "rtts [buflen] [iops] [times]"},
    {"mrttc", ExecuteMultiRttc, "mrttc [remote_ip:remote_port] [blocksize] [iops] [times] [nodeInGroup]"},
    {"mrtts", ExecuteMultiRtts, "mrtts [blocksize] [iops] [times]"},
    {"printshm", ExecutePrintShm, "printshm"},
    {"getshmaddr", ExcuteGetShmAddr, "getshmaddr [shmname]"},
    {"switchwarmup", ExecuteUdpSetWarmup, "switchwarmup [on/off]"},
    {"getrecvfromindex", ExecuteGetRecvFromIndex, "getrecvfromindex"},
    {"write", ExecuteUdpWrite, "write [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {"read", ExecuteUdpRead, "read [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {NULL, NULL, NULL} // 结束标记
};

static int InitUdp(void)
{
    if (g_sockfd >= 0) {
        return HLC_OK;
    }

    g_sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_sockfd < 0) {
        printf("Create socket failed, errno=%d.\n", errno);
        return HLC_ERR;
    }
    printf("Socket created successfully fd:%d.\n", g_sockfd);
    return HLC_OK;
}

static void UdpClose(void)
{
    if (g_sockfd < 0) {
        printf("Socket has been closed.\n");
        return;
    }

    int ret = close(g_sockfd);
    if (ret < 0) {
        printf("Socket close fd=%d fail, ret=%d, errno=%d.\n", g_sockfd, ret, errno);
    } else {
        printf("Socket close success.\n");
    }
    g_sockfd = -1;
    return;
}

static SOCKET_STATUS GetSocketStatus(void)
{
    if (g_sockfd < 0 || g_sockfd >= g_socketMgr.capacity) {
        printf("Socket has been closed.\n");
        return SOCKET_STATUS_CREATED;
    }

    Socket *sock = g_socketMgr.table[g_sockfd];
    if (sock == NULL) {
        return SOCKET_STATUS_CREATED;
    }

    return sock->status;
}

void AttachUdpCommand(Command **out)
{
    int ret;

    if (out != NULL) {
        *out = g_udpCommands;
    }

    ret = InitUdp();
    if (ret != HLC_OK) {
        printf("Udp init failed.\n");
        return;
    }
}

static bool UdpBindParaCheck(const char *inputStr)
{
    char ip[MAX_IP_LENGTH] = {0};
    uint16_t port = 0;
    if ((CheckIpport(inputStr, ip, &port, 1, SOCKET_TYPE_UDP) != HLC_OK)) {
        return false;
    }

    if (strncmp(ip, g_hlcConfig->ip, MAX_IP_LENGTH) != 0) {
        printf("Request ip not match hlc config ip, ipStr=%s, ipconfig=%s\n", ip, g_hlcConfig->ip);
        return false;
    }

    return true;
}

void ExecuteBind(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    if (!UdpBindParaCheck(argv[1]) || InitUdp() != HLC_OK) {
        return;
    }

    struct sockaddr bindAddr;
    RETURN_CODE ret = IpPortStr2SockAddr(argv[1], &bindAddr);
    if (ret != HLC_OK) {
        printf("Failed to convert string to addr.");
        return;
    }

    if (GetSocketStatus() < SOCKET_STATUS_BIND) {
        int ret = bind(g_sockfd, &bindAddr, sizeof(bindAddr));
        if (ret < 0) {
            printf("Failed to Bind addr failed, errno=%d.\n", errno);
            return;
        }
        UdpSocket *udpSocket =  GET_UDP_SOCKET(g_socketMgr.table[g_sockfd]);
        if (udpSocket == NULL || udpSocket->listener == NULL) {
            printf("udpSocket or udpListener is NULL.\n");
            return;
        }
        printf("Listener addr: %p, shmname: %s.\n", udpSocket->listener->listenerShm.addr,
            udpSocket->listener->listenerShm.name);
        printf("Bind addr success.\n");
    }
}

static RETURN_CODE ConstructMulticastAddr(const char *multiIp, uint16_t port, struct ip_mreq *mreq)
{
    char multiIpstr[MAX_IP_PORT_STR_LEN] = {0};
    int ret = sprintf_s(multiIpstr, MAX_IP_PORT_STR_LEN, "%s:%u", multiIp, port);
    if (ret < 0) {
        printf("Failed to construct multicast ip, ret=%d\n", ret);
        return HLC_ERR;
    }
    struct sockaddr addr = {0};
    RETURN_CODE retCode = IpPortStr2SockAddr(multiIpstr, &addr);
    if (retCode != HLC_OK) {
        printf("Failed to construct multicast ip addr struct, ret=%d\n", retCode);
        return HLC_ERR;
    }
    mreq->imr_multiaddr.s_addr = ((struct sockaddr_in *)&addr)->sin_addr.s_addr;
    if (UNLIKELY(!IsValidUdpRemoteMulticastSAddr(mreq->imr_multiaddr.s_addr))) {
        printf("Invalid remote multicast ip.\n");
        return HLC_ERR;
    }
    return HLC_OK;
}

static void ApplyMulticastMembership(struct ip_mreq *mreq)
{
    UdpSocket *udpSocket = GET_UDP_SOCKET(g_socketMgr.table[g_sockfd]);
    int ret = setsockopt(g_sockfd, IPPROTO_IP, IP_ADD_MEMBERSHIP, mreq, sizeof(*mreq));
    if (ret != 0 || udpSocket == NULL || udpSocket->multicastListener == NULL) {
        printf("Failed to set sockopt as multicast.\n");
        return;
    }
    int64_t ipRangeIndex = IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, mreq->imr_multiaddr.s_addr);
    if (ipRangeIndex < 0 || ipRangeIndex >= g_hlcConfig->udpMulticastIpRangeSize) {
        printf("Multicast ip out of range, ipRangeIndex=%ld.\n", (long)ipRangeIndex);
        return;
    }
    MultiListener *multicastListener = &udpSocket->multicastListener[ipRangeIndex];
    if (multicastListener->listener == NULL) {
        printf("Multicast listener is not created, ipRangeIndex=%ld.\n", (long)ipRangeIndex);
        return;
    }
    printf("Multicast listener addr: %p, shmname: %s.\n", multicastListener->listener->listenerShm.addr,
        multicastListener->listener->listenerShm.name);
}

// 设置组播模式并加入组播组
static int SetUdpMultiMode(char *argv[])
{
    if (GetSocketStatus() < SOCKET_STATUS_BIND) {
        printf("Please explicitly bind the socket first.\n");
        return HLC_ERR;
    }
    g_udpSockMode = SOCK_MODE_MULIT;
    struct ip_mreq mreq;
    struct sockaddr_in *addrIn = (struct sockaddr_in *)&(((UdpSocket *)g_socketMgr.table[g_sockfd])
        ->sock.localAddr);
    uint16_t port = ntohs(addrIn->sin_port);
    if (ConstructMulticastAddr(argv[2], port, &mreq) != HLC_OK) { // argv[2]为组播ip
        return HLC_ERR;
    }
    ApplyMulticastMembership(&mreq);
    return HLC_OK;
}

// 设置端口复用
static void SetUdpPortReuse(void)
{
    int reuse = 1;
    int ret = setsockopt(g_sockfd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    if (ret != 0) {
        printf("Failed to set portreuse.\n");
        return;
    }
    printf("Set portreuse success.\n");
}

// 设置收/发超时: timeout recv/send <seconds>
static void SetUdpTimeout(char *argv[])
{
    if (strcmp(argv[ARGS_NUM_2], "recv") != 0 && strcmp(argv[ARGS_NUM_2], "send") != 0) {
        printf("Invalid option.\n");
        return;
    }
    int optionName = (strcmp(argv[ARGS_NUM_2], "recv") == 0) ? SO_RCVTIMEO : SO_SNDTIMEO;
    struct timeval timeout = { .tv_sec = atoi(argv[ARGS_NUM_3]), .tv_usec = 0 };
    int ret = setsockopt(g_sockfd, SOL_SOCKET, optionName, &timeout, sizeof(timeout));
    if (ret != 0) {
        printf("Failed to set timeout.\n");
        return;
    }
    printf("Set timeout success.\n");
}

// 设置组播回环开关
static void SetUdpMultiloop(char *argv[])
{
    int enable = atoi(argv[2]);
    int ret = setsockopt(g_sockfd, IPPROTO_IP, IP_MULTICAST_LOOP, &enable, sizeof(enable));
    if (ret != 0) {
        printf("Failed to set multiloop.\n");
        return;
    }
    printf("Set multiloop success.\n");
}

void ExecuteUdpSetSockOpt(int argc, char *argv[])
{
    if (GetSocketStatus() < SOCKET_STATUS_BIND) {
        printf("Please explicitly bind the socket first.\n");
        return;
    }

    if (!(argc == ARGS_NUM_3 || (strcmp(argv[1], "timeout") == 0 && argc == ARGS_NUM_4))) {
        printf("Invalid arg num.\n");
        return;
    }

    if (strcmp(argv[1], "multi") == 0) {
        if (SetUdpMultiMode(argv) == HLC_OK) {
            printf("Set socket mode to \"%s\".\n", argv[1]);
        }
        return;
    } else if (strcmp(argv[1], "reuse") == 0) {
        SetUdpPortReuse();
        return;
    } else if (strcmp(argv[1], "timeout") == 0) {
        SetUdpTimeout(argv);
        return;
    } else if (strcmp(argv[1], "multiloop") == 0) {
        SetUdpMultiloop(argv);
        return;
    } else {
        printf("Invalid sock mode, \"multi\" or \"normal\" are needed.\n");
        return;
    }
}

static int CheckDataExchangeParam(int argc, char *argv[], UdpDataExParam *out)
{
    if (argc != ARGS_NUM_4 && argc != ARGS_NUM_5 && argc != ARGS_NUM_6) {
        printf("Invalid arg num.\n");
        return HLC_ERR; // 参数错误
    }
    uint32_t idx = 1;

    if (argc == ARGS_NUM_6) {
        idx += 2; // argc为6时，argv[1]和argv[2]为ip和端口
        if ((CheckIpport(argv[1], out->localIp, (uint16_t*)&out->localPort,  // argv[1]为本地端ip和端口
            0, SOCKET_TYPE_UDP) != HLC_OK) ||
            (CheckIpport(argv[2], out->remoteIp, (uint16_t*)&out->remotePort,  // argv[2]为对端ip和端口
                0, SOCKET_TYPE_UDP) != HLC_OK)) {
            return HLC_ERR;
        }
    } else if (argc == ARGS_NUM_5) {
        idx += 1;
        if ((CheckIpport(argv[1], out->remoteIp, (uint16_t*)&out->remotePort,
            0, SOCKET_TYPE_UDP) != HLC_OK)) { // argv[1]为远端iip和端口
            return HLC_ERR;
        }
    }

    out->buflen = atoi(argv[idx]);
    if (out->buflen == 0) {
        printf("buflen should be greater than 0\n");
        return HLC_ERR;
    }
    out->iops = atoi(argv[idx + 1]); // argv[idx + 1]为iops
    char *endptr;
    errno = 0;
    unsigned long long val = strtoull(argv[idx + 2], &endptr, DECIMAL_BASE);  // 参数4表示times
    if (errno == ERANGE || *endptr != '\0' || val > UINT64_MAX) {
        printf("Invalid argument times.");
        return HLC_ERR;
    }
    out->times = (uint64_t)val;
    if (out->times == 0) {
        printf("Times should be greater than 0\n");
        return HLC_ERR;
    }

    return HLC_OK;
}

void UdpDoRecvFrom(UdpDataExParam *p);
void UdpCommFdProcess(char *input)
{
    char funcName[PARAM_MAX_LENGTH] = {0};
    char bufLen[PARAM_MAX_LENGTH] = {0};
    char iops[PARAM_MAX_LENGTH] = {0};
    char times[PARAM_MAX_LENGTH] = {0};

    int rc = sscanf_s(input, "%s %s %s %s", funcName, sizeof(funcName), bufLen, sizeof(bufLen),
        iops, sizeof(iops), times, sizeof(times));
    if (rc != (ARGS_NUM_4)) {
        printf("Invalid input format.\n");
        return;
    }

    if (strcmp(funcName, "recvfrom") != 0) {
        printf("Error command.\n");
        return;
    }

    UdpDataExParam *arg = (UdpDataExParam*)malloc(sizeof(UdpDataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }
    char *args[ARGS_NUM_4] = {funcName, bufLen, iops, times};
    if (CheckDataExchangeParam(ARGS_NUM_4, args, arg) != HLC_OK) {
        FREE_PTR(arg);
        return;
    }

    UdpDoRecvFrom(arg);
    FREE_PTR(arg);
}

static void *DoUdpEpoll(void *arg)
{
    struct epoll_event ev;
    if (g_muxerTrgMode == MUXER_TGR_ET) {
        ev.events = EPOLLIN | EPOLLET; // 边缘触发模式
        ev.data.fd = g_sockfd;
    } else {
        ev.events = EPOLLIN;           // 水平触发模式
        ev.data.fd = g_sockfd;
    }
    if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, g_sockfd, &ev) == -1) {
        printf("[Server] epoll_ctl add client failed. epfd=%d, commFd=%d, errno=%d\n", g_epfd, g_sockfd, errno);
        (void)close(g_epfd);
        g_epfd = -1;
        return NULL;
    }

    struct epoll_event events[MAX_FD];
    while (1) {
        int rdCnt = epoll_wait(g_epfd, events, MAX_FD, g_muxerTimeout);
        if (rdCnt < 0) {
            printf("epoll_wait failed, errno=%d.\n", errno);
            break;
        }
        for (int i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            if (fd != g_sockfd) {
                continue;
            }
            printf("[Server] ready to recvfrom, commFd=%d. Please enter the recvfrom command.\n", fd);
            atomic_store(&g_readlineType, MUXER_READ);   // 改变状态，交由主线程处理
            while (atomic_load(&g_readlineType) != MAIN_READ) {  // 等待处理完成
                sleep(1);
            }
        }
    }
    (void)close(g_epfd);
    g_epfd = -1;
    printf("epoll wait quit.");
    return NULL;
}

static void *DoUdpEpollPwait(void *arg)
{
    struct epoll_event ev;
    if (g_muxerTrgMode == MUXER_TGR_ET) {
        ev.events = EPOLLIN | EPOLLET; // 边缘触发模式
        ev.data.fd = g_sockfd;
    } else {
        ev.events = EPOLLIN;           // 水平触发模式
        ev.data.fd = g_sockfd;
    }
    if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, g_sockfd, &ev) == -1) {
        printf("[Server] epoll_ctl add client failed. epfd=%d, commFd=%d, errno=%d\n", g_epfd, g_sockfd, errno);
        (void)close(g_epfd);
        g_epfd = -1;
        return NULL;
    }

    sigset_t mask;
    (void)sigemptyset(&mask);
    (void)sigaddset(&mask, SIGUSR1); // 在等待期间临时阻塞 SIGUSR1

    struct epoll_event events[MAX_FD];
    while (1) {
        int rdCnt = epoll_pwait(g_epfd, events, MAX_FD, g_muxerTimeout, &mask);
        if (rdCnt < 0) {
            printf("epoll_wait failed, errno=%d.\n", errno);
            break;
        }
        for (int i = 0; i < rdCnt; ++i) {
            int fd = events[i].data.fd;
            if (fd != g_sockfd) {
                continue;
            }
            printf("[Server] ready to recvfrom, commFd=%d. Please enter the recvfrom command.\n", fd);
            atomic_store(&g_readlineType, MUXER_READ);   // 改变状态，交由主线程处理
            while (atomic_load(&g_readlineType) != MAIN_READ) {  // 等待处理完成
                sleep(1);
            }
        }
    }
    (void)close(g_epfd);
    g_epfd = -1;
    printf("epoll wait quit.");
    return NULL;
}


static void *DoUdpSelect(void *arg)
{
    fd_set rdset;
    struct timeval timeout;

    while (1) {
        if (g_sockfd < 0 || g_sockfd >= FD_SETSIZE) {  // close 后退出 select 线程，fd 超限避免 FD_SET 越界
            break;
        }
        FD_ZERO(&rdset);
        FD_SET(g_sockfd, &rdset);

        if (g_muxerTimeout >= 0) {
            timeout.tv_sec = g_muxerTimeout / MSEC_TO_SEC;
            timeout.tv_usec = (g_muxerTimeout % MSEC_TO_SEC) * MSEC_TO_SEC;
        }

        int activity = select(g_sockfd + 1, &rdset, NULL, NULL,
                              (g_muxerTimeout < 0 ? NULL : &timeout));
        if (activity < 0) {
            printf("select failed, errno=%d.\n", errno);
            break;
        } else if (activity == 0) {
            continue;
        }

        if (FD_ISSET(g_sockfd, &rdset)) {
            printf("[Server] ready to recvfrom, commFd=%d. Please enter the recvfrom command.\n", g_sockfd);
            atomic_store(&g_readlineType, MUXER_READ);   // 改变状态，交由主线程处理
            while (atomic_load(&g_readlineType) != MAIN_READ) {  // 等待处理完成
                sleep(1);
            }
        }
    }

    printf("udp select quit.\n");
    return NULL;
}

static void StartUdpSelectThread(void)
{
    pthread_t selectTid;
    int rc = pthread_create(&selectTid, NULL, DoUdpSelect, NULL);
    if (rc != 0) {
        printf("Failed to create udp select thread. rc=%d, err=%s.\n", rc, strerror(rc));
        return;
    }
    (void)pthread_detach(selectTid);
}

static RETURN_CODE UdpSetModeCheck(int argc, char *argv[])
{
    if (GetSocketStatus() < SOCKET_STATUS_BIND) {
        printf("Please bind the socket first.\n");
        return HLC_ERR;
    }
    if (argc < ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return HLC_ERR;
    }
    if (g_muxerMode != MUXER_NONE) {
        printf("Not support switching muxer mode.\n");
        return HLC_ERR;
    }
    return HLC_OK;
}

void ExecuteUdpSetMode(int argc, char *argv[])
{
    if (UdpSetModeCheck(argc, argv) != HLC_OK) {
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
    pthread_t tid;
    int rc;
    switch (g_muxerMode) {
        case MUXER_SELECT:
            StartUdpSelectThread();
            break;
        case MUXER_EPOLL:
            g_epfd = epoll_create(1);
            if (g_epfd < 0) {
                printf("Create epoll failed, errno=%d.\n", errno);
                return;
            }
            rc = pthread_create(&tid, NULL, DoUdpEpoll, NULL);
            if (rc != 0) {
                printf("Failed to create udp epoll thread. rc=%d, err=%s.\n", rc, strerror(rc));
                (void)close(g_epfd);
                g_epfd = -1;
                return;
            }
            (void)pthread_detach(tid);   /* create 已确认成功，detach 无失败路径 */
            break;
        case MUXER_EPOLL1:
            g_epfd = epoll_create1(EPOLL_CLOEXEC);
            if (g_epfd < 0) {
                printf("Create epoll failed, errno=%d.\n", errno);
                return;
            }
            rc = pthread_create(&tid, NULL, DoUdpEpoll, NULL);
            if (rc != 0) {
                printf("Failed to create udp epoll1 thread. rc=%d, err=%s.\n", rc, strerror(rc));
                (void)close(g_epfd);
                g_epfd = -1;
                return;
            }
            (void)pthread_detach(tid);
            break;
        case MUXER_EPOLL_PWAIT:
            g_epfd = epoll_create(1);
            if (g_epfd < 0) {
                printf("Create epoll pwait failed, errno=%d.\n", errno);
                return;
            }
            rc = pthread_create(&tid, NULL, DoUdpEpollPwait, NULL);
            if (rc != 0) {
                printf("Failed to create udp epoll pwait thread. rc=%d, err=%s.\n", rc, strerror(rc));
                (void)close(g_epfd);
                g_epfd = -1;
                return;
            }
            (void)pthread_detach(tid);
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
};

static RETURN_CODE DoConnect(const struct sockaddr_in *bindAddr, const struct sockaddr_in *connectAddr)
{
    // connect
    if (g_sockStatus < SOCKET_STATUS_CONNECTED) {
        if (connect(g_sockfd, (const struct sockaddr *)connectAddr, sizeof(struct sockaddr_in)) < 0) {
            printf("Failed to connect, errno=%d\n", errno);
            return HLC_ERR;
        }
        g_connectedAddr = *((struct sockaddr *)connectAddr);
        g_sockStatus = SOCKET_STATUS_CONNECTED;
        printf("Connect success.\n");
    }
    return HLC_OK;
}

static uint8_t *ConstructSendBuf(size_t size)
{
    uint8_t *sendBuf = (uint8_t *)calloc(1, size);
    if (sendBuf == NULL) {
        return NULL;
    }
    for (int i = 0; i < size; i++) {
        sendBuf[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }

    return sendBuf;
}

static RETURN_CODE ConstructRttcData(uint8_t **sntf, uint8_t **rcvf, int buflen, DATA_OPERATION operation)
{
    if (operation < 0 || operation > RTTS || buflen <= 0) {
        return HLC_ERR;
    }

    if (sntf == NULL && (operation == SEND || operation == RTTC)) {
        return HLC_ERR;
    }

    if (rcvf == NULL && (operation == RECV || operation == RTTS || operation == RTTC)) {
        return HLC_ERR;
    }
    // 构造&初始化数据：
    if (sntf != NULL) {
        *sntf = ConstructSendBuf(buflen);
        if (*sntf == NULL) {
            printf("Calloc send buffer failed.\n");
            return HLC_ERR;
        }
    }

    if (rcvf != NULL) {
        *rcvf = (uint8_t*)calloc(1, buflen);
        if (*rcvf == NULL) {
            if (sntf != NULL) {
                FREE_PTR(*sntf);
            }
            printf("Calloc recv buffer failed.\n");
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

static void FreeRttcData(uint8_t *sntf, uint8_t *rcvf)
{
    FREE_PTR(sntf);
    FREE_PTR(rcvf);
}

void UdpDoSend(UdpDataExParam *p)
{
    if (InitUdp() != HLC_OK) {
        return;
    }

    uint8_t *buffer = NULL;    // 构造数据
    if (ConstructRttcData(&buffer, NULL, p->buflen, SEND) != HLC_OK) {
        printf("Construct data failed.\n");
        return;
    }

    struct sockaddr_in serverAddr, clientAddr;
    ConstructAddr(&serverAddr, p->remoteIp, p->remotePort);
    ConstructAddr(&clientAddr, p->localIp, p->localPort);

    RETURN_CODE ret = DoConnect(&clientAddr, &serverAddr);
    if (ret != HLC_OK) {
        FREE_PTR(buffer);
        return;
    }

    // send
    uint64_t sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        uint64_t startT = LatencyStart();        // 打点1
        ssize_t rc = send(g_sockfd, buffer, p->buflen, 0);
        if (UNLIKELY(rc < 0)) {
            if (errno == EAGAIN) {
                continue;
            }
            printf("Send by fd=%d fail, sendIdx=%" PRIu64 ", ret=%ld, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            LatencyEnd(g_sockfd, SEND_LATENCY, startT);        // 打点2
            sntBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    PrintfConnectDelay(g_sockfd, UBR_CONNECT_LATENCY);
    FREE_PTR(buffer);
    if (!isFail) {
        double loss = 1.0 - ((double)sntBytes / ((double)p->times * p->buflen));
	        printf("Send by fd=%d, loss rate = %.2f, sent bytes=%" PRIu64 ", send cnt=%" PRIu64 ".\n",
                    g_sockfd, loss, sntBytes, p->times);
    }
}

void UdpDoWrite(UdpDataExParam *p)
{
    if (InitUdp() != HLC_OK) {
        return;
    }

    uint8_t *buffer = NULL;    // 构造数据
    if (ConstructRttcData(&buffer, NULL, p->buflen, SEND) != HLC_OK) {
        printf("Construct data failed.\n");
        return;
    }

    struct sockaddr_in serverAddr, clientAddr;
    ConstructAddr(&serverAddr, p->remoteIp, p->remotePort);
    ConstructAddr(&clientAddr, p->localIp, p->localPort);

    RETURN_CODE ret = DoConnect(&clientAddr, &serverAddr);
    if (ret != HLC_OK) {
        FREE_PTR(buffer);
        return;
    }

    // write
    ssize_t sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        uint64_t startT = LatencyStart();        // 打点1
        ssize_t rc = write(g_sockfd, buffer, p->buflen);
        if (UNLIKELY(rc < 0)) {
            if (errno == EAGAIN) {
                continue;
            }
            printf("write by fd=%d fail, writeIdx=%" PRIu64 ", ret=%ld, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            LatencyEnd(g_sockfd, SEND_LATENCY, startT);        // 打点2
            sntBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    PrintfConnectDelay(g_sockfd, UBR_CONNECT_LATENCY);
    FREE_PTR(buffer);
    if (!isFail) {
        double loss = 1.0 - ((double)sntBytes / ((double)p->times * p->buflen));
        printf("Write by fd=%d, loss rate = %.2f, sent bytes=%zd, write cnt=%" PRIu64 ".\n",
            g_sockfd, loss, sntBytes, p->times);
    }
}

void UdpDoSendTo(UdpDataExParam *p)
{
    if (InitUdp() != HLC_OK) {
        return;
    }

    // 构造数据
    uint8_t *buffer = NULL;
    if (ConstructRttcData(&buffer, NULL, p->buflen, SEND) != HLC_OK) {
        printf("Construct data failed.\n");
        return;
    }

    // serverAddr
    struct sockaddr_in serverAddr;
    ConstructAddr(&serverAddr, p->remoteIp, p->remotePort);
    struct sockaddr_in clientAddr;
    ConstructAddr(&clientAddr, p->localIp, p->localPort);

    // send
    ssize_t rc = 0;
    ssize_t sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    uint64_t startT = 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rc = sendto(g_sockfd, buffer, p->buflen, 0, (const struct sockaddr *)&serverAddr, sizeof(struct sockaddr_in));
        // 打点2
        if (UNLIKELY(rc < 0)) {
            if (errno == EAGAIN) {
                continue;
            }
            printf("Send by fd=%d fail, sendIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            LatencyEnd(g_sockfd, SEND_LATENCY, startT);
            sntBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    PrintfConnectDelay(g_sockfd, UBR_CONNECT_LATENCY);
    FREE_PTR(buffer);
    if (!isFail) {
        double lossRate = 1.0 - ((double)sntBytes / ((double)p->times * p->buflen));
        printf("Send by fd=%d, loss rate = %.2f, sent bytes=%zd, send cnt=%" PRIu64 ".\n", g_sockfd,
            lossRate, sntBytes, p->times);
    }
}
static inline void ConstructAddr(struct sockaddr_in *addr, const char *ip, uint16_t port)
{
    addr->sin_family = AF_INET;
    addr->sin_port = htons(port);
    addr->sin_addr.s_addr = inet_addr(ip);
}
void UdpDoRecv(UdpDataExParam *p)
{
    if (InitUdp() != HLC_OK) {
        return;
    }

    // 构造数据：
    uint8_t *buffer = NULL;
    if (ConstructRttcData(NULL, &buffer, p->buflen, RECV) != HLC_OK) {
        printf("Construct data failed.\n");
        return;
    }

    struct sockaddr_in serverAddr;
    ConstructAddr(&serverAddr, p->localIp, (uint16_t)p->localPort);
    struct sockaddr_in clientAddr;
    ConstructAddr(&clientAddr, p->remoteIp, (uint16_t)p->remotePort);

    RETURN_CODE ret = DoConnect(&serverAddr, &clientAddr);
    if (ret != HLC_OK) {
        FREE_PTR(buffer);
        return;
    }

    // recv
    ssize_t rcvBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        uint64_t startT = LatencyStart();
        ssize_t rc = recv(g_sockfd, buffer, p->buflen, 0);
        // 打点2
        if (UNLIKELY(rc < 0)) {
            printf("Recv to fd=%d fail, recvIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            LatencyEnd(g_sockfd, RECV_LATENCY, startT);
            rcvBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Recv from fd=%d, recv cnt=%" PRIu64 ", recv bytes=%zd.\n", g_sockfd, p->times, rcvBytes);
    }
}

void UdpDoRead(UdpDataExParam *p)
{
    if (InitUdp() != HLC_OK) {
        return;
    }

    // 构造数据：
    uint8_t *buffer = NULL;
    if (ConstructRttcData(NULL, &buffer, p->buflen, RECV) != HLC_OK) {
        printf("Construct data failed.\n");
        return;
    }

    struct sockaddr_in serverAddr;
    ConstructAddr(&serverAddr, p->localIp, (uint16_t)p->localPort);
    struct sockaddr_in clientAddr;
    ConstructAddr(&clientAddr, p->remoteIp, (uint16_t)p->remotePort);

    RETURN_CODE ret = DoConnect(&serverAddr, &clientAddr);
    if (ret != HLC_OK) {
        FREE_PTR(buffer);
        return;
    }

    // recv
    ssize_t rcvBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        uint64_t startT = LatencyStart();
        ssize_t rc = read(g_sockfd, buffer, p->buflen);
        // 打点2
        if (UNLIKELY(rc < 0)) {
            printf("Read to fd=%d fail, readIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            LatencyEnd(g_sockfd, RECV_LATENCY, startT);
            rcvBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Read from fd=%d, read cnt=%" PRIu64 ", read bytes=%zd.\n", g_sockfd, p->times, rcvBytes);
    }
}

void UdpDoRecvFrom(UdpDataExParam *p)
{
    if (InitUdp() != HLC_OK) {
        return;
    }

    /* 同步接收模式下必须避免永久阻塞：设置默认接收超时，超时后 recvfrom 返回 EAGAIN 并退出循环 */
    struct timeval rcvTimeout = { .tv_sec = DEFAULT_RECV_TIMEOUT_SEC, .tv_usec = 0 };
    if (setsockopt(g_sockfd, SOL_SOCKET, SO_RCVTIMEO, &rcvTimeout, sizeof(rcvTimeout)) != 0) {
        printf("Set recvfrom timeout failed, errno=%d.\n", errno);
    }

    // 构造数据：
    uint8_t *buffer = NULL;
    if (ConstructRttcData(NULL, &buffer, p->buflen, RECV) != HLC_OK) {
        printf("Construct data failed.\n");
        return;
    }
    struct sockaddr_in clientAddr = {0};
    struct sockaddr_in serverAddr = {0};
    ConstructAddr(&serverAddr, p->localIp, p->localPort);

    int ret = -1;
    // recv
    ssize_t rcvBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    struct timespec t;
    for (uint64_t i = 0; i < p->times; i++) {
        // 打点1
        g_recvFromIndex = i;
        socklen_t len = sizeof(struct sockaddr_in);
        uint64_t startT = LatencyStart();
        ssize_t rc = recvfrom(g_sockfd, buffer, p->buflen, 0, (struct sockaddr *)&clientAddr, &len);
        // 打点2
        if (UNLIKELY(rc < 0)) {
            printf("Recv to fd=%d fail, recvIdx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else if (rc > 0) {
            LatencyEnd(g_sockfd, RECV_LATENCY, startT);
            rcvBytes += rc;
        } else {
            printf("Nothing to recv\n");
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        g_recvFromIndex = p->times;
    }
    /* 同步模式下超时/失败也打印已收统计，避免只看到 fail 而拿不到实际接收量 */
    printf("Recv from fd=%d, recv cnt=%" PRIu64 ", recv bytes=%zd%s.\n", g_sockfd,
        g_recvFromIndex, rcvBytes, isFail ? " (aborted)" : "");
}

static void DoPrePing(uint32_t buflen, uint8_t *sntf, uint8_t *rcvf, struct sockaddr *serverAddr, int memberNum)
{
    if (g_udpDoWarmupMode != DO_WARMUP_ON) {
        return;
    }

    ssize_t receiveByte = 0;
    ssize_t sendByte = 0;
    for (uint32_t i = 0, recvCount = 0; i < DEFAULT_WARMUP_ITERS; i++, recvCount = 0) {
        sendByte = sendto(g_sockfd, sntf, buflen, 0, serverAddr, sizeof(struct sockaddr_in));
        if (UNLIKELY(sendByte < 0)) {
            break;
        }
        do {
                receiveByte = recvfrom(g_sockfd, rcvf, buflen, 0, NULL, NULL);
                if (LIKELY(receiveByte > 0)) {
                    recvCount++;
                } else if (UNLIKELY(receiveByte < 0)) {
                    return;
                } else {    // receiveByte == 0：UDP 收到长度为 0 的数据报，避免死循环
                    printf("Warmup recv zero-length datagram, break.\n");
                    return;
                }
        } while (recvCount < memberNum);
    }
}

static void DoPrePong(uint32_t buflen, uint8_t *buffer, struct sockaddr *clientAddr)
{
    if (g_udpDoWarmupMode != DO_WARMUP_ON) {
        return;
    }

    socklen_t len = sizeof(struct sockaddr_in);
    for (uint32_t i = 0; i < DEFAULT_WARMUP_ITERS; i++) {
        ssize_t rcc = recvfrom(g_sockfd, buffer, buflen, 0, clientAddr, &len);
        if (UNLIKELY(rcc < 0)) {
            break;
        }
        ssize_t rcs = sendto(g_sockfd, buffer, (rcc <= buflen ? rcc : buflen),
            0, clientAddr, sizeof(struct sockaddr_in));
        if (UNLIKELY(rcs < 0)) {
            break;
        }
    }
}

static void UdpDoNormalRttc(const UdpDataExParam *p)
{
    if (GetSocketStatus() < SOCKET_STATUS_BIND) {
        printf("Please explicitly bind the socket first.\n");
        return;
    }

    uint8_t *sntf = NULL;
    uint8_t *rcvf = NULL;
    if (ConstructRttcData(&sntf, &rcvf, p->buflen, RTTC) != HLC_OK) {
        return;
    }

    struct sockaddr_in serverAddr;
    ConstructAddr(&serverAddr, p->remoteIp, p->remotePort);

    int isFail = 0;
    ssize_t receiveByte = 0;
    ssize_t sendByte = 0;
    TokenBucket tb = {0};
    if (TokenBucketInit(&tb, p->iops, &g_hlcConfig->timerCpuCores) != HLC_OK) {
        FreeRttcData(sntf, rcvf);
        return;
    }

    DoPrePing(p->buflen, sntf, rcvf, (struct sockaddr *)&serverAddr, 1);

    for (uint64_t i = 0; i < p->times; i++) {
        if (p->iops > 0) {
            TokenBucketGetToken(&tb);
        }

        uint64_t startT = LatencyStart(); // 计时起始
        sendByte = sendto(g_sockfd, sntf, p->buflen, 0,
            (const struct sockaddr *)&serverAddr, sizeof(struct sockaddr_in));
        if (UNLIKELY(sendByte < 0)) {
            printf("Rttc fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, sendByte, errno);
            isFail = 1;
            break;
        }

        receiveByte = recvfrom(g_sockfd, rcvf, p->buflen, 0, NULL, NULL);
        if (UNLIKELY(receiveByte < 0)) {
            printf("Rtts fd=%d recv fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, receiveByte, errno);
            isFail = 1;
            break;
        }

        LatencyEnd(g_sockfd, UDP_RTT_LATENCY, startT); // 结束起始&时延记录
    }

    PrintfConnectDelay(g_sockfd, UBR_CONNECT_LATENCY);
    FreeRttcData(sntf, rcvf);
    TokenBucketDestroy(&tb);
    printf("Rttc %s.\n", isFail ? "failed" : "success");
}

static void UdpDoNormalRtts(const UdpDataExParam *p)
{
    if (GetSocketStatus() < SOCKET_STATUS_BIND) {
        printf("Please explicitly bind the socket first.\n");
        return;
    }

    uint8_t *rcvf = NULL;
    if (ConstructRttcData(NULL, &rcvf, p->buflen, RTTS) != HLC_OK) {
        printf("Construct data failed.\n");
        return;
    }

    struct sockaddr_in clientAddr = {0};
    socklen_t len = sizeof(struct sockaddr_in);
    ssize_t rcc = 0;
    int isFail = 0;

    DoPrePong(p->buflen, rcvf, (struct sockaddr *)&clientAddr);

    for (uint64_t i = 0; i < p->times; i++) {
        rcc = recvfrom(g_sockfd, rcvf, p->buflen, 0, (struct sockaddr *)&clientAddr, &len);
        if (UNLIKELY(rcc < 0)) {
            printf("Rtts fd=%d recv fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, rcc, errno);
            isFail = 1;
            break;
        }
        /* 此处有概率失败，调用sendto时对端listener还未创建完成 */
        ssize_t rcs = sendto(g_sockfd, rcvf, (rcc <= p->buflen ? rcc : p->buflen), 0,
            (const struct sockaddr *)&clientAddr, sizeof(struct sockaddr_in));
        if (UNLIKELY(rcs < 0)) {
            printf("Rtts fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d\n", g_sockfd, i, rcs, errno);
            isFail = 1;
            break;
        }
    }

    FREE_PTR(rcvf);
    if (isFail) {
        printf("Rtts failed.\n");
    } else {
        printf("Rtts success.\n");
    }
}
static void inline UdpDoMultRtts(UdpDataExParam *p)
{
    UdpDoNormalRtts(p);
}

static void inline MultRttcFinish(uint8_t *sntf, uint8_t *rcvf, TokenBucket *tb, int isFail)
{
    FreeRttcData(sntf, rcvf);
    TokenBucketDestroy(tb);
    printf("Rttc %s.\n", isFail ? "failed" : "success");
}

static void UdpDoMultRttc(UdpDataExParam *p)
{
    if (GetSocketStatus() < SOCKET_STATUS_BIND) {
        printf("Please explicitly bind the socket first.\n");
        return;
    }
    uint8_t *sntf = NULL;
    uint8_t *rcvf = NULL;
    if (ConstructRttcData(&sntf, &rcvf, p->buflen, RTTC) != HLC_OK) {
        return;
    }

    struct sockaddr_in serverAddr;
    ConstructAddr(&serverAddr, p->remoteIp, p->remotePort);

    int isFail = 0;
    int memberNum = p->nodeInGroup;
    ssize_t recvSize = 0;
    ssize_t sendSize = 0;
    TokenBucket tb = {0};

    DoPrePing(p->buflen, sntf, rcvf, (struct sockaddr *)&serverAddr, memberNum);

    if (TokenBucketInit(&tb, p->iops, &g_hlcConfig->timerCpuCores) != HLC_OK) {
        FreeRttcData(sntf, rcvf);
        return;
    }

    for (uint64_t i = 0, recvCount = 0; i < p->times; i++, recvCount = 0) {
        if (p->iops > 0) {
            TokenBucketGetToken(&tb);
        }

        uint64_t startT = LatencyStart(); // 计时起始
        sendSize = sendto(g_sockfd, sntf, p->buflen, 0,
            (const struct sockaddr *)&serverAddr, sizeof(struct sockaddr_in));
        if (UNLIKELY(sendSize < 0)) {
            printf("Rttc fd=%d send fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, sendSize, errno);
            isFail = 1;
            goto exit;
        }
        do {
            recvSize = recv(g_sockfd, rcvf, p->buflen, 0);
            if (LIKELY(recvSize > 0)) {
                recvCount++;
            } else if (UNLIKELY(recvSize <= 0)) {
                printf("Rtts fd=%d recv fail, idx=%" PRIu64 ", ret=%zd, errno=%d.\n", g_sockfd, i, recvSize, errno);
                isFail = 1;
                goto exit;
            }
        } while (recvCount < memberNum);

        LatencyEnd(g_sockfd, UDP_MULTI_RTT_LATENCY, startT); // 结束起始&时延记录
    }
    PrintfConnectDelay(g_sockfd, UBR_CONNECT_LATENCY);
    exit:
    MultRttcFinish(sntf, rcvf, &tb, isFail);
}

void *UdpExecuteDataExchange(void *args)
{
    UdpDataExParam *p = (UdpDataExParam*)args;
    switch (p->operation) {
        case UDP_SEND:
            UdpDoSend(p);
            FREE_PTR(p);
            break;
        case SENDTO:
            UdpDoSendTo(p);
            FREE_PTR(p);
            break;
        case UDP_RECV:
            UdpDoRecv(p);
            break;
        case RECVFROM:
            /* 与 UDP_RECV 等同步分支保持同一约定：参数内存由调用者释放 */
            UdpDoRecvFrom(p);
            break;
        case NORMAL_RTTC:
            UdpDoNormalRttc(p);
            break;
        case NORMAL_RTTS:
            UdpDoNormalRtts(p);
            break;
        case MULTI_RTTS:
            UdpDoMultRtts(p);
            break;
        case MULTI_RTTC:
            UdpDoMultRttc(p);
            break;
        case UDP_WRITE:
            UdpDoWrite(p);
            FREE_PTR(p);
            break;
        case UDP_READ:
            UdpDoRead(p);
            break;
        default:
            printf("Unsupported operation.\n");
            break;
    }

    return NULL;
}

void ExecuteUdpSend(int argc, char *argv[])
{
    UdpDataExParam *arg = (UdpDataExParam*)malloc(sizeof(UdpDataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = UDP_SEND;
    pthread_t thread;
    int rc = pthread_create(&thread, NULL, UdpExecuteDataExchange, arg);
    if (rc != 0) {
        printf("Failed to create udp data exchange thread. rc=%d, err=%s.\n", rc, strerror(rc));
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(thread);
}

void ExecuteUdpWrite(int argc, char *argv[])
{
    UdpDataExParam *arg = (UdpDataExParam*)malloc(sizeof(UdpDataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = UDP_WRITE;
    pthread_t thread;
    int rc = pthread_create(&thread, NULL, UdpExecuteDataExchange, arg);
    if (rc != 0) {
        printf("Failed to create udp data exchange thread. rc=%d, err=%s.\n", rc, strerror(rc));
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(thread);
}

void ExecuteUdpSendTo(int argc, char *argv[])
{
    UdpDataExParam *arg = (UdpDataExParam*)malloc(sizeof(UdpDataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = SENDTO;
    pthread_t thread;
    int rc = pthread_create(&thread, NULL, UdpExecuteDataExchange, arg);
    if (rc != 0) {
        printf("Failed to create udp data exchange thread. rc=%d, err=%s.\n", rc, strerror(rc));
        FREE_PTR(arg);
        return;
    }
    (void)pthread_detach(thread);
}

void ExecuteUdpRecv(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }

    UdpDataExParam *arg = (UdpDataExParam*)malloc(sizeof(UdpDataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = UDP_RECV;
    UdpExecuteDataExchange(arg);
    FREE_PTR(arg);
}

void ExecuteUdpRead(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }

    UdpDataExParam *arg = (UdpDataExParam*)malloc(sizeof(UdpDataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = UDP_READ;
    UdpExecuteDataExchange(arg);
    FREE_PTR(arg);
}

void ExecuteUdpRecvFrom(int argc, char *argv[])
{
    UdpDataExParam *arg = (UdpDataExParam*)malloc(sizeof(UdpDataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RECVFROM;
    /* 保持标准 recvfrom 语义：同步阻塞等待收满 times 次后返回，结果同步打印 */
    UdpExecuteDataExchange(arg);
    FREE_PTR(arg);
}

void ExecuteUdpClose(int argc, char *argv[])
{
    UNREFERENCE_PARAM(argc);
    UNREFERENCE_PARAM(argv);
    UdpClose();
}

void ExecuteUdpNormalRttc(int argc, char *argv[])
{
    UdpDataExParam arg = {0};
    if (CheckDataExchangeParam(argc, argv, &arg) != HLC_OK) {
        return;
    }
    arg.operation = NORMAL_RTTC;
    UdpExecuteDataExchange(&arg);
}

void ExecuteUdpNormalRtts(int argc, char *argv[])
{
    UdpDataExParam arg = {0};
    if (CheckDataExchangeParam(argc, argv, &arg) != HLC_OK) {
        return;
    }
    arg.operation = NORMAL_RTTS;
    UdpExecuteDataExchange(&arg);
}

void ExecuteMultiRttc(int argc, char *argv[])
{
    UdpDataExParam arg = {0};
    if (argc != ARGS_NUM_6) {
        printf("The arg num is not correct. Expect %d, but it is %d\n", ARGS_NUM_6, argc);
        return;
    }

    if (CheckIpport(argv[1], arg.remoteIp, (uint16_t*)&arg.remotePort, 0, SOCKET_TYPE_UDP) != HLC_OK) {
        return;
    }

    if (StrToInt(argv[ARGS_NUM_2], &arg.buflen) != HLC_OK || arg.buflen <= 0) {
        printf("buflen should be greater than 0\n");
        return;
    }
    if (StrToInt(argv[ARGS_NUM_3], &arg.iops) != HLC_OK || arg.iops < 0) {
        printf("iops should be greater than 0\n");
        return;
    }
    const char *timesStr = argv[ARGS_NUM_4];
    if (timesStr == NULL || timesStr[0] == '\0' || timesStr[0] < '0' || timesStr[0] > '9') {
        printf("Invalid argument times.");
        return;
    }
    char *endptr = NULL;
    errno = 0;
    unsigned long long val = strtoull(timesStr, &endptr, DECIMAL_BASE);
    if (errno == ERANGE || *endptr != '\0' || val == 0) {
        printf("Invalid argument times.\n");
        return;
    }
    arg.times = (uint64_t)val;
    if (StrToInt(argv[ARGS_NUM_5], &arg.nodeInGroup) != HLC_OK || arg.nodeInGroup <= 0) {
        printf("nodeInGroup should be greater than 0\n");
        return;
    }

    arg.operation = MULTI_RTTC;
    UdpExecuteDataExchange(&arg);
}
void ExecuteMultiRtts(int argc, char *argv[])
{
    ExecuteUdpNormalRtts(argc, argv);
}

static void PrintfComponentInfo(UdpTrxComponent *component, uint32_t rtxSize, struct in_addr addr)
{
    if (component->trxlist == NULL) {
        return;
    }
    for (uint32_t i = 0; i < rtxSize; i++) {
        if (component->trxlist[i] == NULL) {
            continue;
        }
        printf("%s:\n", inet_ntoa(addr));
        printf("Export addr: %p, name: %s.\n", component->trxlist[i]->localShm.addr,
            component->trxlist[i]->localShm.name);
        printf("Import addr: %p, name: %s.\n", component->trxlist[i]->remoteShm.addr,
            component->trxlist[i]->remoteShm.name);
    }
    return;
}

void ExecutePrintShm(int argc, char *argv[])
{
    UNREFERENCE_PARAM(argc);
    UNREFERENCE_PARAM(argv);

    if (g_sockfd < 0) {
        printf("Udp socket has been closed.\n");
        return;
    }

    UdpSocket *udpSocket =  GET_UDP_SOCKET(g_socketMgr.table[g_sockfd]);
    if (udpSocket == NULL) {
        printf("Get udp socket failed.\n");
        return;
    }
    printf("Unicast:\n");
    uint32_t rtxSize = 1;
    uint32_t offset = 0;
    uint32_t ipBase = ntohl(g_hlcConfig->minRemoteIp.addr.s_addr);
    for (uint32_t ipOffset = 0; ipOffset < udpSocket->trxTable.ipAddrRangeSize; ipOffset++, offset++) {
        if (ipOffset == g_hlcConfig->udpRemoteIpRangeSize) {
                rtxSize = 8; // 组播size为 8
                offset -= g_hlcConfig->udpRemoteIpRangeSize;
                ipBase = ntohl(g_hlcConfig->minMulticastIp.addr.s_addr);
                printf("Multicast:\n");
        }
        for (uint32_t portOffset = 0; portOffset < udpSocket->trxTable.portRangeSize; portOffset++) {
            UdpTrxComponent *component = &udpSocket->trxTable.components[portOffset][ipOffset];
            uint64_t ipVal = (uint64_t)offset + ipBase;
            struct in_addr addr = {htonl((uint32_t)(ipVal & UINT32_MAX))};
            PrintfComponentInfo(component, rtxSize, addr);
        }
    }
}

void ExecuteUdpSetWarmup(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    if (strcmp(argv[1], "on") == 0) {
        g_udpDoWarmupMode = DO_WARMUP_ON;
    } else if (strcmp(argv[1], "off") == 0) {
        g_udpDoWarmupMode = DO_WARMUP_OFF;
    } else {
        printf("Invalid status, \"on\" or \"off\" are needed.\n");
        return;
    }

    printf("Warm up switch is \"%s\".\n", argv[1]);
}

void ExecuteGetRecvFromIndex(int argc, char *argv[])
{
    UNREFERENCE_PARAM(argc);
    UNREFERENCE_PARAM(argv);
    char ipstr[MAX_IP_PORT_STR_LEN];
    printf("Recv to fd=%d, current recvfrom index:%" PRIu64 "\n", g_sockfd, g_recvFromIndex);
}
