/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include <errno.h>
#include <stdint.h>
#include <pthread.h>
#include "latency_mgr.h"
#include "socket_def.h"
#include "common.h"
#include "hlcparse.h"

#define MAX_BYTE_NUM 255
static inline void ConstructAddr(struct sockaddr_in *addr, const char *ip, uint16_t port);
static RETURN_CODE BindAndConnect(const struct sockaddr_in *bindAddr, const struct sockaddr_in *connectAddr);
typedef enum {
    SOCK_MODE_MULIT,
    SOCK_MODE_NORMAL,
    SOCK_MODE_CNT,
} SOCK_MODE;

typedef enum {
    UDP_MODE_NONE,
    UDP_MODE_SELECT,
    UDP_MODE_EPOLL,
    UDP_MODE_CNT,
} UDP_MODE;

typedef enum {
    TYPE_LT,
    TYPE_ET,
    TYPE_CNT,
} TRIGGER_TYPE;

typedef enum {
    UDP_SEND,
    SENDTO,
    UDP_RECV,
    RECVFROM,
    DATA_OPERATION_CNT
} UDP_DATA_OPERATION;

typedef struct {
    uint32_t localPort;
    uint32_t remotePort;
    char localIp[MAX_IP_LENGTH];
    char remoteIp[MAX_IP_LENGTH];
    int buflen;
    int iops;
    int times;
    UDP_DATA_OPERATION operation;
} UdpDataExParam;

int g_sockfd = -1;
SOCK_MODE g_udpSockMode = SOCK_MODE_NORMAL;
UDP_MODE g_udpMode = UDP_MODE_NONE;
TRIGGER_TYPE g_type = TYPE_ET;
SOCKET_STATUS g_sockStatus = SOCKET_STATUS_CREATED;
int g_timeOut = 0;

void ExecuteUdpSetMod(int argc, char *argv[]);
void ExecuteUdpSetSockMod(int argc, char *argv[]);
void ExecuteUdpSend(int argc, char *argv[]);
void ExecuteUdpSendTo(int argc, char *argv[]);
void ExecuteUdpRecv(int argc, char *argv[]);
void ExecuteUdpRecvFrom(int argc, char *argv[]);
void ExecuteUdpClose(int argc, char *argv[]);
void ExecuteBind(int argc, char *argv[]);

static RETURN_CODE IpStr2SockAddr(const char *ipstr, struct sockaddr *addr);

Command g_udpCommands[] = {
    {"setmod", ExecuteUdpSetMod, "setmod [none/select/epoll] [lt/et] [timeout]"},
    {"setsockmod", ExecuteUdpSetSockMod, "setsockmod [multi/normal]"},
    {"bind", ExecuteBind, "bind [local_ip:port]"},
    {"send", ExecuteUdpSend,
        "send [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {"sendto", ExecuteUdpSendTo, "sendto [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {"recv", ExecuteUdpRecv, "recv [remote_ip:remote_port] [blocksize] [iops] [times]"},
    {"recvfrom", ExecuteUdpRecvFrom, "recvfrom [blocksize] [iops] [times]"},
    {"close", ExecuteUdpClose, "close"},
    {NULL, NULL, NULL} // 结束标记
};

static int InitUdp(void)
{
    g_sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_sockfd < 0) {
        printf("Create socket failed, errno=%d.\n");
        return HLC_ERR;
    }
    printf("Socket created successfully fd:%d.\n", g_sockfd);
    return HLC_OK;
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

void ExecuteUdpSetMod(int argc, char *argv[])
{
    if (argc != ARGS_NUM_4) {
        printf("Invalid arg num.\n");
        return;
    }

    if (strcmp(argv[1], "none") == 0) {
        g_udpMode = UDP_MODE_NONE;
    } else if (strcmp(argv[1], "select") == 0) {
        g_udpMode = UDP_MODE_SELECT;
    } else if (strcmp(argv[1], "epoll") == 0) {
        g_udpMode = UDP_MODE_EPOLL;
    } else {
        printf("Invalid mode, \"none\" , \"select\" , \"epoll\" are needed.\n");
        return;
    }

    if (strcmp(argv[2], "lt") == 0) { // argv[2] == "lt" 水平触发
        g_type = TYPE_LT;
    } else if (strcmp(argv[2], "et") == 0) { // argv[2] == "et" 边缘触发
        g_type = TYPE_ET;
    } else {
        printf("Invalid type, \"lt\" or \"et\" are needed.\n");
        return;
    }

    g_timeOut = atoi(argv[3]); // argv[3]， -1 阻塞；0 非阻塞直接返回；> 0 超时时间

    printf("Set mode to \"%s\".\n", argv[1]);
}

void ExecuteBind(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }
    struct sockaddr bindAddr;

    RETURN_CODE ret = IpStr2SockAddr(argv[1], &bindAddr);
    if (ret != HLC_OK) {
        printf("Failed to convert string to addr.");
        return;
    }

    if (g_sockStatus < SOCKET_STATUS_BIND) {
        int ret = bind(g_sockfd, &bindAddr, sizeof(bindAddr));
        if (ret < 0) {
            printf("Failed to Bind addr failed, errno=%d.\n", errno);
            return;
        }
        printf("Bind addr succcess.\n");
        g_sockStatus = SOCKET_STATUS_BIND;
    }
}

void ExecuteUdpSetSockMod(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    if (strcmp(argv[1], "multi") == 0) {
        g_udpSockMode = SOCK_MODE_MULIT;
        struct ip_mreq mreq;
        mreq.imr_multiaddr.s_addr = inet_addr(g_hlcConfig->multicastIp);
        int ret = setsockopt(g_sockfd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));
        if (ret != 0) {
            printf("Failed to set sockopt as multicast.");
            return;
        }
    } else if (strcmp(argv[1], "normal") == 0) {
        g_udpSockMode = SOCK_MODE_NORMAL;
    } else {
        printf("Invalid sock mode, \"multi\" or \"normal\" are needed.\n");
        return;
    }

    printf("Set socket mode to \"%s\".\n", argv[1]);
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
        if ((CheckIpport(argv[1], out->localIp, (uint16_t*)&out->localPort, 0) != HLC_OK) || // argv[1]为本地端iip和端口
            (CheckIpport(argv[2], out->remoteIp, (uint16_t*)&out->remotePort, 0) != HLC_OK)) { // argv[2]为对端ip和端口
            return HLC_ERR;
        }
    } else if (argc == ARGS_NUM_5) {
        idx += 1;
        if ((CheckIpport(argv[1], out->remoteIp, (uint16_t*)&out->remotePort, 0) != HLC_OK)) { // argv[1]为远端iip和端口
            return HLC_ERR;
        }
    }

    out->buflen = atoi(argv[idx]);
    out->iops = atoi(argv[idx + 1]); // argv[idx + 1]为iops
    out->times = atoi(argv[idx + 2]); // argv[idx + 2]为times

    return HLC_OK;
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
static RETURN_CODE BindAndConnect(const struct sockaddr_in *bindAddr, const struct sockaddr_in *connectAddr)
{
    // bind
    if (g_sockStatus < SOCKET_STATUS_BIND) {
        int ret = bind(g_sockfd, (const struct sockaddr *)bindAddr, sizeof(struct sockaddr_in));
        if (ret < 0) {
            printf("Failed to Bind addr failed, errno=%d.\n", errno);
            return HLC_ERR;
        }
        printf("Bind addr succcess.\n");
        g_sockStatus = SOCKET_STATUS_BIND;
    }
    // connect
    if (g_sockStatus < SOCKET_STATUS_CONNECTED) {
        if (connect(g_sockfd, (const struct sockaddr *)connectAddr, sizeof(struct sockaddr_in)) < 0) {
            printf("Failed to connect, errno=%d\n", errno);
            return HLC_ERR;
        }
        g_sockStatus = SOCKET_STATUS_CONNECTED;
        printf("Connect succcess.\n");
    }
    return HLC_OK;
}
void UdpDoSend(UdpDataExParam *p)
{
    // 构造数据
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc send buffer failed.\n");
        return;
    }

    for (uint32_t i = 0; i < p->buflen; i++) {
        buffer[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }

    struct sockaddr_in serverAddr;
    ConstructAddr(&serverAddr, p->remoteIp, p->remotePort);
    struct sockaddr_in clientAddr;
    ConstructAddr(&clientAddr, p->localIp, p->localPort);

    RETURN_CODE ret = BindAndConnect(&clientAddr, &serverAddr);
    if (ret != HLC_OK) {
        return;
    }

    // send
    ssize_t sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    struct timespec t;
    for (uint32_t i = 0; i < p->times; i++) {
        // 打点1
        uint64_t startT = LatencyStart();
        ssize_t rc = send(g_sockfd, buffer, p->buflen, 0);
        LatencyEnd(g_sockfd, SEND_LATENCY, startT);
        // 打点2
        if (rc < 0) {
            printf("Send to fd=%d fail, sendIdx=%d, ret=%d, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            sntBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Send to fd=%d, send cnt=%u, sent bytes=%d.\n", g_sockfd, p->times, sntBytes);
    }
}

void UdpDoSendTo(UdpDataExParam *p)
{
    // 构造数据
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc send buffer failed.\n");
        return;
    }

    for (uint32_t i = 0; i < p->buflen; i++) {
        buffer[i] = (uint8_t)(i & MAX_BYTE_NUM);
    }

    // serverAddr
    struct sockaddr_in serverAddr;
    ConstructAddr(&serverAddr, p->remoteIp, p->remotePort);
    struct sockaddr_in clientAddr;
    ConstructAddr(&clientAddr, p->localIp, p->localPort);

    // bind
    int ret = -1;
    if (g_sockStatus < SOCKET_STATUS_BIND) {
        ret = bind(g_sockfd, (const struct sockaddr *)&clientAddr, sizeof(struct sockaddr_in));
        if (ret < 0) {
            printf("Bind client addr failed, errno=%d.\n", errno);
            return;
        }
        printf("Bind client addr succcess.\n");
        g_sockStatus = SOCKET_STATUS_BIND;
    }
    // send
    ssize_t rc = 0;
    ssize_t sntBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    uint64_t startT = 0;
    int isFail = 0;
    struct timespec t;
    for (uint32_t i = 0; i < p->times; i++) {
        // 打点1
        startT = LatencyStart();
        rc = sendto(g_sockfd, buffer, p->buflen, 0, (const struct sockaddr *)&serverAddr, sizeof(struct sockaddr_in));
        LatencyEnd(g_sockfd, SEND_LATENCY, startT);
        // 打点2
        if (rc < 0) {
            printf("Send to fd=%d fail, sendIdx=%d, ret=%d, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            sntBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Send to fd=%d, send cnt=%u, sent bytes=%d.\n", g_sockfd, p->times, sntBytes);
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
    // 构造数据：
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc recv buffer failed.\n");
        return;
    }
    
    struct sockaddr_in serverAddr;
    ConstructAddr(&serverAddr, p->localIp, (uint16_t)p->localPort);
    struct sockaddr_in clientAddr;
    ConstructAddr(&clientAddr, p->remoteIp, (uint16_t)p->remotePort);

    RETURN_CODE ret = BindAndConnect(&serverAddr, &clientAddr);
    if (ret != HLC_OK) {
        return;
    }

    // recv
    ssize_t rcvBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    struct timespec t;
    for (uint32_t i = 0; i < p->times; i++) {
        // 打点1
        uint64_t startT = LatencyStart();
        ssize_t rc = recv(g_sockfd, buffer, p->buflen, 0);
        LatencyEnd(g_sockfd, RECV_LATENCY, startT);
        // 打点2
        if (rc < 0) {
            printf("Recv to fd=%d fail, recvIdx=%d, ret=%d, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else {
            rcvBytes += rc;
        }
        if (i + 1 < p->times) {
            SpinSleep(timeInterval, &t);
        }
    }

    FREE_PTR(buffer);
    if (!isFail) {
        printf("Recv from fd=%d, recv cnt=%u, recv bytes=%d.\n", g_sockfd, p->times, rcvBytes);
    }
}

void UdpDoRecvFrom(UdpDataExParam *p)
{
     // 构造数据：
    uint8_t *buffer = (uint8_t*)calloc(1, p->buflen);
    if (buffer == NULL) {
        printf("Calloc recv buffer failed.\n");
        return;
    }
    struct sockaddr_in clientAddr = {0};
    struct sockaddr_in serverAddr = {0};
    ConstructAddr(&serverAddr, p->localIp, p->localPort);

    int ret = -1;
    // bind
    if (g_sockStatus < SOCKET_STATUS_BIND) {
        ret = bind(g_sockfd, (const struct sockaddr *)&serverAddr, sizeof(struct sockaddr_in));
        if (ret < 0) {
            printf("Bind server addr failed, errno=%d.\n", errno);
            return;
        }
        printf("Bind server addr succcess.\n");
        g_sockStatus = SOCKET_STATUS_BIND;
    }

    // recv
    ssize_t rcvBytes = 0;
    uint64_t timeInterval = p->iops ? SEC_TO_NANOSEC / p->iops : 0;
    int isFail = 0;
    struct timespec t;
    for (uint32_t i = 0; i < p->times; i++) {
        // 打点1
        socklen_t len = sizeof(struct sockaddr_in);
        uint64_t startT = LatencyStart();
        ssize_t rc = recvfrom(g_sockfd, buffer, p->buflen, 0, (struct sockaddr *)&clientAddr, &len);
        LatencyEnd(g_sockfd, RECV_LATENCY, startT);
        // 打点2
        if (rc < 0) {
            printf("Recv to fd=%d fail, recvIdx=%d, ret=%d, errno=%d.\n", g_sockfd, i, rc, errno);
            isFail = 1;
            break;
        } else if (rc > 0) {
            char ipstr[MAX_IP_PORT_STR_LEN];
            printf("Recv from addr:%s:%d\n", inet_ntop(AF_INET,
                &((const struct sockaddr_in *)&clientAddr)->sin_addr, ipstr, MAX_IP_PORT_STR_LEN),
                ntohs(((const struct sockaddr_in *)&clientAddr)->sin_port));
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
        printf("Recv from fd=%d, recv cnt=%u, recv bytes=%d.\n", g_sockfd, p->times, rcvBytes);
    }
}

void *UdpExecuteDataExchange(void *args)
{
    UdpDataExParam *p = (UdpDataExParam*)args;
    switch (p->operation) {
        case UDP_SEND:
            UdpDoSend(p);
            break;
        case SENDTO:
            UdpDoSendTo(p);
            break;
        case UDP_RECV:
            UdpDoRecv(p);
            break;
        case RECVFROM:
            UdpDoRecvFrom(p);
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
    UdpExecuteDataExchange(arg);
    FREE_PTR(arg);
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

    UdpExecuteDataExchange(arg);
    FREE_PTR(arg);
}

void ExecuteUdpRecv(int argc, char *argv[])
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
    arg->operation = UDP_RECV;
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
    UdpExecuteDataExchange(arg);
    FREE_PTR(arg);
}

void ExecuteUdpClose(int argc, char *argv[])
{
    UNREFERENCE_PARAM(argc);
    UNREFERENCE_PARAM(argv);
    close(g_sockfd);
    g_sockfd = -1;
}
static RETURN_CODE IpStr2SockAddr(const char *ipstr, struct sockaddr *addr)
{
    char *copy = strdup(ipstr);
    if (UNLIKELY(!copy)) {
        HLC_LOG_ERROR("Failed to duplicate the string. errno=%d.", errno);
        return HLC_ERR;
    }

    char *colon = strchr(copy, ':');
    if (UNLIKELY(!colon)) {
        HLC_LOG_ERROR("Failed to split ipstr to ipn + port.");
        free(copy);
        copy = NULL;
        return HLC_ERR;
    }

    *colon = '\0';

    const char *ipPart = copy;
    const char *portPart = colon + 1;

    int portNum = atoi(portPart);
    if (UNLIKELY(portNum == 0)) {
        free(copy);
        copy = NULL;
        HLC_LOG_ERROR("Failed to convert str to port num");
        return HLC_ERR;
    }

    struct sockaddr_in *sin = (struct sockaddr_in *)addr;

    sin->sin_port = ntohs((uint16_t)portNum);
    if (inet_pton(AF_INET, ipPart, &sin->sin_addr) != 1) {
        HLC_LOG_ERROR("Failed to conver str to addr");
        free(copy);
        copy = NULL;
        return HLC_ERR;
    }

    free(copy);
    copy = NULL;
    return HLC_OK;
}