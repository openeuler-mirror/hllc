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

#ifndef STATISTICS_H
#define STATISTICS_H

#include <sys/stat.h>
#include <sys/file.h>
#include <sys/time.h>
#include <stdio.h>
#include <errno.h>
#include "common.h"
#include "log.h"
#include "hlc_config.h"
#include "latency.h"
#include "latency_mgr.h"
#include "timer_mgr.h"
#include "ubr_mgr.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HLC_DELAY_FILE_BASE_NAME "delay_info"
#define HLC_LINK_FILE_BASE_NAME  "link_info"
#define HLC_UB_EVENT_FILE_BASE_NAME  "ub_event"
#define HLC_HEARTBEAT_FILE_BASE_NAME  "heartbeat"
#define HLC_STAT_FILE_EXTENSION ".txt"
#define HLC_FULL_DATA_FILE_BASE_NAME  "full_delay_info"
#define HLC_FULL_DATA_FILE_EXTENSION ".csv"
#define NUM_2 2
#define ONLY_PRINTF_FULL_DATA_NUM 10000

#define LOCK 1
#define UNLOCK 0

typedef struct TagStatTimerPara {
    char* fileName;
} StatTimerPara;

extern int g_delayFd;
extern int g_linkFd;
extern int g_ubeventFd;

int HlcStatInit(void);
void HlcStatDeInit(void);
void HlcStatResetLockAfterFork(void);
void HlcStatReArmAfterFork(void);
RETURN_CODE HlcPrintfLinkDelayInfo(const char *fileBaseName, const LatencyTaskType type, uint32_t fd);
RETURN_CODE HlcStatTimerCreate(const char *fileBaseName, const char* fileExtension);
RETURN_CODE HlcPrintfDelayStatInfo(FILE *delayFile);
RETURN_CODE HlcPrintfLinkInfo(FILE *delayFile);
RETURN_CODE HlcPrintfLatencyFullData(const LatencyTaskType type, const uint32_t fd, const char *fileDirPath);
RETURN_CODE HlcPrintfUbEventInfo(FILE *ubeventFile);

void *HlcPrintfDelayStatInfoCallBack(void *args);
void *HlcPrintfLinkInfoCallBack(void *args);
void *HLCPrintfUbEventCallBack(void *args);

void PrintfConnectDelay(uint32_t fd, LatencyTaskType type);
void PrintfCloseDelay(uint32_t fd, LatencyTaskType type);

#ifdef __cplusplus
}
#endif

#endif // STATISTICS_H