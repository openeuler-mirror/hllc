/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Timer Manager 头文件
* Created: 2025/07/10
 */
#ifndef TIMER_MGR_H_
#define TIMER_MGR_H_
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <pthread.h>
#include "common.h"

#ifdef __cplusplus
extern "C"{
#endif
#define MAX_TIMER 1024
#define TIMER_EPOLL_WAIT_TIMEOUT 1000
#define MAX_FILE_PATH_SIZE 256

typedef enum {
    TIMER_CONTEXT_NOT_USING,
    TIMER_CONTEXT_EPOLL_WAITING,
    TIMER_CONTEXT_CALLBACK_ONGOING
} TimerFdCtxStatus;

typedef enum {
    HLC_DEFAULT_TIMER = 0,
    HLC_CLOSE_TIMER,
    HLC_CLEAR_TIMER,
    HLC_HEARTBEAT_TIMER,
    HLC_PRINTINFO_TIMER,
} TimerType;

typedef struct {
    char statFilePath[MAX_FILE_PATH_SIZE];
    void *(*cb)(void*);
    void (*freeFn)(void*);
    void *args;
    uint32_t fd;
    TimerFdCtxStatus status;
    uint32_t periodical;
    pthread_spinlock_t spinLock;    // callback 和删除资源之间的锁
    TimerType type;
} TimerFdCtx;

char *GetTimerFdCtxStatFilePath(int timerFd);
void PrintHeartbeatInfo(const char *fileName, const char *fmt, ...);
RETURN_CODE TimerInit(void);
void TimerModuleDestroy(void);
void *UnifiedCallback(void *args);
void *TimerEpoll(void *args);
int32_t TimerStart(const struct itimerspec *time, void *(*cb)(void *), void *args, void (*freeFn)(void *));
uint32_t GetActiveTimerNum(void);
void CloseTimerFd(uint32_t fd);

void DeleteTimerSafe(uint32_t fd);
void DeleteTimer(uint32_t fd);
RETURN_CODE TimerFdCtxValidate(uint32_t fd);
void TimerNotifyForkChild(void);
RETURN_CODE TimerReinitAfterFork(void);
#ifdef __cplusplus
}
#endif


#endif