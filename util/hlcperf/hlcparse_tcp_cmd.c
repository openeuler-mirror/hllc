/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/
#include <stdio.h>
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include <stdlib.h>
#include "latency_mgr.h"
#include "common.h"
#include "hlcparse.h"
#include "ubr_trx.h"
#include "hlcparse_tcp.h"

/* 按 DATA_OPERATION 枚举下标(SEND=0 .. WRITE=11)位置初始化 */
static void (*g_dataExHandlers[])(DataExParam*) = {
    DoSend,   /* SEND   */
    DoRecv,   /* RECV   */
    DoRttc,   /* RTTC   */
    DoRtts,   /* RTTS   */
    DoWritev, /* WRITEV */
    DoReadv,  /* READV  */
    DoRttcV,  /* RTTCV  */
    DoRttsV,  /* RTTSV  */
    DoRttcS,  /* RTTCS  */
    DoRttsS,  /* RTTSS  */
    DoRead,   /* READ   */
    DoWrite,  /* WRITE  */
};

void *ExecuteDataExchange(void *args)
{
    DataExParam *p = (DataExParam*)args;
    if (p == NULL) {
        printf("malloc arg fail.\n");
        return NULL;
    }
    if (p->operation < SEND || p->operation > WRITE) {
        printf("Unsupported operation.\n");
    } else {
        g_dataExHandlers[p->operation](p);
    }

    free(p);
    return NULL;
}

void ExecuteSend(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = SEND;

    pthread_t tid;
    int ret = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (ret != 0) {
        printf("Create send thread failed.\n");
        FREE_PTR(arg);
        return;
    }
    pthread_detach(tid);
}

void ExecuteWrite(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = WRITE;

    pthread_t tid;
    pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    pthread_detach(tid);
}

void ExecuteRecv(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RECV;
    pthread_t tid;
    int ret = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (ret != 0) {
        printf("Create recv thread failed.\n");
        FREE_PTR(arg);
        return;
    }
    pthread_detach(tid);
}

void ExecuteRead(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = READ;

    pthread_t tid;
    pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    pthread_detach(tid);
}

void ExecuteRttc(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTC;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteRtts(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTS;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteWritev(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = WRITEV;

    pthread_t tid;
    int ret = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (ret != 0) {
        printf("Create writev thread failed.\n");
        FREE_PTR(arg);
        return;
    }
    pthread_detach(tid);
}

void ExecuteReadv(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = READV;
    pthread_t tid;
    int ret = pthread_create(&tid, NULL, ExecuteDataExchange, arg);
    if (ret != 0) {
        printf("Create readv thread failed.\n");
        FREE_PTR(arg);
        return;
    }
    pthread_detach(tid);
}

void ExecuteRttcV(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTCV;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteRttsV(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTSV;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteTimeout(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Invalid arg num.\n");
        return;
    }
    int ret = 0;
    int timeout;
    if (StrToInt(argv[ARGS_NUM_2], &timeout) != HLC_OK) {
        printf("Invalid input\n");
        return;
    }
    int timeoutType;
    if (StrToInt(argv[1], &timeoutType) != HLC_OK) {
        printf("Invalid input\n");
        return;
    }
    ret = UbrSetTimeout(timeoutType, timeout);
    if (ret != HLC_OK) {
        printf("Set timeout failed.\n");
        return;
    }
    printf("Set timeout success, timeout=%d.\n", timeout);
}

void ExecuteSetStandby(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Invalid arg num.\n");
        return;
    }
    int activeFd;
    if (StrToInt(argv[1], &activeFd) != HLC_OK) {
        printf("Invalid fd.\n");
        return;
    }
    int standbyFd;
    if (StrToInt(argv[ARGS_NUM_2], &standbyFd) != HLC_OK) {
        printf("Invalid fd.\n");
        return;
    }
    if (activeFd < 0 || activeFd >= FD_SETSIZE || standbyFd < 0 || standbyFd >= FD_SETSIZE) {
        printf("Invalid fd.\n");
        return;
    }
    if (CheckFd(activeFd) == -1) {
        printf("Active fd is invalid.\n");
        return;
    }

    if (CheckFd(standbyFd) == -1) {
        printf("Standby fd is invalid.\n");
        return;
    }
    g_activeStandbyFds[activeFd] = standbyFd;
    printf("Set standby success, activeFd=%d, standbyFd=%d.\n", activeFd, standbyFd);
}

void ExecuteRttcStandby(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTCS;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteRttsStandby(int argc, char *argv[])
{
    DataExParam *arg = (DataExParam*)malloc(sizeof(DataExParam));
    if (arg == NULL) {
        printf("malloc arg fail.\n");
        return;
    }

    if (CheckDataExchangeParam(argc, argv, arg) != HLC_OK) {
        // 内部已经添加了打印
        FREE_PTR(arg);
        return;
    }
    arg->operation = RTTSS;
    ExecuteDataExchange(arg); // 内部释放了arg
}

void ExecuteSetWarmup(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    if (strcmp(argv[1], "on") == 0) {
        g_doWarmupMode = DO_WARMUP_ON;
    } else if (strcmp(argv[1], "off") == 0) {
        g_doWarmupMode = DO_WARMUP_OFF;
    } else {
        printf("Invalid status, \"on\" or \"off\" are needed.\n");
        return;
    }

    printf("Warm up switch is \"%s\".\n", argv[1]);
}
