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

#define SECONDARG 2
#define THIRDARG 3
#define ARGNUM2 2
#define ARGNUM4 4
#define ARGNUM7 7

void PrintHelp()
{
    printf("[Commamd]                                                        [Description]\n");
    printf("help                                                             print help Infomation\n");
    printf("init                                                             init hydra light core(temporary)\n");
    printf("ubr [connect/listen/close] [ip:port]                             connect to/listen to/close ip:port with "
        "ubring\n");
    printf("ubr [send/recv/reply] [ip:port] [blocksize] [iops] [time]        send/recv/reply data with ubring\n");
    printf("tcp [connect/listen/close] [ip:port]                             connect to/listen to/close ip:port with "
        "tcp\n");
    printf("tcp [send/recv/reply] [ip:port] [blocksize] [iops] [time]        send/recv/reply data with tcp\n");
    printf("udp [send/recv/reply] [ip:port] [blocksize] [iops] [time]        send/recv/reply data with udp\n");
    printf("udp multirecv [ip:port] [blocksize] [iops] [time]                recv data with udp multicast\n");
#ifndef POC
    printf("timeout [connect/listen/close/send/recv] [time]                  inject timeout at specified stage\n");
#endif
}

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

int CheckArgc(int argc, int expect)
{
    if (argc < expect) {
        return HLC_ERR;
    }
    if (argc > expect) {
        printf("Too much argument\n");
    }
    return HLC_OK;
}

int ParseUbrArg(int argc, char *argv[])
{
    if (argc < ARGNUM4) {
        return HLC_ERR;
    }
    if (!strcmp(argv[SECONDARG], "connect") || !strcmp(argv[SECONDARG], "listen") ||
        !strcmp(argv[SECONDARG], "close")) {
        if (CheckArgc(argc, ARGNUM4) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
        printf("Not Support Yet\n");
        return HLC_OK;
    }
    if (!strcmp(argv[SECONDARG], "send") || !strcmp(argv[SECONDARG], "recv") || !strcmp(argv[SECONDARG], "reply")) {
        if (CheckArgc(argc, ARGNUM7) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
        printf("Not Support Yet\n");
        return HLC_OK;
    }
    return HLC_ERR;
}

int ParseTcpArg(int argc, char *argv[])
{
    if (argc < ARGNUM4) {
        return HLC_ERR;
    }
    if (!strcmp(argv[SECONDARG], "connect") || !strcmp(argv[SECONDARG], "listen") ||
        !strcmp(argv[SECONDARG], "close")) {
        if (CheckArgc(argc, ARGNUM4) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
        printf("Not Support Yet\n");
        return HLC_OK;
    }
    if (!strcmp(argv[SECONDARG], "send") || !strcmp(argv[SECONDARG], "recv") || !strcmp(argv[SECONDARG], "reply")) {
        if (CheckArgc(argc, ARGNUM7) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
        printf("Not Support Yet\n");
        return HLC_OK;
    }
    return HLC_ERR;
}

int ParseUdpArg(int argc, char *argv[])
{
    if (argc < ARGNUM7) {
        return HLC_ERR;
    }
    if (!strcmp(argv[SECONDARG], "send") || !strcmp(argv[SECONDARG], "recv") || !strcmp(argv[SECONDARG], "reply") ||
        !strcmp(argv[SECONDARG], "multirecv")) {
        if (CheckArgc(argc, ARGNUM7) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
        printf("Not Support Yet\n");
        return HLC_OK;
    }
    return HLC_ERR;
}

int ParseTimeOutArg(int argc, char *argv[])
{
    if (argc < ARGNUM4) {
        return HLC_ERR;
    }
    if (!strcmp(argv[SECONDARG], "connect") || !strcmp(argv[SECONDARG], "listen") ||
        !strcmp(argv[SECONDARG], "close") || !strcmp(argv[SECONDARG], "send") || !strcmp(argv[SECONDARG], "recv")) {
        if (CheckArgc(argc, ARGNUM4)) {
            return HLC_ERR;
        }
        printf("Not Support Yet\n");
        return HLC_OK;
    }
    return HLC_ERR;
}

int ParseArgument(int argc, char *argv[])
{
    if (argc <= 1) {
        return HLC_ERR;
    }
    if (!strcmp(argv[1], "init")) {
        if (CheckArgc(argc, ARGNUM2)) {
            return HLC_ERR;
        }
        int ret = HlcInit();
        if (ret != HLC_OK) {
            printf("HlcInit failed.\n");
        } else {
            printf("HlcInit success.\n");
        }
        return HLC_OK;
    }
    if (!strcmp(argv[1], "ubr")) {
        return ParseUbrArg(argc, argv);
    }
    if (!strcmp(argv[1], "tcp")) {
        return ParseTcpArg(argc, argv);
    }
    if (!strcmp(argv[1], "udp")) {
        return ParseUdpArg(argc, argv);
    }
#ifndef POC
    if (!strcmp(argv[1], "timeout")) {
        return ParseTimeOutArg(argc, argv);
    }
#endif
    return HLC_ERR;
}