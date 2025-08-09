/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include "hlcparse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <readline/readline.h>
#include <readline/history.h>
#include <pthread.h>
#include "securec.h"
#include "common.h"
#include "hlc.h"
#include "hlc_config.h"
#include "ubr_trx.h"
#include "ubr_listener.h"
#include "latency_mgr.h"

#define SEC_TO_MICROSEC 1000000

#define MAX_IP_LENGTH 16
#define MAX_PORT_LENGTH 6

#define MAX_ARGS 10
#define ARGS_NUM_2 2
#define ARGS_NUM_3 3
#define ARGS_NUM_5 5

typedef struct {
    const char *name;
    void (*func)(int, char *[]);
    const char *help;
} Command;

typedef enum {
    UBR = 0,
    TCP = 1,
    UDP = 2,
    INVALID = 3,
} CliType;

typedef enum {
    SEND,
    RECV,
    RTTC,
    RTTS
} DATA_OPERATION;

CliType g_cliType = INVALID;
UbrTrx *g_clientTrx = NULL;
UbrTrx *g_serverTrx = NULL;
UbrListener *g_listener = NULL;

static uint32_t g_listenFd = 100;
static uint32_t g_connectFd = 101;
static uint32_t g_acceptFd = 102;

void ExcuteConnect(int argc, char *argv[]);
void ExcuteListen(int argc, char *argv[]);
void ExcuteAccept(int argc, char *argv[]);
void ExcuteClose(int argc, char *argv[]);
void ExcuteSend(int argc, char *argv[]);
void ExcuteRecv(int argc, char *argv[]);
void ExcuteRttc(int argc, char *argv[]);
void ExcuteRtts(int argc, char *argv[]);
void ExcuteTimeout(int argc, char *argv[]);
void ExcuteHelp(int argc, char *argv[]);
void ExcuteExit(int argc, char *argv[]);

Command g_commands[] = {
    {"connect", ExcuteConnect, "connect [client_ip:client_port] [server_ip:server_port]->connectfd"},
    {"listen", ExcuteListen, "listen [server_ip:server_port]->listenfd"},
    {"accept", ExcuteAccept, "accept [listenfd]->acceptfd"},
    {"close", ExcuteClose, "close [connectfd/acceptfd/listenfd]"},
    {"send", ExcuteSend, "send [connectfd/acceptfd] [blocksize] [iops] [times]"},
    {"recv", ExcuteRecv, "recv [connectfd/acceptfd] [buflen] [iops] [times]"},
    {"rttc", ExcuteRttc, "rttc [connectfd/acceptfd] [blocksize] [iops] [times]"},
    {"rtts", ExcuteRtts, "rtts [connectfd/acceptfd] [buflen] [iops] [times]"},
    {"timeout", ExcuteTimeout, "timeout [connect/listen/close/send/recv] [time]"},
    {"help", ExcuteHelp, "print help info"},
    {"exit", NULL, "exit CLI"},
    {NULL, NULL, NULL} // 结束标记
};

int CheckIpport(char *name, char *ip, uint32_t *port)
{
    char *ipStr = strtok(name, ":");
    char *portStr = strtok(NULL, ":");
    if (IsIpv4Str(ipStr) != HLC_OK) {
        return HLC_ERR;
    }
    int portNUM = atoi(portStr);
    if (portNUM < MIN_PORT || portNUM > MAX_PORT) {
        return HLC_ERR;
    }
    int ret = memcpy_s(ip, MAX_IP_LENGTH, ipStr, strlen(ipStr) + 1);
    if (ret != EOK) {
        printf("Ip memcpy failed.\n");
        return HLC_ERR;
    }
    *port = portNUM;
    return HLC_OK;
}

void ExcuteConnect(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Invalid arg num\n");
        return;
    }
    char clientIp[MAX_IP_LENGTH] = {0};
    uint32_t clientPort = 0;
    char serverIp[MAX_IP_LENGTH] = {0};
    uint32_t serverPort = 0;
    if ((CheckIpport(argv[1], clientIp, &clientPort) != HLC_OK) ||
        (CheckIpport(argv[2], serverIp, &serverPort) != HLC_OK)) {  // 索引为2的参数
        printf("Invalid [ip:port] format.\n");
        return;
    }
    // 初始化FdStat
    RETURN_CODE initFdRc = InitFdStats(0); // 当前默认为0
    if (initFdRc != HLC_OK) {
        printf("Init fdstat 0 failed.\n");
        // 不退出
    }

    RETURN_CODE rc = UbrTrxConnect("listenerName", "localName", 0, &g_clientTrx);
    if (rc == HLC_OK) {
        printf("Connect to server [%s:%d] success.\n", serverIp, serverPort);
        printf("Client fd: %d\n", g_connectFd);
    } else {
        printf("Connect to server [%s:%d] failed.\n", serverIp, serverPort);
    }
}

void ExcuteListen(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    char serverIp[MAX_IP_LENGTH] = {0};
    uint32_t serverPort = 0;
    if (CheckIpport(argv[1], serverIp, &serverPort) != HLC_OK) {
        printf("Invalid [ip:port] format\n");
        return;
    }

    RETURN_CODE initFdRc = InitFdStats(0);
    if (initFdRc != HLC_OK) {
        printf("Init fdstat 0 failed.\n");
        // 不退出
    }

    g_listener = UbrListenerCreate("listenerName", 0);
    if (g_listener != NULL) {
        printf("Create listener success.\n");
        printf("Listen fd: %d\n", g_listenFd);
    } else {
        printf("Create listener failed.\n");
    }
}

void ExcuteAccept(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }
    int listenFd = atoi(argv[1]);
    if (listenFd != g_listenFd) {
        printf("Error listen fd.\n");
        return;
    }

    RETURN_CODE initFdRc = InitFdStats(0);
    if (initFdRc != HLC_OK) {
        printf("Init fdstat 0 failed.\n");
        // 不退出
    }

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(g_listener, 0, &g_serverTrx)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
        printf("Server fd: %d\n", g_acceptFd);
    } else {
        printf("Listener accept failed.\n");
    }
}

static void *GetTrxByFd(int fd)
{
    if (fd == g_connectFd) {
        return g_clientTrx;
    } else if (fd == g_acceptFd) {
        return g_serverTrx;
    } else if (fd == g_listenFd) {
        return g_listener;
    }
    return NULL;
}

static void ResetTrxByFd(int fd)
{
    if (fd == g_connectFd) {
        g_clientTrx = NULL;
    } else if (fd == g_acceptFd) {
        g_serverTrx = NULL;
    } else if (fd == g_listenFd) {
        g_listener = NULL;
    }
}

void ExcuteClose(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = atoi(argv[1]);
    void *trx = GetTrxByFd(fd);
    if (trx == NULL) {
        printf("Error fd.\n");
        return;
    }
    int ret = HLC_OK;
    if (fd == g_listenFd) {
        ret = UbrListenerDestroy((UbrListener*)trx);
    } else {
        ret = UbrTrxClose((UbrTrx*)trx);
    }
    ResetTrxByFd(fd);
    if (ret == HLC_OK) {
        printf("Close fd success.\n");
    } else {
        printf("Close fd failed.\n");
    }
}

void SendData(UbrTrx *trx, uint32_t buflen, uint32_t iops, uint32_t times)
{
    uint32_t usleepTime = SEC_TO_MICROSEC / iops;
    char *sendBuf = (char *)calloc(buflen, sizeof(char));
    if (sendBuf == NULL) {
        printf("Apply send memory failed.\n");
        return;
    }

    uint8_t failFlag = 0;
    uint32_t cnt = 0;
    int sendLen = HLC_RETRY;
    for (uint32_t i = 0; i < times; ++i) {
        for (uint32_t j = 0; j < buflen; ++j) { // 未保留'\0'，方便后续一致性校验
            sendBuf[j] = '0' + ((i * buflen + j) % 10);    // 数据构造采用0-9循环构造(对10取余)
        }
        while ((sendLen = UbrTrxSend(trx, sendBuf, buflen)) == HLC_RETRY) {};
        if (sendLen == HLC_ERR) {
            failFlag = 1;
            break;
        }
        ++cnt;
        usleep(usleepTime);
    }
    FREE_PTR(sendBuf);
    if (failFlag) {
        printf("SendIdx: %d, Send failed.\n", cnt);
    } else {
        printf("Send cnt: %d.\n", cnt);
        printf("Send success.\n");
    }
}

static int RecvDataCheck(uint32_t totalRecvLen, char *recvBuf, uint32_t recvLen)
{
    char ch = '0' + (totalRecvLen % 10);    // 数据构造采用0-9循环构造(对10取余)
    for (uint32_t i = 0; i < recvLen; ++i, ch = '0' + (ch - '0' + 1) % 10) {    // 数据构造采用0-9循环构造(对10取余)
        if (recvBuf[i] != ch) {
            printf("Data check error.\n");
            printf("Error data: send ascii=%d, recv ascii=%d, idx=%d\n", ch, recvBuf[i], i);
            printf("Recv total data:\n");
            printf("%s\n", recvBuf);
            printf("Recv len: %d\n", recvLen);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

void RecvData(UbrTrx *trx, uint32_t buflen, uint32_t iops, uint32_t times)
{
    uint32_t usleepTime = SEC_TO_MICROSEC / iops;
    char *recvBuf = (char *)calloc(buflen, sizeof(char));
    if (recvBuf == NULL) {
        printf("Apply recv memory failed.\n");
        return;
    }
    uint8_t failFlag = 0;
    uint32_t cnt = 0;
    int recvLen = HLC_RETRY;
    uint32_t totalRecvLen = 0;
    for (uint32_t i = 0; i < times; ++i) {
        int ret = memset_s(recvBuf, buflen, 0, buflen);
        if (UNLIKELY(ret != EOK)) {
            printf("Recv buf memset failed.\n");
            failFlag = 1;
            break;
        }
        while ((recvLen = UbrTrxRecv(trx, recvBuf, buflen)) == HLC_RETRY) {};
        if (recvLen == HLC_ERR) {
            failFlag = 1;
            break;
        }
        if (RecvDataCheck(totalRecvLen, recvBuf, recvLen) != HLC_OK) {
            failFlag = 1;
            break;
        }
        totalRecvLen += recvLen;
        ++cnt;
        usleep(usleepTime);
    }
    FREE_PTR(recvBuf);
    if (failFlag) {
        printf("RecvIdx: %d, Recv failed.\n", cnt);
    } else {
        printf("Recv cnt: %d.\n", cnt);
        printf("Recv success.\n");
    }
}

static int RttCInit(char **sendBuf, char **recvBuf, uint32_t buflen)
{
    *sendBuf = (char *)calloc(buflen, sizeof(char));
    if (*sendBuf == NULL) {
        printf("Apply send memory failed.\n");
        return HLC_ERR;
    }
    for (uint32_t i = 0; i < buflen - 1; ++i) { // 保留'\0'
        (*sendBuf)[i] = '0' + (i % 10);    // 数据构造采用0-9循环构造(对10取余)
    }

    *recvBuf = (char *)calloc(buflen, sizeof(char));
    if (recvBuf == NULL) {
        printf("Apply recv memory failed.\n");
        return HLC_ERR;
    }

    RETURN_CODE rc = InitFdStats(0);
    if (rc != HLC_OK) {
        printf("Latency init failed.\n");
        return rc;
    }
    return HLC_OK;
}

static int DataCheck(char *sendBuf, uint32_t buflen, char *recvBuf, int recvLen)
{
    for (uint32_t i = 0; i < buflen; ++i) {
        if (sendBuf[i] != recvBuf[i]) {
            printf("Data check error.\n");
            printf("Error data: send ascii=%d, recv ascii=%d, idx=%d\n", sendBuf[i], recvBuf[i], i);
            printf("Send total data:\n");
            printf("%s\n", sendBuf);
            printf("Send buffer len: %d\n", buflen);
            printf("Recv total data:\n");
            printf("%s\n", recvBuf);
            printf("Recv len: %d\n", recvLen);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

void RttC(UbrTrx *trx, uint32_t buflen, uint32_t iops, uint32_t times)
{
    uint32_t usleepTime = SEC_TO_MICROSEC / iops;
    char *sendBuf = NULL;
    char *recvBuf = NULL;
    if (RttCInit(&sendBuf, &recvBuf, buflen) != HLC_OK) {
        return;
    }

    uint8_t failFlag = 0;
    uint32_t cnt = 0;
    int sendLen = HLC_RETRY;
    int recvLen = HLC_RETRY;
    for (uint32_t i = 0; i < times; ++i) {
        int ret = memset_s(recvBuf, buflen, 0, buflen);
        if (UNLIKELY(ret != EOK)) {
            printf("Recv buf memset failed.\n");
            failFlag = 1;
            break;
        }
        uint64_t sendStart = LatencyStart();
        while ((sendLen = UbrTrxSend(trx, sendBuf, buflen)) == HLC_RETRY) {};
        if (UNLIKELY(sendLen == HLC_ERR)) {
            failFlag = 1;
            break;
        }
        LatencyEnd(0, SEND_LATENCY, sendStart);
        uint64_t recvStart = LatencyStart();
        while ((recvLen = UbrTrxRecv(trx, recvBuf, buflen)) == HLC_RETRY) {};
        if (UNLIKELY(recvLen == HLC_ERR)) {
            failFlag = 1;
            break;
        }
        LatencyEnd(0, RECV_LATENCY, recvStart);
        LatencyEnd(0, UBR_RTT_LATENCY, sendStart);

        if (DataCheck(sendBuf, buflen, recvBuf, recvLen) != HLC_OK) {
            failFlag = 1;
            break;
        }
        ++cnt;
        usleep(usleepTime);
    }
    FREE_PTR(sendBuf);
    FREE_PTR(recvBuf);
    if (failFlag) {
        printf("RttcIdx: %d, Rttc failed.\n", cnt);
    } else {
        printf("Rttc cnt: %d.\n", cnt);
        printf("Rttc success.\n");
    }
}

void RttS(UbrTrx *trx, uint32_t buflen, uint32_t iops, uint32_t times)
{
    uint32_t usleepTime = SEC_TO_MICROSEC / iops;
    char *recvBuf = (char *)calloc(buflen, sizeof(char));
    if (recvBuf == NULL) {
        printf("Apply recv memory failed.\n");
        return;
    }

    uint8_t failFlag = 0;
    uint32_t cnt = 0;
    int recvLen = HLC_RETRY;
    int sendLen = HLC_RETRY;
    for (uint32_t i = 0; i < times; ++i) {
        int ret = memset_s(recvBuf, buflen, 0, buflen);
        if (UNLIKELY(ret != EOK)) {
            printf("Recv buf memset failed.\n");
            failFlag = 1;
            break;
        }
        while ((recvLen = UbrTrxRecv(trx, recvBuf, buflen)) == HLC_RETRY) {};
        if (UNLIKELY(recvLen == HLC_ERR)) {
            printf("Rtts recv failed.\n");
            failFlag = 1;
            break;
        }
        while ((sendLen = UbrTrxSend(trx, recvBuf, strlen(recvBuf) + 1)) == HLC_RETRY) {};
        if (UNLIKELY(sendLen != strlen(recvBuf) + 1)) {
            printf("Rtts send failed.\n");
            failFlag = 1;
            break;
        }
        ++cnt;
        usleep(usleepTime);
    }
    FREE_PTR(recvBuf);
    if (failFlag) {
        printf("RttsIdx: %d, Rtts failed.\n", cnt);
    } else {
        printf("Rtts cnt: %d.\n", cnt);
        printf("Rtts success.\n");
    }
}

typedef struct {
    int fd;
    uint32_t buflen;
    uint32_t iops;
    uint32_t times;
    DATA_OPERATION operation;
} ThreadParam;

void *ExcuteDataExchange(void *p)
{
    ThreadParam *param = (ThreadParam *)p;
    int fd = param->fd;
    uint32_t buflen = param->buflen;
    uint32_t iops = param->iops;
    uint32_t times = param->times;
    DATA_OPERATION operation = param->operation;
    if (operation == SEND || operation == RECV) {
        FREE_PTR(param);
    }
    UbrTrx *trx = GetTrxByFd(fd);
    if (trx == NULL) {
        printf("Error fd: %d.\n", fd);
        return NULL;
    }
    switch (operation) {
        case SEND:
            SendData(trx, buflen, iops, times);
            break;
        case RECV:
            RecvData(trx, buflen, iops, times);
            break;
        case RTTC:
            RttC(trx, buflen, iops, times);
            break;
        case RTTS:
            RttS(trx, buflen, iops, times);
            break;
        default:
            printf("Invalid operation type.\n");
            break;
    }
    return NULL;
}

void ExcuteSend(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = atoi(argv[1]);
    uint32_t buflen = atoi(argv[2]);
    uint32_t iops = atoi(argv[3]);
    uint32_t times = atoi(argv[4]);

    pthread_t tid;
    ThreadParam *p = (ThreadParam *)malloc(sizeof(ThreadParam));
    if (p == NULL) {
        printf("Malloc send param failed.\n");
        return;
    }
    p->fd = fd;
    p->buflen = buflen;
    p->iops = iops;
    p->times = times;
    p->operation = SEND;
    pthread_create(&tid, NULL, ExcuteDataExchange, p);
    pthread_detach(tid);
}

void ExcuteRecv(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = atoi(argv[1]);
    uint32_t buflen = atoi(argv[2]);
    uint32_t iops = atoi(argv[3]);
    uint32_t times = atoi(argv[4]);

    pthread_t tid;
    ThreadParam *p = (ThreadParam *)malloc(sizeof(ThreadParam));
    if (p == NULL) {
        printf("Malloc recv param failed.\n");
        return;
    }
    p->fd = fd;
    p->buflen = buflen;
    p->iops = iops;
    p->times = times;
    p->operation = RECV;
    pthread_create(&tid, NULL, ExcuteDataExchange, p);
    pthread_detach(tid);
}

void ExcuteRttc(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = atoi(argv[1]);
    uint32_t buflen = atoi(argv[2]);
    uint32_t iops = atoi(argv[3]);
    uint32_t times = atoi(argv[4]);

    ThreadParam p = {.fd = fd, .buflen = buflen, .iops = iops, .times = times, .operation = RTTC};
    ExcuteDataExchange(&p);
}

void ExcuteRtts(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = atoi(argv[1]);
    uint32_t buflen = atoi(argv[2]);
    uint32_t iops = atoi(argv[3]);
    uint32_t times = atoi(argv[4]);

    ThreadParam p = {.fd = fd, .buflen = buflen, .iops = iops, .times = times, .operation = RTTS};
    ExcuteDataExchange(&p);
}

void ExcuteTimeout(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}

void PrintHelp()
{
    printf("Command List: ubr tcp udp\n");
}

void ExcuteHelp(int argc, char *argv[])
{
    printf("[Command]  [Description]\n");
    for (Command *cmd = g_commands; cmd->name != NULL; cmd++) {
        printf("%s     %s\n", cmd->name, cmd->help);
    }
}

int ParseInput(char *input)
{
    if (input == NULL) {
        return HLC_OK;
    }
    // 移除行尾换行符
    input[strcspn(input, "\n")] = '\0';
    // 跳过前导空白
    while (isspace(*input)) {
        input++;
    }
    if (*input == '\0') {
        return HLC_OK;
    }
    char *args[MAX_ARGS] = {0};
    int argc = 0;
    // 分割命令行参数
    char *token = strtok(input, " ");
    while (token != NULL && argc < MAX_ARGS - 1) {
        args[argc++] = token;
        token = strtok(NULL, " ");
    }
    // 查找并执行命令
    for (Command *cmd = g_commands; cmd->name != NULL; cmd++) {
        if (strcmp(args[0], cmd->name) == 0) {
            if (cmd->func == NULL) {
                return HLC_ERR;
            }
            cmd->func(argc, args);
            return HLC_OK;
        }
    }
    printf("Command not found, input 'help' for more infomation\n");
    return HLC_OK;
}

void EnterCli(char *title)
{
    char *input = NULL;
    while (1) {
        input = readline(title);
        if (!input) {
            printf("hlcperf exit.\n");
            break;
        }
        if (strlen(input) > 0) {
            add_history(input);
            int ret = ParseInput(input);
            if (ret != HLC_OK) {
                break;
            }
        }
        free(input);
    }
}

int ParseArgument(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        return HLC_ERR;
    }
    if (!strcmp(argv[1], "ubr")) {
        EnterCli("ubr>");
        g_cliType = UBR;
        return HLC_OK;
    }
    if (!strcmp(argv[1], "tcp")) {
        g_cliType = TCP;
        EnterCli("tcp>");
        return HLC_OK;
    }
    if (!strcmp(argv[1], "udp")) {
        g_cliType = UDP;
        EnterCli("udp>");
        return HLC_OK;
    }
    return HLC_ERR;
}