/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include "common.h"
#include "log.h"
#include "socket_mgr.h"
#include "shm_mgr.h"
#include "ubr_mgr.h"


int HlcInit(int flag)
{
    if (flag == 1) {
        printf("test\n");
    }
    SyslogInit();
    ShmMgrInit();
    UbrMgrInit();
    SocketMgrInit();
    return HLC_OK;
}

void HlcFini()
{
    SyslogFini();
}

