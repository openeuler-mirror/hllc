/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "hlcparse.h"
#include "common.h"
#include "hlc.h"

int main(int argc, char *argv[])
{
    int ret = HlcInit();
    if (ret != HLC_OK) {
        printf("HlcInit failed.\n");
        return HLC_ERR;
    } else {
        printf("HlcInit success.\n");
        printf("Current PID=%d\n", getpid());
    }
    ret = ParseArgument(argc, argv);
    if (ret == HLC_ERR) {
        PrintHelp();
        return HLC_ERR;
    }
    return HLC_OK;
}