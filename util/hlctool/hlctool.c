/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <float.h>
#include <math.h>
#include <sys/socket.h>
#include "common.h"
#include "hlc.h"
#include "validation_utils.h"
#include "ubr_trx.h"
#include "latency.h"
#include "latency_mgr.h"
#include "shm_mgr.h"

#define PONG_SHM_NAME "hlc_pong_shm"
#define PING_SHM_NAME "hlc_ping_shm"
#define PING_ARGC 3
#define IP_ARG 2
#define WRITE_LOCATION 60
#define SLEEP_INTERVAL 1000000
#define TO_PERCENT 100

typedef enum {
    RUNNING = 0,
    SIGINT_FLAG = 1,
    SIGTERM_FLAG = 2,
} RUNNING_FLAG;

typedef enum {
    NO_LINK = 0,
    LINK_DOWN = -1,
    LINK_SUCCESS = 1,
    LINK_RELEASE = -2,
} LINK_FLAG;

volatile sig_atomic_t g_runningFlag = RUNNING;
volatile sig_atomic_t g_remoteLinkFlag = NO_LINK;

typedef struct {
    double minRtt;
    double maxRtt;
    double sumRtt;
    double sumRttSq;
    int32_t seqNum;
    int32_t successNum;
    bool isSuccess;
} RttStatistic;

void PrintHelp()
{
    printf("Command List:\n");
    printf("ping [ip]\n");
    printf("pong [ip]\n");
}

static void HandleSinglePingRtt(uint64_t costTime, const char *ip, RttStatistic *statistic)
{
    double costMicroSec = (double)costTime / USEC_TO_NSEC;
    if (!statistic->isSuccess) {
        return;
    }
    if (fabs(statistic->minRtt) < DBL_EPSILON || statistic->minRtt > costMicroSec) {
        statistic->minRtt = costMicroSec;
    }
    if (statistic->maxRtt < costMicroSec) {
        statistic->maxRtt = costMicroSec;
    }
    statistic->sumRtt += costMicroSec;
    statistic->sumRttSq += costMicroSec * costMicroSec;
    statistic->isSuccess = false;
    printf("64 bytes from %s: seq=%d time=%.3f us\n", ip, statistic->seqNum, costMicroSec);
}

static void PrintPingStatistic(uint64_t totalTime, const char *ip, RttStatistic *statistic)
{
    double totalCostMicroSec = totalTime / MSEC_TO_NSEC;
    int32_t failedNum = statistic->seqNum - statistic->successNum;
    double lossRate = 0.0;
    if (statistic->seqNum != 0) {
        lossRate = (double)failedNum / statistic->seqNum * TO_PERCENT;
    }
    printf("\n--- %s ping statistics ---\n", ip);
    printf("%d packets transmitted, %d received, %.0f%% packet loss, time %.3f ms\n",
        statistic->seqNum, statistic->successNum, lossRate, totalCostMicroSec);
    if (statistic->seqNum != 0) {
        double avgRtt = 0.0;
        double varRtt = 0.0;
        avgRtt = statistic->sumRtt / statistic->seqNum;
        varRtt = statistic->sumRttSq / statistic->seqNum - (avgRtt * avgRtt);
        printf("rtt min/avg/max/mdev = %.3f/%.3f/%.3f/%.3f ms\n", statistic->minRtt, avgRtt, statistic->maxRtt, varRtt);
    }
}

static RETURN_CODE ReadPingShm(SHM *localShm, SHM *remoteShm, RttStatistic *statistic)
{
    uint32_t connectTimeout = 1;
    struct timespec startTime;
    if (UNLIKELY(clock_gettime(CLOCK_MONOTONIC, &startTime) == -1)) {
        HLC_LOG_ERROR("Get start time failed.errno=%d", errno);
        return HLC_ERR;
    }
    while (connectTimeout != 0 && HasTimedOut(&startTime, connectTimeout) == HLC_OK) {
        int32_t recvNum = *(int32_t*)(localShm->addr + WRITE_LOCATION);
        if (recvNum == (int32_t)LINK_DOWN) {
            ShmRemoteFree(remoteShm);
            g_remoteLinkFlag = (int32_t)NO_LINK;
            return HLC_ERR;
        }
        if (recvNum > statistic->seqNum) {
            statistic->successNum++;
            statistic->isSuccess = true;
            return HLC_OK;
        }
    }

    return HLC_ERR_TIMEOUT;
}

static RETURN_CODE WriteRemoteShm(SHM *remoteShm, uint32_t nextSeqNum)
{
    // 映射对端共享内存
    if (g_remoteLinkFlag == NO_LINK) {
        if (UNLIKELY(ShmRemoteMalloc(remoteShm) != HLC_OK)) {
            HLC_LOG_ERROR("apply remote shared memory failed.");
            return HLC_ERR;
        }
        g_remoteLinkFlag = LINK_SUCCESS;
    }
    *(int32_t*)(remoteShm->addr + WRITE_LOCATION) = nextSeqNum;
    return HLC_OK;
}

void HandlePing(SHM *localShm, SHM *remoteShm, RttStatistic *statistic, const char *ip, int fd)
{
    while (g_runningFlag == RUNNING) {
        int32_t seqNum = *(int32_t*)(localShm->addr + WRITE_LOCATION);
        uint64_t startTime = LatencyStart();
        statistic->seqNum++;
        WriteRemoteShm(remoteShm, statistic->seqNum);
        int32_t linkFlag = *(int32_t*)(localShm->addr + WRITE_LOCATION);
        if (linkFlag == LINK_RELEASE) {
            *(int32_t*)(remoteShm->addr + WRITE_LOCATION) = LINK_RELEASE;
            g_remoteLinkFlag = (int32_t)NO_LINK;
            break;
        }
        if (ReadPingShm(localShm, remoteShm, statistic) != HLC_OK) { // 读本端共享内存
            usleep(SLEEP_INTERVAL);
            continue;
        }
        LatencyEnd(fd, PING_RTT_LATENCY, startTime);
        uint64_t costTime = LatencyPeekByType(PING_RTT_LATENCY, fd);
        HandleSinglePingRtt(costTime, ip, statistic);
        usleep(SLEEP_INTERVAL);
    }
}

RttStatistic *InitRttStatistic()
{
    RttStatistic *statistic = (RttStatistic *)malloc(sizeof(RttStatistic));
    if (UNLIKELY(statistic == NULL)) {
        HLC_LOG_ERROR("Create statistic allocate memory failed.");
        return NULL;
    }
    if (memset_s(statistic, sizeof(RttStatistic), 0, sizeof(RttStatistic)) != EOK) {
        HLC_LOG_ERROR("Init RttStatistic failed.");
        FREE_PTR(statistic);
        return NULL;
    }
    statistic->minRtt = DBL_MAX;
    return statistic;
}

static void FreeResources(SHM *localShm, SHM *remoteShm, int fd, RttStatistic *statistic)
{
    while (*(int32_t*)(localShm->addr + WRITE_LOCATION) != LINK_RELEASE) {
        usleep(SLEEP_INTERVAL);
    }
    ShmRemoteFree(remoteShm); // 解映射
    ShmLocalFree(localShm); // 共享内存释放
    close(fd);
    FREE_PTR(statistic);
}

RETURN_CODE CreateLocalShm(SHM *shm, uint32_t fd, const char *ip, char *shmName)
{
    shm->addr = NULL;
    shm->len = SHM_ALLOC_SIZE;
    shm->memid = 0;
    shm->fd = fd;

    RETURN_CODE res = snprintf_s(shm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s",
        shmName, ip);
    if (UNLIKELY(res < 0)) {
        HLC_LOG_ERROR("Copy local shared memory name failed, ret=%d.", res);
        return res;
    }

    res = ShmLocalCalloc(shm);
    if (UNLIKELY(res != HLC_OK)) {
        HLC_LOG_ERROR("apply local shared memory failed.");
        return res;
    }
    return HLC_OK;
}

RETURN_CODE MapRemoteShm(SHM *shm, uint32_t fd, const char *ip, char *shmName)
{
    shm->addr = NULL;
    shm->len = SHM_ALLOC_SIZE;
    shm->memid = 0;
    shm->fd = fd;

    RETURN_CODE res = snprintf_s(shm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s",
        shmName, ip);
    if (UNLIKELY(res < 0)) {
        HLC_LOG_ERROR("Copy remote shared memory name failed, ret=%d.", res);
        return res;
    }
    if (UNLIKELY(res = ShmRemoteMalloc(shm) != HLC_OK)) {
        HLC_LOG_ERROR("Apply remote shared memory failed.");
        return res;
    }

    return HLC_OK;
}

int HlcPing(const char *ip)
{
    RttStatistic *statistic = InitRttStatistic();
    if (UNLIKELY(statistic == NULL)) {
        return HLC_ERR;
    }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    SHM localShm = {0};  // 创建共享内存
    RETURN_CODE res = CreateLocalShm(&localShm, fd, ip, PING_SHM_NAME);
    if (UNLIKELY(res != HLC_OK)) {
        FREE_PTR(statistic);
        close(fd);
        return res;
    }

    SHM remoteShm = {0};  // 映射对端共享内存
    res = MapRemoteShm(&remoteShm, fd, ip, PONG_SHM_NAME);
    if (UNLIKELY(res != HLC_OK)) {
        ShmLocalFree(&localShm);
        FREE_PTR(statistic);
        close(fd);
        return res;
    }

    g_remoteLinkFlag = LINK_SUCCESS;
    struct timespec totalStartTime;
    if (UNLIKELY(clock_gettime(CLOCK_MONOTONIC, &totalStartTime) == -1)) {
        FreeResources(&localShm, &remoteShm, fd, statistic);
        HLC_LOG_ERROR("Get total start time failed.errno=%d", errno);
        return HLC_ERR;
    }
    HandlePing(&localShm, &remoteShm, statistic, ip, fd);
    struct timespec totalEndTime;
    if (UNLIKELY(clock_gettime(CLOCK_MONOTONIC, &totalEndTime) == -1)) {
        FreeResources(&localShm, &remoteShm, fd, statistic);
        HLC_LOG_ERROR("Get total end time failed.errno=%d", errno);
        return HLC_ERR;
    }
    uint64_t totalCostTime = (totalEndTime.tv_sec - totalStartTime.tv_sec) * SEC_TO_NSEC +
                             (totalEndTime.tv_nsec - totalStartTime.tv_nsec);
    PrintPingStatistic(totalCostTime, ip, statistic);
    if (g_remoteLinkFlag == LINK_SUCCESS) {
        *(int32_t*)(remoteShm.addr + WRITE_LOCATION) = (int32_t)LINK_DOWN;
    }
    FreeResources(&localShm, &remoteShm, fd, statistic);
    return HLC_OK;
}

int HlcPong(const char *ip)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    SHM localShm = {0};  // 创建共享内存
    RETURN_CODE res = CreateLocalShm(&localShm, fd, ip, PONG_SHM_NAME);
    if (UNLIKELY(res != HLC_OK)) {
        close(fd);
        return res;
    }
    SHM remoteShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, fd};
    res = snprintf_s(remoteShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%s",
        PING_SHM_NAME, ip);
    if (UNLIKELY(res < 0)) {
        HLC_LOG_ERROR("Copy remote shared memory name failed, ret=%d.", res);
        return res;
    }
    int32_t currSeqNum = 0;
    while (g_runningFlag == RUNNING) {
        // 读本端共享内存
        int32_t seqNum = *(int32_t*)(localShm.addr + WRITE_LOCATION);
        if (seqNum == (int32_t)LINK_DOWN) {
            *(int32_t*)(remoteShm.addr + WRITE_LOCATION) = (int32_t)LINK_RELEASE;
            ShmRemoteFree(&remoteShm);  // 解映射
            *(int32_t*)(localShm.addr + WRITE_LOCATION) = (int32_t)NO_LINK;
            g_remoteLinkFlag = NO_LINK;
            currSeqNum = 0;
            continue;
        }
        // 写对端共享内存
        if (currSeqNum < seqNum) {
            currSeqNum = seqNum;
            int nextSeqNum = currSeqNum + 1;
            if (UNLIKELY(res = WriteRemoteShm(&remoteShm, nextSeqNum))) {
                continue;
            }
        }
    }
    // 写远端标记位
    if (g_remoteLinkFlag  == LINK_SUCCESS) {
        *(int32_t*)(remoteShm.addr + WRITE_LOCATION) = (int32_t)LINK_RELEASE;
    }

    ShmRemoteFree(&remoteShm);  // 解映射
    uint8_t maxSleepTimes = 2; // 防止单独起pong进程等不到对端LINK_RELEASE信号
    while (*(int32_t*)(localShm.addr + WRITE_LOCATION) != LINK_RELEASE &&
          maxSleepTimes > 0) {
        usleep(SLEEP_INTERVAL);
        maxSleepTimes--;
    }
    ShmLocalFree(&localShm);  // 共享内存释放
    close(fd);
    return HLC_OK;
}

void HlcSignalHandler(int signum)
{
    // 停止轮询信号
    if (signum == SIGTERM) {
        g_runningFlag = SIGTERM_FLAG;
    }
    if (signum == SIGINT) {
        g_runningFlag = SIGINT_FLAG;
    }
    return;
}

int InitSignal()
{
    if (signal(SIGTERM, HlcSignalHandler) == SIG_ERR) {
        printf("Failed to caught signal SIGTERM.\n");
        return HLC_ERR;
    }
    if (signal(SIGINT, HlcSignalHandler) == SIG_ERR) {
        printf("Failed to caught signal SIGINT.\n");
        return HLC_ERR;
    }
    return HLC_OK;
}

int main(int argc, char *argv[])
{
    if (argc != PING_ARGC) {
        PrintHelp();
        return HLC_ERR;
    }

    int ret = HlcInit();
    if (ret != HLC_OK) {
        printf("HlcInit failed.\n");
        return HLC_ERR;
    }

    ret = InitSignal();
    if (ret != HLC_OK) {
        return HLC_ERR;
    }

    if (strcmp(argv[1], "ping") == 0) {
        if (IsIpv4Str(argv[IP_ARG]) != HLC_OK) {
            printf("Invalid ip\n");
            return HLC_ERR;
        }
        ret = HlcPing(argv[IP_ARG]);
        if (ret != HLC_OK) {
            printf("ping error.\n");
            return HLC_ERR;
        }
    } else if (strcmp(argv[1], "pong") == 0) {
        if (IsIpv4Str(argv[IP_ARG]) != HLC_OK) {
            printf("Invalid ip\n");
            return HLC_ERR;
        }
        ret = HlcPong(argv[IP_ARG]);
        if (ret != HLC_OK) {
            printf("pong error.\n");
            return HLC_ERR;
        }
    } else {
        PrintHelp();
        return HLC_ERR;
    }
    return HLC_OK;
}