/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Timer Manager实现
* Created: 2025/07/10
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdatomic.h>
#include "common.h"
#include "hlc_config.h"
#include "log.h"
#include "timer_mgr.h"

int32_t g_epollFd = -1;
atomic_uint g_totalTimerNum;

TimerFdCtx *g_timerFdCtxMap = NULL;

static RETURN_CODE StartTimeEpoll(void)
{
    g_epollFd = epoll_create1(0);
    if (UNLIKELY(g_epollFd == -1)) {
        HLC_LOG_ERROR("Failed to create epoll. errno=%d", errno);
        return HLC_ERR;
    }
    pthread_t timerExecutorThread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);

    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("Config Module is not initialized.");
        return HLC_ERR;
    }
    CPU_SET(g_hlcConfig->timerCpuCore, &cpuset);

    int ret = pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Failed to set thread affinity when init. errno=%d", errno);
        return HLC_ERR;
    }

    ret = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Failed to set thread detach status when init. errno=%d", errno);
        return HLC_ERR;
    }

    ret = pthread_create(&timerExecutorThread, &attr, TimerEpoll, NULL);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Failed to create thread err=%d", ret);
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE TimerSpinLocksInit(void)
{
    if (g_timerFdCtxMap == NULL) {
        HLC_LOG_ERROR("Timer module is not fully initialized.");
        return HLC_ERR;
    }
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("Config module is not initialized.");
        return HLC_ERR;
    }

    for (uint32_t fd = 0; fd < g_hlcConfig->maxSystemFd; fd++) {
        int ret = pthread_spin_init(&g_timerFdCtxMap[fd].spinLock, PTHREAD_PROCESS_PRIVATE);
        if (ret != EOK) {
            HLC_LOG_ERROR("Failed to initialize spin lock for fd(%d).", fd);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

RETURN_CODE TimerInit(void)
{
    if (g_epollFd > 0) {
        return HLC_OK;
    }

    atomic_init(&g_totalTimerNum, 0);
    g_timerFdCtxMap = (TimerFdCtx *)malloc(sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd);
    if (UNLIKELY(!g_timerFdCtxMap)) {
        HLC_LOG_ERROR("Fail to malloc space for timer modules. errno=%d", errno);
        return HLC_ERR;
    }

    errno_t err = memset_s(g_timerFdCtxMap, sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd, 0,
        sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd);
    if (UNLIKELY(err != EOK)) {
        HLC_LOG_ERROR("Failed to memset status map. errno=%d", err);
        free(g_timerFdCtxMap);
        g_timerFdCtxMap = NULL;
        return HLC_ERR;
    }

    RETURN_CODE ret = TimerSpinLocksInit();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to init spin locks for timer module.");
        TimerModuleDestroy();
        return HLC_ERR;
    }

    ret = StartTimeEpoll();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to start Timer Epoll. ret=%d", ret);
        TimerModuleDestroy();
        return HLC_ERR;
    }

    return HLC_OK;
}

void *UnifiedCallback(void *args)
{
    TimerFdCtx *ctx = (TimerFdCtx *)args;
    if (pthread_spin_trylock(&ctx->spinLock) == 0) {
        if (ctx->status == 0) {
            pthread_spin_unlock(&ctx->spinLock);
            return NULL;
        }
        ctx->cb(ctx->args);
        pthread_spin_unlock(&ctx->spinLock);
    } else {
        HLC_LOG_WARN("The timer is deleted.");
        return NULL;
    }
    if (UNLIKELY(!g_timerFdCtxMap[ctx->fd].periodical)) {
        DeleteTimer((uint32_t)ctx->fd);
    }
    return NULL;
}

void *TimerEpoll(void *args)
{
    UNREFERENCE_PARAM(args);
    struct epoll_event readyEvents[MAX_TIMER];
    while (1) {
        int32_t readyNum = epoll_wait(g_epollFd, readyEvents, MAX_TIMER, -1);
        if (UNLIKELY(readyNum == -1)) {
            if (LIKELY(errno == EINTR)) {
                HLC_LOG_ERROR("Epoll wait was interrupted. errno=%d", errno);
                continue;
            }
            HLC_LOG_ERROR("Epoll wait internal error. errno=%d", errno);
            break;
        }

        for (int32_t i = 0; i < readyNum; i++) {
            struct epoll_event *event = &readyEvents[i];
            int32_t timerFd = event->data.fd;
            uint64_t exp = 0;
            read(timerFd, &exp, sizeof(exp));
            if (TimerFdCtxValidate((uint32_t)timerFd) != HLC_OK) {
                HLC_LOG_ERROR("Timer ctx is not valid=%d", timerFd);
                continue;
            }
            pthread_attr_t attr;
            pthread_attr_init(&attr);
            cpu_set_t cpuset;
            CPU_ZERO(&cpuset);
            CPU_SET(g_hlcConfig->timerCpuCore, &cpuset);

            error_t err = pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
            if (err != 0) {
                HLC_LOG_ERROR("Failed to set thread affinity when executing callback. errno=%d", err);
            }
            err = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            if (err != 0) {
                HLC_LOG_ERROR("Failed to set thread detach status when executing callback");
            }

            pthread_t cbThread;
            err = pthread_create(&cbThread, &attr, UnifiedCallback, (void *)(&g_timerFdCtxMap[timerFd]));
            if (err != 0) {
                HLC_LOG_ERROR("Failed to create thread while executing callback due to errno=%d.", err);
                DeleteTimer((uint32_t)timerFd);
                continue;
            }
        }
    }
    return NULL;
}

void DeleteTimer(uint32_t fd)
{
    if (g_timerFdCtxMap == NULL || g_timerFdCtxMap[fd].status == 0) {
        HLC_LOG_WARN("The timer is not using");
        return;
    }

    if (epoll_ctl(g_epollFd, EPOLL_CTL_DEL, (int)fd, NULL) != 0) {
        HLC_LOG_ERROR("Failed to delete the timer fd=%d with errno=%d.", fd, errno);
    }
    if (pthread_spin_lock(&g_timerFdCtxMap[fd].spinLock) != 0) {
        HLC_LOG_ERROR("Failed to lock while deleting timer(%d). errno=%d", fd, errno);
        return;
    }
    
    CloseTimerFd(fd);
    atomic_fetch_sub(&g_totalTimerNum, 1);

    pthread_spin_unlock(&g_timerFdCtxMap[fd].spinLock);
}

int32_t TimerStart(const struct itimerspec *time, void *(*cb)(void *), void *args)
{
    if (g_epollFd == -1) {
        HLC_LOG_ERROR("Timer epoll encountered internal error.");
        return -1;
    }

    int timerFd = timerfd_create(CLOCK_MONOTONIC, 0);
    if (UNLIKELY(timerFd >= (int)g_hlcConfig->maxSystemFd || timerFd == -1)) {
        HLC_LOG_ERROR("Failed to create timerfd=%d. errno=%d", timerFd, errno);
        return -1;
    }

    g_timerFdCtxMap[timerFd].status = 1;
    g_timerFdCtxMap[timerFd].cb = cb;
    g_timerFdCtxMap[timerFd].args = args;
    g_timerFdCtxMap[timerFd].fd = (uint32_t)timerFd;
    
    if (LIKELY(time->it_interval.tv_sec > 0 || time->it_interval.tv_nsec > 0)) {
        g_timerFdCtxMap[timerFd].periodical = 1;
    }

    struct epoll_event event = {
        .events = EPOLLIN,
        .data = {.fd = timerFd}
    };

    int32_t ret = epoll_ctl(g_epollFd, EPOLL_CTL_ADD, timerFd, &event);
    if (UNLIKELY(ret != 0)) {
        CloseTimerFd((uint32_t)timerFd);
        HLC_LOG_ERROR("Failed to add event to epoll. errno=%d", errno);
        return -1;
    }

    atomic_fetch_add(&g_totalTimerNum, 1);

    ret = timerfd_settime(timerFd, 0, time, NULL);
    if (UNLIKELY(ret != 0)) {
        if (epoll_ctl(g_epollFd, EPOLL_CTL_DEL, timerFd, NULL) != 0) {
            HLC_LOG_ERROR("Failed to delete the timer fd=%d with errno=%d.", timerFd, errno);
        }
        CloseTimerFd((uint32_t)timerFd);
        atomic_fetch_sub(&g_totalTimerNum, 1);
        HLC_LOG_ERROR("Failed to set timer");
        return -1;
    }

    return timerFd;
}

uint32_t GetActiveTimerNum(void)
{
    return atomic_load(&g_totalTimerNum);
}

void CloseTimerFd(uint32_t fd)
{
    g_timerFdCtxMap[fd].cb = NULL;
    g_timerFdCtxMap[fd].args = NULL;
    g_timerFdCtxMap[fd].status = 0;
    g_timerFdCtxMap[fd].fd = 0;
    g_timerFdCtxMap[fd].periodical = 0;
    if (close((int)fd) != 0) {
        HLC_LOG_ERROR("Failed to close timer fd=%d, errno=%d.", fd, errno);
        return;
    }
}

void TimerModuleDestroy(void)
{
    uint32_t maxFd = g_hlcConfig->maxSystemFd;
    if (g_timerFdCtxMap) {
        for (uint32_t fd = 0; fd < maxFd; fd++) {
            if (g_timerFdCtxMap[fd].status) {
                DeleteTimer(fd);
            }
        }
    }
    close(g_epollFd);
    g_epollFd = -1;
    g_totalTimerNum = 0;
    free(g_timerFdCtxMap);
    g_timerFdCtxMap = NULL;
}

RETURN_CODE TimerFdCtxValidate(uint32_t fd)
{
    if (fd >= g_hlcConfig->maxSystemFd) {
        HLC_LOG_ERROR("TimerFd=%d is out of range=%d.", fd, g_hlcConfig->maxSystemFd);
        return HLC_ERR;
    }
    if (g_timerFdCtxMap[fd].status != 1) {
        HLC_LOG_ERROR("TimerFd=%d has wrong status=%d.", fd, g_timerFdCtxMap[fd].status);
        return HLC_ERR;
    }
    if (g_timerFdCtxMap[fd].cb == NULL) {
        HLC_LOG_ERROR("The callback is not set.");
        return HLC_ERR;
    }

    return HLC_OK;
}