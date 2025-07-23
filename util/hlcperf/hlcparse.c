/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include "hlcparse.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "common.h"
#include "hlc.h"
#include "hlc_config.h"

#define BASE_CMD_NUM 2
#define MAX_INPUT_LENGTH 256
#define MAX_ARGS 10

typedef struct {
    const char *name;
    void (*func)(int, char *[]);
    const char *help;
} Command;

void ExcuteConnect(int argc, char *argv[]);
void ExcuteListen(int argc, char *argv[]);
void ExcuteAccept(int argc, char *argv[]);
void ExcuteClose(int argc, char *argv[]);
void ExcuteSend(int argc, char *argv[]);
void ExcuteRecv(int argc, char *argv[]);
void ExcuteRttc(int argc, char *argv[]);
void ExcuteRtts(int argc, char *argv[]);
void ExcuteTimeout(int argc, char *argv[]);
void ExcuteExit(int argc, char *argv[]);

Command g_commands[] = {
    {"connect", ExcuteConnect, "connect [client_ip:client_port] [server_ip:server_port]->fd"},
    {"listen", ExcuteListen, "listen [server_ip:server_port]->listenfd"},
    {"accept", ExcuteAccept, "accept [listenfd]->fd"},
    {"close", ExcuteClose, "close [fd]"},
    {"send", ExcuteSend, "send [fd] [blocksize] [iops] [times]"},
    {"recv", ExcuteRecv, "recv [fd] [blocksize] [iops] [times]"},
    {"rttc", ExcuteRttc, "rttc [fd] [blocksize] [iops] [times]"},
    {"rtts", ExcuteRtts, "rtts [fd] [blocksize] [iops] [times]"},
    {"timeout", ExcuteTimeout, "timeout [connect/listen/close/send/recv] [time]"},
    {"exit", NULL, "exit CLI"},
    {NULL, NULL, NULL} // 结束标记
};

int CheckIpport(char *name)
{
    char *ipPort = strdup(name);
    char *ip = strtok(ipPort, ":");
    char *port = strtok(NULL, ":");
    if (IsIpv4Str(ip)) {
        return HLC_ERR;
    }
    int portNUM = atoi(port);
    if (portNUM < MIN_PORT || portNUM > MAX_PORT) {
        return HLC_ERR;
    }
    return HLC_OK;
}

void ExcuteConnect(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}

void ExcuteListen(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}

void ExcuteAccept(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}

void ExcuteClose(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}

void ExcuteSend(int argc, char *argv[])
{
    printf("Not Support Yet\n");
}

void ExcuteRecv(int argc, char *argv[])
{
    printf("Not Support Yet\n");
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
    PrintHelp();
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
        EnterCli("UBR");
        return HLC_OK;
    }
    if (!strcmp(argv[1], "tcp")) {
        EnterCli("TCP");
        return HLC_OK;
    }
    if (!strcmp(argv[1], "udp")) {
        EnterCli("UDP");
        return HLC_OK;
    }
    return HLC_ERR;
}