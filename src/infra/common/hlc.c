/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include "common.h"
#include "log.h"
#include "socket_mgr.h"
#include "shm_mgr.h"
#include "ubr_mgr.h"
#include "timer_mgr.h"

int HlcInit()
{
    SyslogInit();

    int ret = TimerInit();
    if (UNLIKELY(ret != HLC_OK)) {
        fprintf(stderr, "Failed to init timer module. ret(%d)\n", ret);
        return HLC_ERR;
    }
    ShmMgrInit();
    UbrMgrInit();
    SocketMgrInit();

    return HLC_OK;
}

void HlcFini()
{
    SyslogFini();
}

