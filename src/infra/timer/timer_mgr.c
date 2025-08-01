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

TimerFdCtx *g_fdStatusMap = NULL;
RETURN_CODE TimerInit(void)
{
    if (g_epollFd > 0) {
        return HLC_OK;
    }
    atomic_init(&g_totalTimerNum, 0);
    g_fdStatusMap = (TimerFdCtx *)malloc(sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd);
    if (UNLIKELY(!g_fdStatusMap)) {
        HLC_LOG_ERROR("Fail to malloc space for timer modules. errno=%d", errno);
        return HLC_ERR;
    }

    errno_t err = memset_s(g_fdStatusMap, sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd, 0,
        sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd);
    if (UNLIKELY(err != EOK)) {
        HLC_LOG_ERROR("Failed to memset status map. errno=%d", err);
        return HLC_ERR;
    }

    g_epollFd = epoll_create1(0);
    if (UNLIKELY(g_epollFd == -1)) {
        HLC_LOG_ERROR("Failed to create epoll. errno=%d", errno);
        TimerModuleDestroy();
        return HLC_ERR;
    }
    pthread_t timerExecutorThread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);

    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(g_hlcConfig->timerCpuCore, &cpuset);

    int ret = pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
    if (UNLIKELY(ret != 0)) {
        TimerModuleDestroy();
        HLC_LOG_ERROR("Failed to set thread affinity when init. errno=%d", errno);
        return HLC_ERR;
    }

    ret = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (UNLIKELY(ret != 0)) {
        TimerModuleDestroy();
        HLC_LOG_ERROR("Failed to set thread detach status when init. errno=%d", errno);
        return HLC_ERR;
    }

    ret = pthread_create(&timerExecutorThread, &attr, TimerEpoll, NULL);
    if (UNLIKELY(ret != 0)) {
        TimerModuleDestroy();
        HLC_LOG_ERROR("Failed to create thread err=%d", ret);
        return HLC_ERR;
    }

    return HLC_OK;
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
            err = pthread_create(&cbThread, &attr, g_fdStatusMap[timerFd].cb, g_fdStatusMap[timerFd].args);
            if (err != 0) {
                HLC_LOG_ERROR("Failed to create thread while executing callback due to errno=%d.", err);
                DeleteTimer((uint32_t)timerFd);
                continue;
            }
            if (UNLIKELY(!g_fdStatusMap[timerFd].periodical)) {
                DeleteTimer((uint32_t)timerFd);
            }
        }
    }
    return NULL;
}

void DeleteTimer(uint32_t fd)
{
    if (epoll_ctl(g_epollFd, EPOLL_CTL_DEL, (int)fd, NULL) != 0) {
        HLC_LOG_ERROR("Failed to delete the timer fd=%d with errno=%d.", fd, errno);
    }
    
    CloseTimerFd(fd);
    atomic_fetch_sub(&g_totalTimerNum, 1);
}

int32_t TimerStart(const struct itimerspec *time, void *(*cb)(void *), void *args)
{
    if (g_epollFd == -1) {
        HLC_LOG_ERROR("Timer epoll encountered internal error.");
        return HLC_ERR;
    }

    int timerFd = timerfd_create(CLOCK_MONOTONIC, 0);
    if (UNLIKELY(timerFd >= MAX_FD || timerFd == -1)) {
        HLC_LOG_ERROR("Failed to create timerfd=%d. errno=%d", timerFd, errno);
        return HLC_ERR;
    }

    g_fdStatusMap[timerFd].status = 1;
    g_fdStatusMap[timerFd].cb = cb;
    g_fdStatusMap[timerFd].args = args;
    g_fdStatusMap[timerFd].fd = (uint32_t)timerFd;
    
    if (LIKELY(time->it_interval.tv_sec > 0 || time->it_interval.tv_nsec > 0)) {
        g_fdStatusMap[timerFd].periodical = 1;
    }

    struct epoll_event event = {
        .events = EPOLLIN,
        .data = {.fd = timerFd}
    };

    int ret = epoll_ctl(g_epollFd, EPOLL_CTL_ADD, timerFd, &event);
    if (UNLIKELY(ret != 0)) {
        CloseTimerFd((uint32_t)timerFd);
        HLC_LOG_ERROR("Failed to add event to epoll. errno=%d", errno);
        return HLC_ERR;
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
        return HLC_ERR;
    }

    return timerFd;
}

uint32_t GetActiveTimerNum(void)
{
    return atomic_load(&g_totalTimerNum);
}

void CloseTimerFd(uint32_t fd)
{
    g_fdStatusMap[fd].cb = NULL;
    g_fdStatusMap[fd].args = NULL;
    g_fdStatusMap[fd].status = 0;
    g_fdStatusMap[fd].fd = 0;
    g_fdStatusMap[fd].periodical = 0;
    if (close((int)fd) != 0) {
        HLC_LOG_ERROR("Failed to close timer fd=%d, errno=%d.", fd, errno);
        return;
    }
}

void TimerModuleDestroy(void)
{
    uint32_t maxFd = g_hlcConfig->maxSystemFd;
    if (g_fdStatusMap) {
        for (uint32_t fd = 0; fd < maxFd; fd++) {
            if (g_fdStatusMap[fd].status) {
                DeleteTimer(fd);
            }
        }
    }
    close(g_epollFd);
    g_epollFd = -1;
    g_totalTimerNum = 0;
    g_fdStatusMap = NULL;
}

RETURN_CODE TimerFdCtxValidate(uint32_t fd)
{
    if (fd >= MAX_FD) {
        HLC_LOG_ERROR("TimerFd=%d is out of range=%d.", fd, MAX_FD);
        return HLC_ERR;
    }
    if (g_fdStatusMap[fd].status != 1) {
        HLC_LOG_ERROR("TimerFd=%d has wrong status=%d.", fd, g_fdStatusMap[fd].status);
        return HLC_ERR;
    }
    if (g_fdStatusMap[fd].cb == NULL) {
        HLC_LOG_ERROR("The callback is not set.");
        return HLC_ERR;
    }

    return HLC_OK;
}