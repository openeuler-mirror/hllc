/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <sysexits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <errno.h>
#include "common.h"
#include "hlc_runtime.h"
#include "log.h"
#include "socket_mgr.h"
#include "shm_mgr.h"
#include "latency_mgr.h"
#include "ubr_mgr.h"
#include "timer_mgr.h"
#include "hlc_config.h"
#include "statistics.h"
#include "sock_unix.h"
#include "sock_dispatcher.h"
#include "hlc_startup.h"
#include "hlc.h"
#include "dump_mgr.h"


/* HLC 生命周期接入层：诊断初始化失败（DUMP_ERROR）仅禁用诊断并告警，
 * 不将 DUMP_ERROR 作为整个 HLC 启动失败向上传播（hlc_dump_design V1.1）。 */
static RETURN_CODE DumpInitStep(void)
{
    DumpRetCode ret = DumpInit();
    if (ret != DUMP_OK) {
        HLC_LOG_WARN("Dump init not ok(ret=%d), diagnosis stays disabled, HLC continues.", (int)ret);
    }
    return HLC_OK;
}

#define HLC_FINI_WAIT_TIMEOUT_SEC 5


typedef struct {
    RETURN_CODE (* init)(void);
    void (* fini)(void); // 当前不是所有step都需要finish操作，所以注册时候通过NULL表示无需fini
    const char *stepName; // 当前处理的流程名称
} HlcFunc;

static RETURN_CODE HlcAtexitRegister(void)
{
    int ret = atexit(HlcFini);
    if (ret != 0) {
        HLC_LOG_WARN("Hlc atexit failed, ret=%d", ret);
    }
    return HLC_OK;
}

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
typedef enum {
    HLC_LIFE_UNINIT = 0,
    HLC_LIFE_RUNNING,
    HLC_LIFE_EXITING,
    HLC_LIFE_FINI
} HlcLifeState;
 
static atomic_int g_hlcLifeState = ATOMIC_VAR_INIT(HLC_LIFE_UNINIT);
static atomic_uint g_hlcActiveCalls = ATOMIC_VAR_INIT(0);
static pthread_mutex_t g_hlcLifeWaitLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_hlcLifeWaitCond = PTHREAD_COND_INITIALIZER;
 
void HlcRuntimeLeave(void)
{
    uint32_t old = atomic_load_explicit(&g_hlcActiveCalls, memory_order_acquire);
    while (old != 0) {
        if (atomic_compare_exchange_weak_explicit(&g_hlcActiveCalls, &old, old - 1,
            memory_order_acq_rel, memory_order_acquire)) {
            if (old == 1 &&
                atomic_load_explicit(&g_hlcLifeState, memory_order_acquire) == HLC_LIFE_EXITING) {
                LOCK_GUARD(g_hlcLifeWaitLock);
                pthread_cond_broadcast(&g_hlcLifeWaitCond);
            }
            return;
        }
    }
 
    HLC_LOG_ERROR("HlcRuntimeLeave called with zero active calls.");
}
 
RETURN_CODE HlcRuntimeEnter(void)
{
    int state = atomic_load_explicit(&g_hlcLifeState, memory_order_acquire);
    if (state == HLC_LIFE_EXITING || state == HLC_LIFE_FINI) {
        errno = ECANCELED;
        return HLC_ERR;
    }
 
    atomic_fetch_add_explicit(&g_hlcActiveCalls, 1, memory_order_acq_rel);
 
    state = atomic_load_explicit(&g_hlcLifeState, memory_order_acquire);
    if (state == HLC_LIFE_EXITING || state == HLC_LIFE_FINI) {
        HlcRuntimeLeave();
        errno = ECANCELED;
        return HLC_ERR;
    }
 
    return HLC_OK;
}
 
bool HlcRuntimeIsExiting(void)
{
    int state = atomic_load_explicit(&g_hlcLifeState, memory_order_acquire);
    return state == HLC_LIFE_EXITING;
}

int HlcInit(void)
{
    LOCK_GUARD(g_hlcInitLock);

    if (g_hlcInitLevel >= HLC_INIT_ALL) {
        atomic_store_explicit(&g_hlcLifeState, HLC_LIFE_RUNNING, memory_order_release);
        HLC_LOG_INFO("Hlc has been inited.");
        return HLC_OK;
    }

    if (g_isHlcInitFailed) {
        HLC_LOG_ERROR("Hlc init has been failed.");
        return HLC_ERR;
    }
    for (; g_hlcInitLevel < HLC_INIT_ALL; g_hlcInitLevel++) {
        int32_t step = (int32_t)g_hlcInitLevel;
        if (g_hlcFunc[step].init == NULL) {
            continue;
        }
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

    g_isHlcInitFailed = false; // 初始化成功
    atomic_store_explicit(&g_hlcLifeState, HLC_LIFE_RUNNING, memory_order_release);
    return HLC_OK;
}

void HlcFini(void)
{
    int expected = HLC_LIFE_RUNNING;
    if (!atomic_compare_exchange_strong_explicit(&g_hlcLifeState, &expected, HLC_LIFE_EXITING,
        memory_order_acq_rel, memory_order_acquire)) {
        HLC_LOG_INFO("Skip HlcFini, current life state=%d.", expected);
        return;
    }

    {
        LOCK_GUARD(g_hlcLifeWaitLock);
        struct timespec waitDeadline;
        clock_gettime(CLOCK_REALTIME, &waitDeadline);
        waitDeadline.tv_sec += HLC_FINI_WAIT_TIMEOUT_SEC;
        while (atomic_load_explicit(&g_hlcActiveCalls, memory_order_acquire) != 0) {
            int waitRet = pthread_cond_timedwait(&g_hlcLifeWaitCond, &g_hlcLifeWaitLock, &waitDeadline);
            if (waitRet == ETIMEDOUT &&
                atomic_load_explicit(&g_hlcActiveCalls, memory_order_acquire) != 0) {
                HLC_LOG_ERROR("HlcFini wait active calls timeout, active=%u, continue fini.",
                    atomic_load_explicit(&g_hlcActiveCalls, memory_order_acquire));
                break;
            }
        }
    }
 
    LOCK_GUARD(g_hlcInitLock);

    if (g_hlcInitLevel <= HLC_INIT_NONE) {
        atomic_store_explicit(&g_hlcLifeState, HLC_LIFE_FINI, memory_order_release);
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
    atomic_store_explicit(&g_hlcLifeState, HLC_LIFE_FINI, memory_order_release);
}
