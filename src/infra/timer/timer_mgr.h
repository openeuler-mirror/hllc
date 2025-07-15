/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Timer Manager 头文件
* Created: 2025/07/10
 */
#ifndef TIMER_MGR_H_
#define TIMER_MGR_H_
#include <sys/epoll.h>
#include <sys/timerfd.h>

#ifdef __cplusplus
extern "C"{
#endif
#define TIMER_CORE 10
#define MAX_TIMER 1024
#define MAX_FD 1024

typedef struct {
    void *(*cb)(void*);
    void *args;
    uint32_t fd;
    uint32_t status; // 1: the fd and ctx is using, 0: it is not using
} TimerFdCtx;

uint32_t TimerInit(void);
void *TimerEpoll(void *args);
uint32_t TimerStart(const struct itimerspec *time, void *(*cb)(void *), void *args);
uint32_t GetActiveTimerNum();
void CloseTimerFd(uint32_t fd);
void DestroyCtxFromEpoll(uint32_t fd);
uint32_t TimerFdCtxValidate(uint32_t fd);
#ifdef __cplusplus
}
#endif


#endif