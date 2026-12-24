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
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sched.h>
#include "hlcparse.h"
#include "common.h"
#include "hlc.h"
#include "hlc_config.h"

#define PROCESS_PATH 256

static void BuildCpuCoreMask(cpu_set_t *newMask)
{
    if(newMask == NULL) {
        return;
    }
    CPU_ZERO(newMask);
    for (uint32_t i = 0; i < g_hlcConfig->timerCpuCores.arraySize; i++) {
        uint32_t core = g_hlcConfig->timerCpuCores.arrayList.intArray[i];
        if (core >= CPU_SETSIZE) {
            printf("Invalid timer cpu core %u, out of range [0, %d), ignored.\n", core, CPU_SETSIZE);
            continue;
        }
        CPU_SET(core, newMask);
    }
}

static void ReassignThreads(DIR *dir, uint32_t mainCore, pid_t mainTid, const cpu_set_t *newMask, uint32_t *pthNum)
{
    if(dir == NULL || newMask == NULL) {
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        char *endptr;
        pid_t tid = (pid_t)strtol(entry->d_name, &endptr, 10);  // 10进制
        if (endptr == entry->d_name || *endptr != '\0' || tid == mainTid) {
            continue;
        }

        cpu_set_t curCpuMask;
        if (sched_getaffinity(tid, sizeof(cpu_set_t), &curCpuMask) != 0) {
            printf("Failed to get affinity of thread tid=%d\n", tid);
            continue;
        }

        if (CPU_ISSET(mainCore, &curCpuMask)) {
            if (sched_setaffinity(tid, sizeof(cpu_set_t), newMask) == 0 && pthNum) {
                ++(*pthNum);
            }
        }
    }
}

static void ReassignThread()
{
    int cpu = sched_getcpu();
    printf("Current process run in core=%d\n", cpu);
    if (cpu < 0) {
        return;
    }
    uint32_t mainCore = (uint32_t)cpu;
    pid_t mainTid = getpid();
    char path[PROCESS_PATH] = {0};
    (void)snprintf_s(path, sizeof(path), sizeof(path) - 1, "/proc/%d/task", mainTid);
    DIR *dir = opendir(path);
    if (dir == NULL) {
        printf("Failed to open \"/proc/%d/task\", path=%s.\n", mainTid, path);
        return;
    }

    if (g_hlcConfig == NULL || g_hlcConfig->timerCpuCores.arrayList.intArray == NULL) {
        printf("Hlc config Module is not initialized.\n");
        (void)closedir(dir);
        return;
    }

    cpu_set_t newMask;
    uint32_t pthNum = 0;
    BuildCpuCoreMask(&newMask);
    ReassignThreads(dir, mainCore, mainTid, &newMask, &pthNum);
    (void)closedir(dir);
    printf("%u threads are reassigned to the hlc timer cores.\n", pthNum);
}

int main(int argc, char *argv[])
{
    (void)pthread_setname_np(pthread_self(), "hlcperf_main");
    int ret = HlcInit();
    if (ret != HLC_OK) {
        printf("HlcInit failed.\n");
        return HLC_ERR;
    } else {
        printf("HlcInit success.\n");
        printf("Current PID=%d\n", getpid());
    }
    ReassignThread();
    ret = ParseArgument(argc, argv);
    if (ret == HLC_ERR) {
        PrintHelp();
        return HLC_ERR;
    }
    return HLC_OK;
}
