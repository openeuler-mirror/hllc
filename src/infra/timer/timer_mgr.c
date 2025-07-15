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
#include "timer_mgr.h"

int32_t g_epollFd = -1;
atomic_uint g_totalTimerNum;

TimerFdCtx g_fdStatusMap[MAX_FD] = {0};
uint32_t TimerInit(void)
{
    atomic_init(&g_totalTimerNum, 0);

    g_epollFd = epoll_create1(0);
    if (UNLIKELY(g_epollFd == -1)) {
        fprintf(stderr, "Failed to create epoll. errno :%d\n", errno);
        return HLC_ERR;
    }
    pthread_t timerExecutorThread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);

    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(TIMER_CORE, &cpuset);

    int ret = pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
    if (UNLIKELY(ret != 0)) {
        close(g_epollFd);
        g_epollFd = -1;
        fprintf(stderr, "Failed to set thread affinity when init. errno(%d)\n", errno);
        return HLC_ERR;
    }

    ret = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (UNLIKELY(ret != 0)) {
        close(g_epollFd);
        g_epollFd = -1;
        fprintf(stderr, "Failed to set thread detach status when init. errno(%d)\n", errno);
        return HLC_ERR;
    }

    error_t err = pthread_create(&timerExecutorThread, &attr, TimerEpoll, NULL);
    if (UNLIKELY(err != 0)) {
        close(g_epollFd);
        g_epollFd = -1;
        fprintf(stderr, "Failed to create thread err:%d\n", err);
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
                fprintf(stderr, "Epoll wait was interrupted. errno(%d)\n", errno);
                continue;
            }
            fprintf(stderr, "Epoll wait internal error. errno(%d)\n", errno);
            break;
        }

        for (int32_t i = 0; i < readyNum; i++) {
            struct epoll_event *event = &readyEvents[i];
            int32_t timerFd = event->data.fd;
            if (TimerFdCtxValidate(timerFd) != HLC_OK) {
                fprintf(stderr, "Timer ctx is not valid\n", timerFd);
                continue;
            }
            pthread_attr_t attr;
            pthread_attr_init(&attr);
            cpu_set_t cpuset;
            CPU_ZERO(&cpuset);
            CPU_SET(TIMER_CORE, &cpuset);

            error_t err = pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
            if (err != 0) {
                fprintf(stderr, "Failed to set thread affinity when executing callback. errno(%d)\n", err);
            }
            err = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            if (err != 0) {
                fprintf(stderr, "Failed to set thread detach status when executing callback\n");
            }

            pthread_t cbThread;
            err = pthread_create(&cbThread, &attr, g_fdStatusMap[timerFd].cb, g_fdStatusMap[timerFd].args);
            if (err != 0) {
                fprintf(stderr, "Failed to create thread while executing callback due to errno(%d).\n", err);
                DestroyCtxFromEpoll(timerFd);
                continue;
            }

            DestroyCtxFromEpoll(timerFd);
        }
    }
}

void DestroyCtxFromEpoll(uint32_t fd)
{
    if (epoll_ctl(g_epollFd, EPOLL_CTL_DEL, fd, NULL) != 0) {
        fprintf(stderr, "Failed to delete the timer fd(%d) with errno(%d).\n", fd, errno);
    }
    
    CloseTimerFd(fd);
    atomic_fetch_sub(&g_totalTimerNum, 1);
}

uint32_t TimerStart(const struct itimerspec *time, void *(*cb)(void *), void *args)
{
    if (g_epollFd == -1) {
        fprintf(stderr, "Timer epoll encountered internal error, now re-init.\n");
        return HLC_ERR;
    }

    int timerFd = timerfd_create(CLOCK_MONOTONIC, 0);
    if (UNLIKELY(timerFd >= MAX_FD || timerFd == -1)) {
        fprintf(stderr, "Failed to create timerfd(%d). errno(%d)\n", timerFd, errno);
        return HLC_ERR;
    }

    g_fdStatusMap[timerFd].status = 1;
    g_fdStatusMap[timerFd].cb = cb;
    g_fdStatusMap[timerFd].args = args;
    g_fdStatusMap[timerFd].fd = timerFd;

    struct epoll_event event = {
        .events = EPOLLIN,
        .data = {.fd = timerFd}
    };

    int ret = epoll_ctl(g_epollFd, EPOLL_CTL_ADD, timerFd, &event);
    if (UNLIKELY(ret != 0)) {
        CloseTimerFd(timerFd);
        fprintf(stderr, "Failed to add event to epoll. errno: %d\n", errno);
        return HLC_ERR;
    }

    atomic_fetch_add(&g_totalTimerNum, 1);

    ret = timerfd_settime(timerFd, 0, time, NULL);
    if (UNLIKELY(ret != 0)) {
        if (epoll_ctl(g_epollFd, EPOLL_CTL_DEL, timerFd, NULL) != 0) {
            fprintf(stderr, "Failed to delete the timer fd(%d) with errno(%d).\n", timerFd, errno);
        }
        CloseTimerFd(timerFd);
        atomic_fetch_sub(&g_totalTimerNum, 1);
        fprintf(stderr, "Failed to set timer\n");
        return HLC_ERR;
    }

    return HLC_OK;
}

uint32_t GetActiveTimerNum()
{
    return atomic_load(&g_totalTimerNum);
}

void CloseTimerFd(uint32_t fd)
{
    g_fdStatusMap[fd].cb = NULL;
    g_fdStatusMap[fd].args = NULL;
    g_fdStatusMap[fd].status = 0;
    g_fdStatusMap[fd].fd = 0;
    if (close(fd) != 0) {
        fprintf(stderr, "Failed to close timer fd(%d), errno(%d).\n", fd, errno);
        return;
    }
}

uint32_t TimerFdCtxValidate(uint32_t fd)
{
    if (fd >= MAX_FD) {
        fprintf(stderr, "TimerFd(%d) is out of range(%d)\n", fd, MAX_FD);
        return HLC_ERR;
    }
    if (g_fdStatusMap[fd].status != 1) {
        fprintf(stderr, "TimerFd(%d) has wrong status(%d)\n", fd, g_fdStatusMap[fd].status);
        return HLC_ERR;
    }
    if (g_fdStatusMap[fd].cb == NULL) {
        fprintf(stderr, "The callback is not set\n");
        return HLC_ERR;
    }

    return HLC_OK;
}