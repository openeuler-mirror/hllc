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
#include "hlc_config.h"

int HlcInit()
{
    if (HlcLogInit() != HLC_OK) {
        HLC_SYS_LOG_ERROR("Hlc log init failed.");
        return HLC_ERR;
    }

    if (HlcConfigInit(HLC_CONFIG_PATH) != HLC_OK) {
        HLC_LOG_ERROR("Hlc config init failed.");
        HlcLogFini();
        return HLC_ERR;
    }
    HLC_LOG_INFO("HLC config init success");
    SetLogLevel((HlcLogLevel)g_hlcConfig->hlcLogLevel); // 设置Hlc日志等级

    int ret = TimerInit();
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Failed to init timer module. ret=%d", ret);
        HlcConfigFini();
        HlcLogFini();
        return HLC_ERR;
    }

    ret = ShmMgrInit();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to init shm module, ret=%d", ret);
        // 添加Timer模块去初始化
        HlcConfigFini();
        HlcLogFini();
        return HLC_ERR;
    }
    ret = UbrMgrInit();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Ubr manager init failed.");
        // 添加Timer模块去初始化
        HlcConfigFini();
        HlcLogFini();
        return HLC_ERR;
    }

    SocketMgrInit();

    return HLC_OK;
}

void HlcFini()
{
    UbrMgrFini();
    HlcLogFini();
}

