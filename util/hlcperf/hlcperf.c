/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include "hlcperf.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "common.h"
#include "hlc.h"

#define SECONDARG 2
#define THIRDARG 3
#define ARGNUM4 4
#define ARGNUM7 7

void PrintHelp()
{
    printf("[Commamd]                                                        [Description]\n");
    printf("help                                                             print help Infomation\n");
    printf("hlcinit                                                          init hydra light core(temporary)\n");
    printf("ubr [connect/listen/close] [ip:port]                             connect to/listen to/close ip:port with "
        "ubring\n");
    printf("ubr [send/recv] [ip:port] [blocksize] [iops] [time]              send/recv data with ubring\n");
    printf("tcp [connect/listen/close] [ip:port]                             connect to/listen to/close ip:port with "
        "tcp\n");
    printf("tcp [send/recv] [ip:port] [blocksize] [iops] [time]              send/recv data with tcp\n");
    printf("udp [send/recv] [ip:port] [blocksize] [iops] [time]              send/recv data with udp\n");
    printf("udpmulti recv [ip:port] [blocksize] [iops] [time]                recv data with udp multicast\n");
#ifndef POC
    printf("timeout [connect/close/send/recv] [time]                         inject timeout at specified stage\n");
#endif
}

int CheckIpport(char *name)
{
    return HLC_OK;
}

int CheckArgc(int argc, int expect)
{
    if (argc < expect) {
        return HLC_ERR;
    }
    if (argc > expect) {
        printf("Too much argument");
    }
    return HLC_OK;
}

int ParseUbrArg(int argc, char *argv[])
{
    if (!strcmp(argv[SECONDARG], "connect") || !strcmp(argv[SECONDARG], "listen") ||
        !strcmp(argv[SECONDARG], "close")) {
        if (CheckArgc(argc, ARGNUM4) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
    }
    if (!strcmp(argv[SECONDARG], "send") || !strcmp(argv[SECONDARG], "recv")) {
        if (CheckArgc(argc, ARGNUM7) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
    }
    return HLC_ERR;
}

int ParseTcpArg(int argc, char *argv[])
{
    if (!strcmp(argv[SECONDARG], "connect") || !strcmp(argv[SECONDARG], "listen") ||
        !strcmp(argv[SECONDARG], "close")) {
        if (CheckArgc(argc, ARGNUM4) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
    }
    if (!strcmp(argv[SECONDARG], "send") || !strcmp(argv[SECONDARG], "recv")) {
        if (CheckArgc(argc, ARGNUM7) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
    }
    return HLC_ERR;
}

int ParseArgument(int argc, char *argv[])
{
    if (argc == 1) {
        PrintHelp();
        return HLC_OK;
    }
    if (!strcmp(argv[1], "hlcinit")) {
        int argcExpert = 2;
        CheckArgc(argc, argcExpert);
        return HLC_OK;
    }
    int moreArgc = 3;
    if (argc < moreArgc) {
        return HLC_ERR;
    }
    if (!strcmp(argv[1], "ubr")) {
        return ParseUbrArg(argc, argv);
    }
    if (!strcmp(argv[1], "tcp")) {
        return ParseTcpArg(argc, argv);
    }
    if (!strcmp(argv[1], "udp")) {
        if (!strcmp(argv[SECONDARG], "send") || !strcmp(argv[SECONDARG], "recv")) {
            if (CheckArgc(argc, ARGNUM7) || CheckIpport(argv[THIRDARG])) {
                return HLC_ERR;
            }
        }
    }
    if (!strcmp(argv[1], "udpmulti") && !strcmp(argv[1], "recv")) {
        if (CheckArgc(argc, ARGNUM7) || CheckIpport(argv[THIRDARG])) {
            return HLC_ERR;
        }
    }
    return HLC_ERR;
}

int main(int argc, char *argv[])
{
    int ret = ParseArgument(argc, argv);
    if (ret == HLC_ERR) {
        PrintHelp();
        return HLC_ERR;
    }
    return HLC_OK;
}