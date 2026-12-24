/*
 * Copyright (c) 2025-2026 Huawei Technologies Co., Ltd.
 *
 * HLC is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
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

void PrintHelp(void)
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
    double totalCostMicroSec = (double)totalTime / MSEC_TO_NSEC;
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
    uint64_t startTime = GetCurNanoSeconds();
    while (HasTimedOut(startTime, connectTimeout) == HLC_OK) {
        int32_t recvNum = *(int32_t*)(localShm->addr + WRITE_LOCATION);
        if (recvNum == (int32_t)LINK_DOWN) {
            (void)ShmRemoteFree(remoteShm);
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

static RETURN_CODE WriteRemoteShm(SHM *remoteShm, int32_t nextSeqNum)
{
    // 映射对端共享内存
    if (g_remoteLinkFlag == NO_LINK) {
        if (UNLIKELY(ShmRemoteMalloc(remoteShm) != HLC_OK)) {
            HLC_LOG_ERROR("apply remote shared memory failed.");
            return HLC_ERR;
        }
        g_remoteLinkFlag = LINK_SUCCESS;
    }
    if (UNLIKELY(remoteShm->addr == NULL)) {
        HLC_LOG_ERROR("remote shared memory addr is null.");
        return HLC_ERR;
    }
    *(int32_t*)(remoteShm->addr + WRITE_LOCATION) = nextSeqNum;
    return HLC_OK;
}

void HandlePing(SHM *localShm, SHM *remoteShm, RttStatistic *statistic, const char *ip, int fd)
{
    while (g_runningFlag == RUNNING) {
        uint64_t startTime = LatencyStart();
        // seqNum 接近 INT32_MAX 时饱和，避免有符号溢出（UB），且避免写入对端后成为负数
        if (statistic->seqNum < INT32_MAX) {
            statistic->seqNum++;
        } else {
            statistic->seqNum = INT32_MAX;
        }
        if (WriteRemoteShm(remoteShm, statistic->seqNum) != HLC_OK) {
            (void)usleep(SLEEP_INTERVAL);
            continue;
        }
        if (UNLIKELY(localShm->addr == NULL)) {
            (void)usleep(SLEEP_INTERVAL);
            continue;
        }
        int32_t linkFlag = *(int32_t*)(localShm->addr + WRITE_LOCATION);
        if (linkFlag == LINK_RELEASE) {
            if (UNLIKELY(remoteShm->addr == NULL)) {
                g_remoteLinkFlag = (int32_t)NO_LINK;
                break;
            }
            *(int32_t*)(remoteShm->addr + WRITE_LOCATION) = LINK_RELEASE;
            g_remoteLinkFlag = (int32_t)NO_LINK;
            break;
        }
        if (ReadPingShm(localShm, remoteShm, statistic) != HLC_OK) { // 读本端共享内存
            (void)usleep(SLEEP_INTERVAL);
            continue;
        }
        LatencyEnd(fd, PING_RTT_LATENCY, startTime);
        uint64_t costTime = LatencyPeekByType(PING_RTT_LATENCY, fd);
        HandleSinglePingRtt(costTime, ip, statistic);
        (void)usleep(SLEEP_INTERVAL);
    }
}

RttStatistic *InitRttStatistic(void)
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
        (void)usleep(SLEEP_INTERVAL);
    }
    (void)ShmRemoteFree(remoteShm); // 解映射
    (void)ShmLocalFree(localShm); // 共享内存释放
    (void)close(fd);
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
    if (fd < 0) {
        printf("Failed to create socket. errno=%d, err=%s.\n", errno, HLC_STRERROR(errno));
        FREE_PTR(statistic);
        return HLC_ERR;
    }
    SHM localShm = {0};  // 创建共享内存
    RETURN_CODE res = CreateLocalShm(&localShm, fd, ip, PING_SHM_NAME);
    if (UNLIKELY(res != HLC_OK)) {
        FREE_PTR(statistic);
        (void)close(fd);
        return res;
    }

    SHM remoteShm = {0};  // 映射对端共享内存
    res = MapRemoteShm(&remoteShm, fd, ip, PONG_SHM_NAME);
    if (UNLIKELY(res != HLC_OK)) {
        (void)ShmLocalFree(&localShm);
        FREE_PTR(statistic);
        (void)close(fd);
        return res;
    }

    g_remoteLinkFlag = LINK_SUCCESS;

    uint64_t totalStartTime = GetCurNanoSeconds();
    HandlePing(&localShm, &remoteShm, statistic, ip, fd);
    uint64_t totalEndTime = GetCurNanoSeconds();

    uint64_t totalCostTime = totalEndTime - totalStartTime;
    PrintPingStatistic(totalCostTime, ip, statistic);
    if (g_remoteLinkFlag == LINK_SUCCESS) {
        *(int32_t*)(remoteShm.addr + WRITE_LOCATION) = (int32_t)LINK_DOWN;
    }
    FreeResources(&localShm, &remoteShm, fd, statistic);
    return HLC_OK;
}

static RETURN_CODE HlcPongSetup(const char *ip, int *fd, SHM *localShm, SHM *remoteShm)
{
    *fd = socket(AF_INET, SOCK_STREAM, 0);
    if (*fd < 0) {
        printf("Failed to create socket. errno=%d, err=%s.\n", errno, HLC_STRERROR(errno));
        return HLC_ERR;
    }
    RETURN_CODE res = CreateLocalShm(localShm, *fd, ip, PONG_SHM_NAME);
    if (UNLIKELY(res != HLC_OK)) {
        (void)close(*fd);
        return res;
    }
    res = snprintf_s(remoteShm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
        "%s_%s", PING_SHM_NAME, ip);
    if (UNLIKELY(res < 0)) {
        HLC_LOG_ERROR("Copy remote shared memory name failed, ret=%d.", res);
        (void)ShmLocalFree(localShm);
        (void)close(*fd);
        return HLC_ERR;
    }
    return HLC_OK;
}

// Pong 主轮询循环：读本端序列号并写对端，规避忙等
static RETURN_CODE HlcPongPollLoop(SHM *localShm, SHM *remoteShm, int32_t *currSeqNum)
{
    while (g_runningFlag == RUNNING) {
        // 读本端共享内存
        int32_t seqNum = *(int32_t*)(localShm->addr + WRITE_LOCATION);
        if (seqNum == (int32_t)LINK_DOWN) {
            if (remoteShm->addr != NULL) {
                *(int32_t*)(remoteShm->addr + WRITE_LOCATION) = (int32_t)LINK_RELEASE;
                (void)ShmRemoteFree(remoteShm);  // 解映射
            }
            *(int32_t*)(localShm->addr + WRITE_LOCATION) = (int32_t)NO_LINK;
            g_remoteLinkFlag = NO_LINK;
            *currSeqNum = 0;
            continue;
        }
        // 写对端共享内存
        if (*currSeqNum < seqNum) {
            *currSeqNum = seqNum;
            int32_t nextSeqNum = (*currSeqNum >= INT32_MAX) ? INT32_MAX : *currSeqNum + 1;
            RETURN_CODE ret = WriteRemoteShm(remoteShm, nextSeqNum);
            if (UNLIKELY(ret != HLC_OK)) {
                continue;
            }
        } else {
            // 对端未更新序列号时仅做 CPU 让步，避免休眠引入额外时延
            asm volatile("yield");
        }
    }
    return HLC_OK;
}

// Pong 收尾：写远端释放标记并等待对端确认，随后释放资源
static void HlcPongTeardown(int *fd, SHM *localShm, SHM *remoteShm)
{
    // 写远端标记位
    if (g_remoteLinkFlag  == LINK_SUCCESS) {
        *(int32_t*)(remoteShm->addr + WRITE_LOCATION) = (int32_t)LINK_RELEASE;
    }

    (void)ShmRemoteFree(remoteShm);  // 解映射
    uint8_t maxSleepTimes = 2; // 防止单独起pong进程等不到对端LINK_RELEASE信号
    while (*(int32_t*)(localShm->addr + WRITE_LOCATION) != LINK_RELEASE &&
          maxSleepTimes > 0) {
        (void)usleep(SLEEP_INTERVAL);
        maxSleepTimes--;
    }
    (void)ShmLocalFree(localShm);  // 共享内存释放
    (void)close(*fd);
}

int HlcPong(const char *ip)
{
    int fd = -1;
    SHM localShm = {0}; // 创建共享内存
    SHM remoteShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, 0};
    RETURN_CODE res = HlcPongSetup(ip, &fd, &localShm, &remoteShm);
    if (UNLIKELY(res != HLC_OK)) {
        return res;
    }

    int32_t currSeqNum = 0;
    (void)HlcPongPollLoop(&localShm, &remoteShm, &currSeqNum);
    HlcPongTeardown(&fd, &localShm, &remoteShm);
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

int InitSignal(void)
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
