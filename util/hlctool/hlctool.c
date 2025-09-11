/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <signal.h>
#include "common.h"
#include "hlc.h"
#include "validation_utils.h"

#define PING_ARGC 3
#define IP_ARG 2

void PrintHelp()
{
    printf("Command List:\n");
    printf("ping [ip]\n");
    printf("pong [ip]\n");
}

int HlcPing()
{
    return HLC_OK;
}

int HlcPong()
{
    return HLC_OK;
}

void HlcSignalHandler(int signum)
{
    return;
}

int InitSignal()
{
    if (signal(SIGTERM, HlcSignalHandler) == SIG_ERR) {
        printf("Failed to caught signal SIGTERM.\n");
        return HLC_ERR;
    }
    if (signal(SIGINT, HlcSignalHandler) == SIG_ERR) {
        printf("Failed to caught signal SIGINT.\n");
        return HLC_ERR;
    }
    return HLC_OK;
}

int main(int argc, char *argv[])
{
    if (argc != PING_ARGC) {
        PrintHelp();
        return HLC_ERR;
    }

    int ret = InitSignal();
    if (ret != HLC_OK) {
        return HLC_ERR;
    }

    if (strcmp(argv[1], "ping") == 0) {
        if (IsIpv4Str(argv[IP_ARG])) {
            printf("Invalid ip\n");
            return HLC_ERR;
        }
        ret = HlcPing();
        if (ret != HLC_OK) {
            printf("ping error.\n");
            return HLC_ERR;
        }
    } else if (strcmp(argv[1], "pong") == 0) {
        if (IsIpv4Str(argv[IP_ARG])) {
            printf("Invalid ip\n");
            return HLC_ERR;
        }
        ret = HlcPong();
        if (ret != HLC_OK) {
            printf("pong error.\n");
            return HLC_ERR;
        }
    } else {
        PrintHelp();
        return HLC_ERR;
    }
    return HLC_OK;
}