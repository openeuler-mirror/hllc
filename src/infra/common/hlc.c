/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include "common.h"
#include "log.h"
#include "socket_mgr.h"
#include "shm_mgr.h"
#include "latency_mgr.h"
#include "ubr_mgr.h"
#include "timer_mgr.h"
#include "hlc_config.h"
#include "statistics.h"
#include "hlc.h"
#define MODULES_NUM 10

static void(*g_destroyStack[MODULES_NUM])(void) = {0};
static int8_t g_destroyStackSize = 0;
int HlcInit()
{
    if (HlcLogInit() != HLC_OK) {
        HLC_SYS_LOG_ERROR("Hlc log init failed.");
        return HLC_ERR;
    }
    g_destroyStack[g_destroyStackSize++] = HlcLogFini;

    if (HlcConfigInit(HLC_CONFIG_PATH) != HLC_OK) {
        HLC_LOG_ERROR("Hlc config init failed.");
        HlcFini();
        return HLC_ERR;
    }
    g_destroyStack[g_destroyStackSize++] = HlcConfigFini;
    HLC_LOG_INFO("HLC config init success");
    
    if (LatencyInit() != HLC_OK) {
        HLC_LOG_ERROR("HLC latency init failed.");
        HlcFini();
        return HLC_ERR;
    }
    g_destroyStack[g_destroyStackSize++] = LatencyDestroy;

    SetLogLevel((HlcLogLevel)g_hlcConfig->hlcLogLevel); // 设置Hlc日志等级

    int ret = TimerInit();
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Failed to init timer module. ret=%d", ret);
        HlcFini();
        return HLC_ERR;
    }

    if (HlcStatInit() != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        HLC_LOG_ERROR("Hlc stat module init failed.");
    }

    ret = ShmMgrInit();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to init shm module, ret=%d", ret);
        HlcFini();
        return HLC_ERR;
    }

    ret = UbrMgrInit();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Ubr manager init failed.");
        HlcFini();
        return HLC_ERR;
    }
    g_destroyStack[g_destroyStackSize++] = UbrMgrFini;

    SocketMgrInit();

    return HLC_OK;
}

void HlcFini()
{
    while (--g_destroyStackSize >= 0) {
        g_destroyStack[g_destroyStackSize]();
        g_destroyStack[g_destroyStackSize] = NULL;
    }
    g_destroyStackSize = 0;
}
