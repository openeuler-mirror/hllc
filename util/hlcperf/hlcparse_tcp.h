/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
* Description: TCP 解析模块共享头文件(hlcparse_tcp 拆分后跨文件共享声明)
*/
#ifndef HLC_PARSE_TCP_H_
#define HLC_PARSE_TCP_H_

#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <time.h>
#include "common.h"
#include "hlcparse.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_BYTE_NUM 255
#define MEMSTORE_MULTICAST_NUM 7
#define DEFAULT_WARMUP_ITERS 100000

typedef enum {
    SOCK_MODE_BLOCK = 0,
    SOCK_MODE_NONBLOCK = 1,
    SOCK_MODE_CNT,
} SOCK_MODE;

typedef struct {
    int fd;
    int buflen;
    int iops;
    uint64_t times;
    int flag;
    int isNeedClose;
    DATA_OPERATION operation;
} DataExParam;

typedef enum {
    DO_WARMUP_ON = 0,
    DO_WARMUP_OFF,
} WarmupMode;

/* 全局变量声明(定义保留在 hlcparse_tcp.c) */
extern SOCK_MODE g_sockMode;
extern uint8_t g_lstFds[FD_SETSIZE];
extern uint8_t g_commFds[FD_SETSIZE];
extern uint8_t g_acceptFds[MEMSTORE_MULTICAST_NUM];
extern uint8_t g_activeStandbyFds[FD_SETSIZE];
extern pthread_mutex_t g_commMutexs[FD_SETSIZE];
extern struct timeval g_selectTimeout;
extern pthread_mutex_t g_selectMutex;
extern pthread_mutex_t g_acceptMutex;
extern WarmupMode g_doWarmupMode;

/* hlcparse_tcp_io.c 提供的跨文件接口 */
void DoWrite(DataExParam *p);
void DoSend(DataExParam *p);
void DoRead(DataExParam *p);
void DoRecv(DataExParam *p);
void DoRttc(DataExParam *p);
void DoRtts(DataExParam *p);
void DoWritev(DataExParam *p);
void DoReadv(DataExParam *p);
void DoRttcV(DataExParam *p);
void DoRttsV(DataExParam *p);
void DoRttcS(DataExParam *p);
void DoRttsS(DataExParam *p);
int CheckFd(int fd);

/* hlcparse_tcp.c 提供的跨文件接口 */
int CheckDataExchangeParam(int argc, char *argv[], DataExParam *out);
void ExecuteClose(int argc, char *argv[]);

/* 内联保留自旋语义 */
static inline uint64_t GetCurrentNsTime(struct timespec *t)
{
    if (UNLIKELY(t == NULL)) {
        struct timespec newT;
        clock_gettime(CLOCK_MONOTONIC, &newT);
        return newT.tv_sec * SEC_TO_NANOSEC + newT.tv_nsec;
    }
    clock_gettime(CLOCK_MONOTONIC, t);
    return t->tv_sec * SEC_TO_NANOSEC + t->tv_nsec;
}

static inline void SpinSleep(uint64_t timeNs, struct timespec *t)
{
    if (timeNs == 0) {
        return;
    }

    uint64_t lastTime = GetCurrentNsTime(t);
    while (GetCurrentNsTime(t) < lastTime + timeNs) {
        // isNeedSleep
    }; // spin
}

#ifdef __cplusplus
}
#endif
#endif
