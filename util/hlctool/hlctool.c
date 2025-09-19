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
    double costMicroSec = (double)costTime / MSEC_TO_NSEC;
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
    printf("64 bytes from %s: seq=%d time=%.3f ms\n", ip, statistic->seqNum, costMicroSec);
}

static void PrintPingStatistic(uint64_t totalTime, const char *ip, RttStatistic *statistic)
{
    double totalCostMicroSec = totalTime / MSEC_TO_NSEC;
    if (g_runningFlag != SIGINT_FLAG) {
        return;
    }
    int32_t failedNum = statistic->seqNum - statistic->successNum;
    double lossRate = 0.0;
    if (statistic->seqNum != 0) {
        lossRate = (double)failedNum / statistic->seqNum * TO_PERCENT;
    }
    printf("\n--- %s ping statistics ---\n", ip);
    printf("%d packets transmitted, %d received, %.2f%% packet loss, time %.3f ms\n",
        statistic->seqNum, statistic->successNum, lossRate, totalCostMicroSec);
    if (statistic->seqNum != 0) {
        double avgRtt = 0.0;
        double varRtt = 0.0;
        avgRtt = statistic->sumRtt / statistic->seqNum;
        varRtt = statistic->sumRttSq / statistic->seqNum - (avgRtt * avgRtt);
        printf("rtt min/avg/max/mdev = %.3f/%.3f/%.3f/%.3f ms\n", statistic->minRtt, avgRtt, statistic->maxRtt, varRtt);
    }
}

static void ReadPingShm(SHM localShm, RttStatistic *statistic)
{
    uint32_t connectTimeout = 1;
    struct timespec startTime;
    if (UNLIKELY(clock_gettime(CLOCK_MONOTONIC, &startTime) == -1)) {
        HLC_LOG_ERROR("Get start time failed.errno=%d", errno);
        return;
    }
    while (connectTimeout != 0 && HasTimedOut(&startTime, connectTimeout) == HLC_OK) {
        int32_t recvNum = *(int32_t*)(localShm.addr + WRITE_LOCATION);
        if (recvNum > statistic->seqNum) {
            statistic->successNum++;
            statistic->isSuccess = true;
            return;
        }
    }
}

void HandlePing(SHM localShm, SHM remoteShm, RttStatistic *statistic, const char *ip, int fd)
{
    while (g_runningFlag == RUNNING) {
        uint64_t startTime = LatencyStart();
        statistic->seqNum++;
        *(int32_t*)(remoteShm.addr + WRITE_LOCATION) = statistic->seqNum;
        ReadPingShm(localShm, statistic);  // 读本端共享内存
        LatencyEnd(fd, PING_RTT_LATENCY, startTime);
        uint64_t costTime = LatencyPeekByType(PING_RTT_LATENCY, fd);
        HandleSinglePingRtt(costTime, ip, statistic);
        usleep(SLEEP_INTERVAL);
    }
}

int HlcPing(const char *ip)
{
    RttStatistic *statistic = (RttStatistic *)malloc(sizeof(RttStatistic));
    if (UNLIKELY(statistic == NULL)) {
        HLC_LOG_ERROR("Create statistic allocate memory failed.");
        return HLC_ERR;
    }
    errno_t err = memset_s(statistic, sizeof(RttStatistic), 0, sizeof(RttStatistic));
    if (err != EOK) {
        HLC_LOG_ERROR("Init RttStatistic failed.");
        FREE_PTR(statistic);
        return HLC_ERR;
    }
    statistic->minRtt = DBL_MAX;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    SHM localShm = {NULL, SHM_ALLOC_SIZE, 0, "pong_peer_ip", fd};  // 创建共享内存
    RETURN_CODE res = ShmLocalCalloc(&localShm);
    if (UNLIKELY(res != HLC_OK)) {
        HLC_LOG_ERROR("Ping apply locak shared memory failed.");
        FREE_PTR(statistic);
        close(fd);
        return res;
    }
    SHM remoteShm = {NULL, SHM_ALLOC_SIZE, 0, "ping_peer_ip", fd};  // 映射对端共享内存
    if (UNLIKELY(res = ShmRemoteMalloc(&remoteShm) != HLC_OK)) {
        HLC_LOG_ERROR("Ping apply remote shared memory failed.");
        ShmLocalFree(&localShm);
        FREE_PTR(statistic);
        close(fd);
        return res;
    }
    uint64_t totalStartTime = LatencyStart();
    HandlePing(localShm, remoteShm, statistic, ip, fd);
    LatencyEnd(fd, PING_TOTAL_RTT_LATENCY, totalStartTime);
    uint64_t totalCostTime = LatencyPeekByType(PING_TOTAL_RTT_LATENCY, fd);
    PrintPingStatistic(totalCostTime, ip, statistic);
    *(int32_t*)(remoteShm.addr + WRITE_LOCATION) = (int32_t){LINK_DOWN};
    ShmRemoteFree(&remoteShm);  // 解映射
    ShmLocalFree(&localShm);  // 共享内存释放
    close(fd);
    FREE_PTR(statistic);
    return HLC_OK;
}

static RETURN_CODE WriteRemoteShm(SHM *remoteShm, uint32_t nextSeqNum)
{
    // 映射对端共享内存
    if (g_remoteLinkFlag == NO_LINK) {
        if (UNLIKELY(ShmRemoteMalloc(remoteShm) != HLC_OK)) {
            HLC_LOG_ERROR("Pong apply remote shared memory failed.");
            return HLC_ERR;
        }
        g_remoteLinkFlag = LINK_SUCCESS;
    }
    *(int32_t*)(remoteShm->addr + WRITE_LOCATION) = nextSeqNum;
    return HLC_OK;
}

int HlcPong()
{
    // 创建共享内存
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    SHM localShm = {NULL, SHM_ALLOC_SIZE, 0, "ping_peer_ip", fd};
    RETURN_CODE res = ShmLocalCalloc(&localShm);
    if (UNLIKELY(res != HLC_OK)) {
        HLC_LOG_ERROR("Pong apply locak shared memory failed.");
        close(fd);
        return res;
    }
    SHM remoteShm = {NULL, SHM_ALLOC_SIZE, 0, "pong_peer_ip", fd};
    int32_t currSeqNum = 0;
    while (g_runningFlag == RUNNING) {
        // 读本端共享内存
        int32_t seqNum = *(int32_t*)(localShm.addr + WRITE_LOCATION);
        if (seqNum == (int32_t)LINK_DOWN) {
            ShmRemoteFree(&remoteShm);  // 解映射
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
        usleep(1);
    }
    ShmRemoteFree(&remoteShm);  // 解映射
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
        ret = HlcPong();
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