/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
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
#define HLC_STAT_FILE_EXTENSION ".txt"
#define HLC_FULL_DATA_FILE_BASE_NAME  "full_delay_info"
#define HLC_FULL_DATA_FILE_EXTENSION ".csv"
#define MAX_TIME_STRING_SIZE 32
#define MAX_FILE_PATH_SIZE 256
#define NUM_2 2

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
RETURN_CODE HlcPrintfLinkDelayInfo(const char *fileBaseName, const LatencyTaskType type, uint32_t fd);
RETURN_CODE HlcStatTimerCreate(const char *fileBaseName, const char* fileExtension);
RETURN_CODE HlcPrintfDelayStatInfo(FILE *delayFile);
RETURN_CODE HlcPrintfLinkInfo(FILE *delayFile);
RETURN_CODE IsPrintPeekTypes(int type);
RETURN_CODE HlcPrintfLatencyFullData(const LatencyTaskType type, const uint32_t fd, const char *fileDirPath);
RETURN_CODE HlcPrintfUbEventInfo(FILE *ubeventFile);

void *HlcPrintfDelayStatInfoCallBack(void *args);
void *HlcPrintfLinkInfoCallBack(void *args);
void *HLCPrintfUbEventCallBack(void *args);

void PrintfConnectDelay(uint32_t fd, LatencyTaskType type);
void PrintfCloseDelay(uint32_t fd, LatencyTaskType type);

#ifdef UT
STATIC RETURN_CODE HlcStatPathCreate(const char* filePath);
STATIC char* HlcGetTimeStr(char *timeStr, size_t size, const char* format);
STATIC RETURN_CODE BackupStatFile(const char* fileBaseName, const char* fileExtension);
STATIC RETURN_CODE OpenAndLockFile(const char *fileBaseName, FILE **filePtr, uint32_t isLock);
STATIC RETURN_CODE UnlockAndCloseFile(FILE **filePtr, uint32_t isLock);
#endif

#ifdef __cplusplus
}
#endif

#endif // STATISTICS_H