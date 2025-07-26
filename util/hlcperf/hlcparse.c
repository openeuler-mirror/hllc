
/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#include "hlcparse.h"
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "hlc.h"
#include "hlc_config.h"
#include "ubr_trx.h"
#include "ubr_listener.h"
#define BASE_CMD_NUM 2
#define MAX_INPUT_LENGTH 256
#define MAX_ARGS 10
#define CONNECT_ARG_NUM 3
#define LISTEN_ARG_NUM 2
#define ACCEPT_ARG_NUM 2
#define SEND_ARG_NUM 5
#define RECV_ARG_NUM 5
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
} DATA_OPERATION;
CliType g_cliType = INVALID;
UbrTrx *g_clientTrx = NULL;
UbrTrx *g_serverTrx = NULL;
UbrListener *g_listener = NULL;
static unsigned int g_listenFd = 0;
static unsigned int g_connectFd = 0;
static unsigned int g_acceptFd = 0;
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
    {"close", ExcuteClose, "close [fd]"},
    {"send", ExcuteSend, "send [connectfd/listenfd] [blocksize] [iops] [times]"},
    {"recv", ExcuteRecv, "recv [connectfd/listenfd] [blocksize] [iops] [times]"},
    {"rttc", ExcuteRttc, "rttc [connectfd/listenfd] [blocksize] [iops] [times]"},
    {"rtts", ExcuteRtts, "rtts [connectfd/listenfd] [blocksize] [iops] [times]"},
    {"timeout", ExcuteTimeout, "timeout [connect/listen/close/send/recv] [time]"},
    {"help", ExcuteHelp, "print help info"},
    {"exit", NULL, "exit CLI"},
    {NULL, NULL, NULL} // 结束标记
};
int CheckIpport(char *name, char **ip, unsigned int *port)
{
    char *ipPort = strdup(name);
    char *ipStr = strtok(ipPort, ":");
    char *portStr = strtok(NULL, ":");
    if (IsIpv4Str(ipStr)) {
        return HLC_ERR;
    }
    int portNUM = atoi(portStr);
    if (portNUM < MIN_PORT || portNUM > MAX_PORT) {
        return HLC_ERR;
    }
    *ip = ipStr;
    *port = portNUM;
    return HLC_OK;
}
void ExcuteConnect(int argc, char *argv[])
{
    if (argc != CONNECT_ARG_NUM) {
        printf("Invalid arg num\n");
        return;
    }
    char *clientIp = NULL;
    unsigned int clientPort = 0;
    char *serverIp = NULL;
    unsigned int serverPort = 0;
    if ((CheckIpport(argv[1], &clientIp, &clientPort) != HLC_OK) ||
        (CheckIpport(argv[2], &serverIp, &serverPort) != HLC_OK)) {
        printf("Invalid [ip:port] format\n");
        return;
    }
    RETURN_CODE rc = UbrTrxConnect("listenerName", "localName", &g_clientTrx);
    if (rc == HLC_OK) {
        printf("connect to server [%s:%s] success!\n", serverIp, serverPort);
        printf("connectfd:%d\n", g_connectFd);
    } else {
        printf("connect to server [%s:%s] failed!\n", serverIp, serverPort);
    }
}
void ExcuteListen(int argc, char *argv[])
{
    if (argc != LISTEN_ARG_NUM) {
        printf("Invalid arg num\n");
        return;
    }
    char *serverIp = NULL;
    unsigned int serverPort = 0;
    if (CheckIpport(argv[1], &serverIp, &serverPort) != HLC_OK) {
        printf("Invalid [ip:port] format\n");
        return;
    }
    g_listener = UbrListenerCreate(SERVER_LISTENER_NAME);
    if (g_listener != NULL) {
        printf("create listener success!\n");
        printf("listenfd:%d\n", g_listenFd);
    } else {
        printf("create listener failed!\n");
    }
}
void ExcuteAccept(int argc, char *argv[])
{
    if (argc != ACCEPT_ARG_NUM) {
        printf("Invalid arg num\n");
        return;
    }
    int listenFd = atoi(argv[1]);
    if (listenFd != g_listenFd) {
        printf("error listenFd!");
        return;
    }
    RETURN_CODE rc = UbrListenerAccept(g_listener, &g_serverTrx);
    if (rc == HLC_OK) {
        printf("Accept success\n");
        printf("acceptfd:%d\n", g_acceptFd);
    } else {
        printf("Accept failed\n");
    }
}
void ExcuteClose(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}
void PerformDataOperation(UbrTrx *trx, unsigned int iops, DATA_OPERATION operation)
{
    int sendLen = 0;
    char *sendBuf = "TEST_UBR_CONNECT test";
    int recvLen = 0;
    char recvBuf[1024];
    switch (operation) {
        case SEND:
            sendLen = UbrTrxSend(trx, sendBuf, strlen(sendBuf) + 1);
            if (sendLen != strlen(sendBuf) + 1) {
                printf("Send failed.\n");
            } else {
                printf("Send success.\n");
            }
            break;
        case RECV:
            recvLen = UbrTrxRecv(trx, recvBuf, 1024);
            if (recvLen == -1) {
                printf("Recv failed.\n");
            } else {
                printf("Recv success.\n");
            }
        default:
            printf("Invalid operation type.\n");
            break;
    }
}
UbrTrx* GetTrxFd(int fd)
{
    if (fd = g_connectFd) {
        return g_clientTrx;
    } else if (fd = g_acceptFd) {
        return g_serverTrx;
    } else {
        printf("error fd!\n");
        return NULL;
    }
}
void ExcuteDataExchange(int argc, char *argv[], DATA_OPERATION operation)
{
    int fd = atoi(argv[1]);
    unsigned int blocksize = atoi(argv[2]);
    unsigned int iops = atoi(argv[3]);
    UbrTrx *trx = GetTrxFd(fd);
    if (trx != NULL) {
        PerformDataOperation(trx, iops, operation);
    }
}
void ExcuteSend(int argc, char *argv[])
{
    if (argc != SEND_ARG_NUM) {
        printf("Invalid arg num\n");
        return;
    }
    ExcuteDataExchange(argc, argv, SEND);
}
void ExcuteRecv(int argc, char *argv[])
{
    if (argc != RECV_ARG_NUM) {
        printf("Invalid arg num\n");
        return;
    }
    ExcuteDataExchange(argc, argv, RECV);
}
void ExcuteRttc(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}
void ExcuteRtts(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}
void ExcuteTimeout(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}
void PrintHelp()
{
    printf("Command List: init ubr tcp udp\n");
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
    char input[MAX_INPUT_LENGTH];
    while (1) {
        printf("%s>", title);
        if (fgets(input, MAX_INPUT_LENGTH, stdin) == NULL) {
            break; // 处理EOF (Ctrl+D)
        }
        int ret = ParseInput(input);
        if (ret != HLC_OK) {
            break;
        }
    }
}
int ParseArgument(int argc, char *argv[])
{
    if (argc != BASE_CMD_NUM) {
        return HLC_ERR;
    }
    if (!strcmp(argv[1], "init")) {
        int ret = HlcInit();
        if (ret != HLC_OK) {
            printf("HlcInit failed.\n");
        } else {
            printf("HlcInit success.\n");
        }
        return HLC_OK;
    }
    if (!strcmp(argv[1], "ubr")) {
        EnterCli("ubr");
        g_cliType = UBR;
        return HLC_OK;
    }
    if (!strcmp(argv[1], "tcp")) {
        g_cliType = TCP;
        EnterCli("tcp");
        return HLC_OK;
    }
    if (!strcmp(argv[1], "udp")) {
        g_cliType = UDP;
        EnterCli("udp");
        return HLC_OK;
    }
    return HLC_ERR;
}


