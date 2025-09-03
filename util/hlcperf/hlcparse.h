/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Timer Manager 头文件
* Created: 2025/07/10
 */

#ifndef HLC_PARSE_H_
#define HLC_PARSE_H_

#include <stdint.h>
#include <stdatomic.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name;
    void (*func)(int, char *[]);
    const char *help;
} Command;

typedef enum {
    SEND,
    RECV,
    RTTC,
    RTTS
} DATA_OPERATION;

#define MAIN_READ 0
#define EPOLL_READ 1
#define SELECT_READ 2

#define MIN_IP_PORT_LENGTH 32
#define MAX_IP_LENGTH 16
#define MAX_PORT_LENGTH 6
#define SEC_TO_MICROSEC 1000000
#define SEC_TO_NANOSEC 1000000000
#define ARGS_NUM_2 2
#define ARGS_NUM_3 3
#define ARGS_NUM_4 4
#define ARGS_NUM_5 5
#define ARGS_NUM_6 6

#define MAX_ARGS 10
#define MAX_FD 1024

void PrintHelp();
int CheckIpport(char *name, char *ip, uint16_t *port, int isCheckUbr);
int CheckArgc(int argc, int expect);
void AttachUbrCommand(Command **out);
void AttachTcpCommand(Command **out);
void AttachUdpCommand(Command **out);
int ParseArgument(int argc, char *argv[]);
int ParseInput(char *input);
void MuxerCommFdProcess(char *input);

extern Command *g_commands;
extern atomic_int g_readlineType;
#ifdef __cplusplus
}
#endif
#endif