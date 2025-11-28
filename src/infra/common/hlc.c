/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <sysexits.h>
#include <pthread.h>
#include <stdbool.h>
#include "common.h"
#include "log.h"
#include "socket_mgr.h"
#include "shm_mgr.h"
#include "latency_mgr.h"
#include "ubr_mgr.h"
#include "timer_mgr.h"
#include "port_map_op.h"
#include "hlc_config.h"
#include "statistics.h"
#include "sock_unix.h"
#include "hlc_startup.h"
#include "hlc.h"

static __attribute__((constructor(101))) void HlcStartup(void); // 101为用户态进程最高优先级

typedef struct {
    RETURN_CODE (* init)(void);
    void (* fini)(void); // 当前不是所有step都需要finish操作，所以注册时候通过NULL表示无需fini
    const char *stepName; // 当前处理的流程名称
} HlcFunc;

/* 当前系统初始化、退出时，会按照g_hlcFunc的注册流程顺序遍历完成
    请注意后续注册流程与前后继流程的配合关系 */
HlcFunc g_hlcFunc[] = {
#define HLC_INIT_ITEM(label, initFn, finiFn, name) {initFn, finiFn, name}
#include "hlc_startup_order.h.tmpl"
#undef HLC_INIT_ITEM
};

HLC_INIT_LEVEL g_hlcInitLevel = HLC_INIT_NONE;
bool g_isHlcInitFailed = false; // 由于hlcInit已加互斥锁，此处无需volatile
pthread_mutex_t g_hlcInitLock = PTHREAD_MUTEX_INITIALIZER;

int HlcInit(void)
{
    LOCK_GUARD(g_hlcInitLock);

    if (g_hlcInitLevel >= HLC_INIT_ALL) {
        HLC_LOG_INFO("Hlc has been inited.");
        return HLC_OK;
    }

    if (g_isHlcInitFailed) {
        HLC_LOG_ERROR("Hlc init has been failed.");
        return HLC_ERR;
    }

    for (; g_hlcInitLevel < HLC_INIT_ALL; g_hlcInitLevel++) {
        int32_t step = (int32_t)g_hlcInitLevel;
        RETURN_CODE initRet = g_hlcFunc[step].init();
        if (initRet == HLC_OK) {
            continue;
        }
        g_isHlcInitFailed = true; // 初始化失败
        HLC_LOG_ERROR("[%s] %s init fail, step : %d, Errcode : %d.",
            __func__, g_hlcFunc[step].stepName, step, initRet);
        // 防止rollback初始化为超大值
        if (step == 0) {
            return HLC_ERR;
        }
        for (int32_t rollback = step - 1; rollback >= 0; rollback--, g_hlcInitLevel--) {
            void (* fini)(void) = g_hlcFunc[rollback].fini;
            // 当前不是所有step都需要finish操作，所以注册时候通过NULL表示无需fini
            if (fini == NULL) {
                continue;
            }
            fini();
            HLC_LOG_ERROR("[%s] %s Rollback  %d done.", __func__, g_hlcFunc[rollback].stepName, rollback);
        }
        return HLC_ERR;
    }
    HLC_LOG_INFO("This is a info log for test.");
    HLC_LOG_WARN("This is a warn log for test.");
    HLC_LOG_ERROR("This is a error log for test.");
    g_isHlcInitFailed = false; // 初始化成功
    return HLC_OK;
}

void HlcFini(void)
{
    if (g_hlcInitLevel <= HLC_INIT_NONE) {
        HLC_LOG_INFO("Hlc has been de-inited.");
        return;
    }

    int32_t step;
    size_t numSteps = sizeof(g_hlcFunc) / sizeof(HlcFunc);
    for (step = (int32_t)numSteps - 1; step >= 0; step--) {
        g_hlcInitLevel--;
        void (* fini)(void) = g_hlcFunc[step].fini;
        if (fini == NULL) {
            continue;
        }
        fini();
        HLC_LOG_ERROR("[%s] %s Fini  %d done.", __func__, g_hlcFunc[step].stepName, step);
    }

    g_hlcInitLevel = HLC_INIT_NONE;
}

void HlcStartup(void)
{
    RETURN_CODE ret = HlcInit();
    if (ret != HLC_OK) {
        fprintf(stderr, "Load libhlc.so failed.\n"); // 此时日志不可用，输出到标准错误
        exit(EXIT_FAILURE); // 由于初始化失败异常退出
    }

    HLC_LOG_INFO("libhlc.so init success.");
}