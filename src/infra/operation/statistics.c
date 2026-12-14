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
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include "thread_lock.h"
#include "ub_event_cb.h"
#include "shm_def.h"
#include "statistics_util.h"
#include "statistics.h"

STATIC void SanitizeControlChars(const char *src, char *dst, size_t dstLen);

pthread_mutex_t g_fileWriteMutex = PTHREAD_MUTEX_INITIALIZER;
int g_delayFd = 0;
int g_linkFd = 0;
int g_ubeventFd = 0;
LatencyTaskStat* g_printfTaskStats = NULL;
uint32_t g_maxSize = 0;

STATIC RETURN_CODE HlcStatPathCreate(const char* filePath)
{
    struct stat st;
    if (lstat(filePath, &st) == 0) {
        if (S_ISLNK(st.st_mode)) {
            HLC_LOG_ERROR("Statistics path is a symbolic link. path=%s.", filePath);
            return HLC_ERR;
        }
        if (S_ISDIR(st.st_mode)) {
            return HLC_OK;
        }
        HLC_LOG_ERROR("Statistics path is not a directory. path=%s.", filePath);
        return HLC_ERR;
    }

    int ret = mkdir(filePath, 0750);
    if (ret != 0) {
        if (errno != EEXIST) {
            HLC_LOG_ERROR("Create hlc statistics directory failed, errno=%d.", errno);
            return HLC_ERR;
        }
        if (lstat(filePath, &st) != 0 || S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
            HLC_LOG_ERROR("Statistics path is not a real directory. path=%s.", filePath);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

STATIC RETURN_CODE UnlockAndCloseFile(FILE **filePtr, uint32_t isLock)
{
    RETURN_CODE ret = HLC_OK;
    if (filePtr != NULL && *filePtr != NULL) {
        if (fclose(*filePtr) != 0) {
            HLC_LOG_ERROR("HLC file close failed, errno=%d", errno);
            ret = HLC_ERR;
        }
        *filePtr = NULL;

        if (isLock == LOCK) {
            if (pthread_mutex_unlock(&g_fileWriteMutex) != 0) {
                HLC_LOG_ERROR("Failed to unlock mutex, errno=%d", errno);
                ret = HLC_ERR;
            }
        }
    }
    return ret;
}

STATIC RETURN_CODE BackupStatFile(const char* fileBaseName, const char* fileExtension)
{
    char oldFilePath[MAX_FILE_PATH_SIZE] = {0};
    int result = snprintf_s(oldFilePath, sizeof(oldFilePath), sizeof(oldFilePath) - 1, "%s/%s%s",
        HLC_STATISTICS_PATH, fileBaseName, fileExtension);
    if (result < 0) {
        HLC_LOG_ERROR("Failed to format old file path. Buffer overflow.");
        return HLC_ERR;
    }

    struct stat st;
    if (stat(oldFilePath, &st) != 0) {
        return HLC_OK;
    }

    char timeStr[MAX_TIME_STRING_SIZE] = {0};
    if (HlcGetTimeStr(timeStr, sizeof(timeStr), "%Y%m%d%H%M%S") == NULL) {
        HLC_LOG_ERROR("Failed to get time string");
        return HLC_ERR;
    }

    char newFilePath[MAX_FILE_PATH_SIZE] = {0};
    result = snprintf_s(newFilePath, sizeof(newFilePath), sizeof(newFilePath) - 1, "%s/%s_%s%s",
        HLC_STATISTICS_PATH, fileBaseName, timeStr, fileExtension);
    if (result < 0) {
        HLC_LOG_ERROR("Failed to format new file path. Buffer overflow.");
        return HLC_ERR;
    }

    if (rename(oldFilePath, newFilePath) != 0) {
        HLC_LOG_ERROR("Failed to rename %s to %s, errno=%d.", oldFilePath, newFilePath, errno);
        return HLC_ERR;
    }

    return HLC_OK;
}

STATIC RETURN_CODE OpenAndLockFile(const char *fileBaseName, FILE **filePtr, uint32_t isLock)
{
    char statFilePath[MAX_FILE_PATH_SIZE] = {0};
    pid_t pid = getpid();
    int result = snprintf_s(statFilePath, sizeof(statFilePath), sizeof(statFilePath) - 1, "%s/%s_%d%s",
        HLC_STATISTICS_PATH, fileBaseName, pid, HLC_STAT_FILE_EXTENSION);
    if (result < 0) {
        HLC_LOG_ERROR("Failed to format file path. Buffer overflow.");
        return HLC_ERR;
    }

    uint32_t isLocked = 0;
    if (isLock == LOCK) {
        if (pthread_mutex_lock(&g_fileWriteMutex) != 0) {
            HLC_LOG_ERROR("Failed to lock mutex");
            return HLC_ERR;
        }
        isLocked = 1;
    }

    int statFd = open(statFilePath, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    if (statFd < 0) {
        if (isLocked == 1) {
            if (pthread_mutex_unlock(&g_fileWriteMutex) != 0) {
                HLC_LOG_ERROR("Failed to unlock mutex");
            }
        }
        HLC_LOG_ERROR("Failed to open %s, errno=%d", fileBaseName, errno);
        return HLC_ERR;
    }

    *filePtr = fdopen(statFd, "a");
    if (*filePtr == NULL) {
        (void)close(statFd);
        if (isLocked == 1) {
            if (pthread_mutex_unlock(&g_fileWriteMutex) != 0) {
                HLC_LOG_ERROR("Failed to unlock mutex");
            }
        }
        HLC_LOG_ERROR("Failed to open %s, errno=%d", fileBaseName, errno);
        return HLC_ERR;
    }
    return HLC_OK;
}

static void FreeFullDataInfo(LatencyTaskStat **taskStat)
{
    if (*taskStat == NULL) {
        return;
    }
    for (LatencyTaskType type = 0; type < LATENCY_TASK_TYPE_NUM; type++) {
        if (LATENCY_TYPE_ATTR[type].runtimeSlotSize == 1) {
            continue;
        }
        LatencyTaskStat *currentStat = *taskStat + type;
        if (currentStat == NULL || currentStat->slots == NULL) {
            continue;
        }
        FREE_PTR(currentStat->slots);
    }
}

static RETURN_CODE HlcPrintfFullData(uint32_t fd)
{
    char fileDirPath[MAX_FILE_PATH_SIZE] = {0};
    pid_t pid = getpid();
    int ret = snprintf_s(fileDirPath, sizeof(fileDirPath), sizeof(fileDirPath) - 1, "%s/%s_%d",
        HLC_STATISTICS_PATH, HLC_FULL_DATA_FILE_BASE_NAME, pid);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to format full data file dir path. Buffer overflow.");
        return HLC_ERR;
    }

    if (HlcPrintfLatencyFullData(LATENCY_TASK_TYPE_NUM, fd, fileDirPath) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        HLC_LOG_ERROR("Failed to printf full data");
        return HLC_ERR;
    }

    return HLC_OK;
}

static RETURN_CODE AcquireFullDelayData(LatencyTaskStat **taskStat, uint32_t fd, uint32_t *maxsize)
{
    if (*taskStat == NULL) {
        HLC_LOG_ERROR("Failed to create space for taskStat. errno=%d.", errno);
        return HLC_ERR;
    }

    for (LatencyTaskType type = 0; type < LATENCY_TASK_TYPE_NUM; type++) {
        if (LATENCY_TYPE_ATTR[type].runtimeSlotSize == 1) {
            continue;
        }
        uint32_t size = 0;
        LatencyStatSlot *slot = LatencyPopFullData(type, fd, &size);
        if (slot == NULL || size == 0) {
            continue;
        }
        *maxsize = (size > *maxsize) ? size : *maxsize;
        (*taskStat)[type].slots = slot;
        (*taskStat)[type].capacity = size;
    }

    return HLC_OK;
}

static RETURN_CODE HlcPrintfDelayStat(FILE *delayFile, uint32_t fd)
{
    char timeStr[MAX_TIME_STRING_SIZE] = {0};
    if (HlcGetTimeStr(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S") == NULL) {
        HLC_LOG_ERROR("Failed to get time string");
        return HLC_ERR;
    }

    for (LatencyTaskType type = 0; type < LATENCY_TASK_TYPE_NUM; type++) {
        if (LATENCY_TYPE_ATTR[type].runtimeSlotSize == 1) {
            continue;
        }

        uint32_t size = g_printfTaskStats[type].capacity;
        LatencyStatSlot *slot = g_printfTaskStats[type].slots;
        if (slot == NULL) {
            continue;
        }

        LatencyPercentileData data = {0};
        RETURN_CODE ret = LatencyFetchByPercentile(slot, size, &data);
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to fetch percentile data ret=%d.", ret);
            return ret;
        }

        uint64_t delayDataAvg = LatencyFetchAvg(slot, size);
        if (delayDataAvg == 0) {
            continue;
        }
        const char* typeName = LATENCY_TYPE_ATTR[type].name;
        if (type == TCP_RTT_LATENCY || type == UDP_RTT_LATENCY || type == TCP_RTT_V_LATENCY ||
            type == UBR_RTT_LATENCY || type == UDP_MULTI_RTT_LATENCY) {
            if (fprintf(delayFile, "[%s][HLC][%u][%s%s]%s=%lu(ns), %s=%lu(ns), %s=%lu(ns), %s=%lu(ns), %s=%lu(ns)\n",
                timeStr, fd, "1/2", typeName, "P50", data.p50/NUM_2, "P90", data.p90/NUM_2, "P95", data.p95/NUM_2,
                "P99", data.p99/NUM_2, "AVG", delayDataAvg/NUM_2) < 0) {
                HLC_LOG_ERROR("Failed to write to delay file, errno=%d", errno);
                return HLC_ERR;
            }
        } else {
            if (fprintf(delayFile, "[%s][HLC][%u][%s]%s=%lu(ns), %s=%lu(ns), %s=%lu(ns), %s=%lu(ns), %s=%lu(ns)\n",
                timeStr, fd, typeName, "P50", data.p50, "P90", data.p90, "P95", data.p95,
                "P99", data.p99, "AVG", delayDataAvg) < 0) {
                HLC_LOG_ERROR("Failed to write to delay file, errno=%d", errno);
                return HLC_ERR;
            }
        }
    }

    return HLC_OK;
}

RETURN_CODE HlcPrintfDelayStatInfo(FILE *delayFile)
{
    if (delayFile == NULL) {
        HLC_LOG_ERROR("Failed to open delay file");
        return HLC_ERR;
    }

    g_printfTaskStats = calloc(LATENCY_TASK_TYPE_NUM, sizeof(LatencyTaskStat));
    if (g_printfTaskStats == NULL) {
        HLC_LOG_ERROR("Failed to create space for taskStat. errno=%d.", errno);
        return HLC_ERR;
    }
    for (uint32_t fd = 0; fd < g_hlcConfig->maxSystemFd; fd++) {
        if (g_latencyStats[fd].tasks == NULL) {
            continue;
        }

        g_maxSize = 0;
        if (memset_s(g_printfTaskStats, sizeof(LatencyTaskStat) * LATENCY_TASK_TYPE_NUM,
            0, sizeof(LatencyTaskStat) * LATENCY_TASK_TYPE_NUM) != EOK) {
            HLC_LOG_ERROR("Failed to memset_s g_printfTaskStats");
            FreeFullDataInfo(&g_printfTaskStats);
            FREE_PTR(g_printfTaskStats);
            return HLC_ERR;
        }
        if (UNLIKELY(AcquireFullDelayData(&g_printfTaskStats, fd, &g_maxSize) != HLC_OK)) {
            HLC_LOG_ERROR("Failed to acquire full delay data");
            FreeFullDataInfo(&g_printfTaskStats);
            FREE_PTR(g_printfTaskStats);
            return HLC_ERR;
        }

        if (UNLIKELY(HlcPrintfFullData(fd) != HLC_OK)) {
            HLC_LOG_ERROR("Failed to printf full data");
            FreeFullDataInfo(&g_printfTaskStats);
            FREE_PTR(g_printfTaskStats);
            return HLC_ERR;
        }
        if (g_hlcConfig->latencyStatNum <= ONLY_PRINTF_FULL_DATA_NUM) {
            if (UNLIKELY(HlcPrintfDelayStat(delayFile, fd) != HLC_OK)) {
                HLC_LOG_ERROR("Failed to printf delay stat");
                FreeFullDataInfo(&g_printfTaskStats);
                FREE_PTR(g_printfTaskStats);
                return HLC_ERR;
            }
        }

        FreeFullDataInfo(&g_printfTaskStats);
    }
    FREE_PTR(g_printfTaskStats);
    return HLC_OK;
}

void *HlcPrintfDelayStatInfoCallBack(void *args)
{
    UNREFERENCE_PARAM(args);
    if (g_hlcConfig == NULL || g_hlcConfig->statPrintfSwitch != STAT_UP) {
        DeleteTimer((uint32_t)g_delayFd);
        return NULL;
    }
    const char *statFileName = HLC_DELAY_FILE_BASE_NAME;
    FILE *statFile = NULL;
    if (OpenAndLockFile(statFileName, &statFile, LOCK) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_delayFd);
        HLC_LOG_ERROR("Failed to open to delay file");
        return NULL;
    }

    if (HlcPrintfDelayStatInfo(statFile) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_delayFd);
        if (UnlockAndCloseFile(&statFile, LOCK) != HLC_OK) {
            HLC_LOG_ERROR("Failed to unlock or close delay file");
        }
        HLC_LOG_ERROR("Failed to printf to delay file");
        return NULL;
    }

    if (UnlockAndCloseFile(&statFile, LOCK) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_delayFd);
        HLC_LOG_ERROR("Failed to unlock or close delay file");
        return NULL;
    }
    return NULL;
}

// 清理对端可控字符串中的控制字符，防止统计文件/日志注入
STATIC void SanitizeControlChars(const char *src, char *dst, size_t dstLen)
{
    if (src == NULL || dst == NULL || dstLen == 0) {
        return;
    }
    for (size_t i = 0; i < dstLen - 1; i++) {
        unsigned char ch = (unsigned char)src[i];
        if (ch == '\0') {
            dst[i] = '\0';
            return;
        }
        if (ch < 0x20 || ch == 0x7f) {
            dst[i] = '_';
        } else {
            dst[i] = (char)ch;
        }
    }
    dst[dstLen - 1] = '\0';
}

static RETURN_CODE PrintfListenerInfo(FILE *linkFile, char* timeStr)
{
    if (g_ubrMgr.listenerNum == 0) {
        return HLC_OK;
    }

    if (fprintf(linkFile, "[%s][HLC]current listener total num =%u\n", timeStr, g_ubrMgr.listenerNum) < 0) {
        HLC_LOG_ERROR("Failed to write to link file");
        return HLC_ERR;
    }

    for (uint32_t i = 0; i < g_hlcConfig->ubrMaxListenerNum; i++) {
        if (g_ubrMgr.listenerMgrUnitStatus[i] == UBR_MGR_UNIT_USED) {
            char safeName[SHM_MAX_NAME_BUFF_LEN] = {0};
            SanitizeControlChars(g_ubrMgr.listenerMgr[i].listenerShm.name, safeName, sizeof(safeName));
            if (fprintf(linkFile, "[%s][HLC]listenername=%s\n", timeStr, safeName) < 0) {
                HLC_LOG_ERROR("Failed to write to link file");
                return HLC_ERR;
            }
        }
    }

    return HLC_OK;
}

RETURN_CODE HlcPrintfLinkInfo(FILE *linkFile)
{
    char timeStr[MAX_TIME_STRING_SIZE] = {0};
    if (HlcGetTimeStr(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S") == NULL) {
        HLC_LOG_ERROR("Failed to get time string");
        return HLC_ERR;
    }

    if (PrintfListenerInfo(linkFile, timeStr) != HLC_OK) {
        HLC_LOG_ERROR("ListenerInfo failed to write to link file");
        return HLC_ERR;
    }

    if (g_linkInfoMgr.linkNum == 0) {
        return HLC_OK;
    }
    if (fprintf(linkFile, "[%s][HLC]current link total num =%u\n", timeStr, g_linkInfoMgr.linkNum) < 0) {
        HLC_LOG_ERROR("Failed to write to link file");
        return HLC_ERR;
    }

    if (g_linkInfoMgr.linkMgrUnitStatus == NULL) {
        HLC_LOG_ERROR("linkMgrUnitStatus is null");
        return HLC_ERR;
    }

    for (uint32_t i = 0; i < g_hlcConfig->ubrMaxManagedNum; i++) {
        if (g_linkInfoMgr.linkMgrUnitStatus[i] == UBR_MGR_UNIT_USED) {
            char safeConnectName[SHM_MAX_NAME_BUFF_LEN] = {0};
            char safeListenerName[SHM_MAX_NAME_BUFF_LEN] = {0};
            SanitizeControlChars(g_linkInfoMgr.allLinkInfo[i].connectName, safeConnectName, sizeof(safeConnectName));
            SanitizeControlChars(g_linkInfoMgr.allLinkInfo[i].listenerName, safeListenerName, sizeof(safeListenerName));
            if (fprintf(linkFile, "[%s][HLC]Connect ip address=%s, Accept listener ip address=%s\n",
                timeStr, safeConnectName, safeListenerName) < 0) {
                HLC_LOG_ERROR("Failed to write to link file");
                return HLC_ERR;
            }
        }
    }

    return HLC_OK;
}

void *HlcPrintfLinkInfoCallBack(void *args)
{
    UNREFERENCE_PARAM(args);
    if (g_hlcConfig == NULL || g_hlcConfig->statPrintfSwitch != STAT_UP) {
        DeleteTimer((uint32_t)g_linkFd);
        return NULL;
    }
    const char *statFileName = HLC_LINK_FILE_BASE_NAME;
    FILE *statFile = NULL;
    if (OpenAndLockFile(statFileName, &statFile, UNLOCK) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_linkFd);
        HLC_LOG_ERROR("Failed to open to link file");
        return NULL;
    }

    if (HlcPrintfLinkInfo(statFile) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_linkFd);
        if (UnlockAndCloseFile(&statFile, UNLOCK) != HLC_OK) {
            HLC_LOG_ERROR("Failed to unlock or close link file");
        }
        HLC_LOG_ERROR("Failed to printf to link file");
        return NULL;
    }

    if (UnlockAndCloseFile(&statFile, UNLOCK) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_linkFd);
        HLC_LOG_ERROR("Failed to unlock or close link file");
        return NULL;
    }
    return NULL;
}

RETURN_CODE HlcPrintfUbEventInfo(FILE *ubeventFile)
{
    if (ubeventFile == NULL) {
        return HLC_ERR;
    }

    char timeStr[MAX_TIME_STRING_SIZE] = {0};
    if (HlcGetTimeStr(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S") == NULL) {
        HLC_LOG_ERROR("Failed to get time string");
        return HLC_ERR;
    }

    if (g_ubEventCnt == 0) {
        return HLC_OK;
    }
    if (fprintf(ubeventFile, "[%s][HLC]UB fault event total num = %lu.\n", timeStr, g_ubEventCnt) < 0) {
        HLC_LOG_ERROR("Failed to write to ubevent statistic file");
        return HLC_ERR;
    }
    return HLC_OK;
}

void *HLCPrintfUbEventCallBack(void *args)
{
    UNREFERENCE_PARAM(args);
    if (g_hlcConfig == NULL || g_hlcConfig->statPrintfSwitch != STAT_UP) {
        DeleteTimer((uint32_t)g_ubeventFd);
        return NULL;
    }
    const char *statFileName = HLC_UB_EVENT_FILE_BASE_NAME;
    FILE *statFile = NULL;
    if (OpenAndLockFile(statFileName, &statFile, UNLOCK) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_ubeventFd);
        HLC_LOG_ERROR("Failed to open to ubevent statistic file");
        return NULL;
    }

    if (HlcPrintfUbEventInfo(statFile) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_ubeventFd);
        if (UnlockAndCloseFile(&statFile, UNLOCK) != HLC_OK) {
            HLC_LOG_ERROR("Failed to unlock or close ubevent statistic file");
        }
        HLC_LOG_ERROR("Failed to printf to ubevent statistic file");
        return NULL;
    }

    if (UnlockAndCloseFile(&statFile, UNLOCK) != HLC_OK) {
        g_hlcConfig->statPrintfSwitch = STAT_OFF;
        DeleteTimer((uint32_t)g_ubeventFd);
        HLC_LOG_ERROR("Failed to unlock or close ubevent statistic file");
        return NULL;
    }
    return NULL;
}

RETURN_CODE HlcStatTimerCreate(const char *fileBaseName, const char* fileExtension)
{
    if (BackupStatFile(fileBaseName, fileExtension) != HLC_OK) {
        HLC_LOG_ERROR("Failed to backup %s%s file", fileBaseName, fileExtension);
        return HLC_ERR;
    }

    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = g_hlcConfig->statPrintfCycle, .tv_nsec = 0},
        .it_value = {.tv_sec = g_hlcConfig->statPrintfCycle, .tv_nsec = 0}
    };
    if (strcmp(fileBaseName, HLC_DELAY_FILE_BASE_NAME) == 0) {
        g_delayFd = TimerStart(&timeSpec, HlcPrintfDelayStatInfoCallBack, NULL, NULL);
        if (g_delayFd < 0) {
            HLC_LOG_ERROR("Failed to start delay timer");
            return HLC_ERR;
        }
    } else if (strcmp(fileBaseName, HLC_LINK_FILE_BASE_NAME) == 0) {
        g_linkFd = TimerStart(&timeSpec, HlcPrintfLinkInfoCallBack, NULL, NULL);
        if (g_linkFd < 0) {
            HLC_LOG_ERROR("Failed to start link timer");
            return HLC_ERR;
        }
    } else if (strcmp(fileBaseName, HLC_UB_EVENT_FILE_BASE_NAME) == 0) {
        g_ubeventFd = TimerStart(&timeSpec, HLCPrintfUbEventCallBack, NULL, NULL);
        if (g_ubeventFd < 0) {
            HLC_LOG_ERROR("Failed to start ubevent statistic timer");
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

void HlcStatResetLockAfterFork(void)
{
    (void)pthread_mutex_init(&g_fileWriteMutex, NULL);
}

/* fork 后子进程只保留调用线程，父进程的统计 timer fd 已被 TimerReinitAfterFork 回收。
 * 父进程已开启统计时，子进程需要重新创建统计定时器，否则 delay/link/ub_event 统计停止。
 * 注意：必须在子进程 timer 模块懒重建之后调用（本函数内部 TimerStart 会触发重建）。 */
void HlcStatReArmAfterFork(void)
{
    if (g_hlcConfig == NULL || g_hlcConfig->statPrintfSwitch != STAT_UP) {
        return;
    }
    if (g_delayFd < 0 && g_linkFd < 0 && g_ubeventFd < 0) {
        return;
    }
    g_delayFd = -1;
    g_linkFd = -1;
    g_ubeventFd = -1;
    if (HlcStatPathCreate(HLC_STATISTICS_PATH) != HLC_OK) {
        return;
    }
    if (HlcStatTimerCreate(HLC_DELAY_FILE_BASE_NAME, HLC_STAT_FILE_EXTENSION) != HLC_OK) {
        return;
    }
    if (HlcStatTimerCreate(HLC_LINK_FILE_BASE_NAME, HLC_STAT_FILE_EXTENSION) != HLC_OK) {
        DeleteTimerSafe((uint32_t)g_delayFd);
        g_delayFd = -1;
        return;
    }
    if (HlcStatTimerCreate(HLC_UB_EVENT_FILE_BASE_NAME, HLC_STAT_FILE_EXTENSION) != HLC_OK) {
        DeleteTimerSafe((uint32_t)g_delayFd);
        DeleteTimerSafe((uint32_t)g_linkFd);
        g_delayFd = -1;
        g_linkFd = -1;
    }
}

int HlcStatInit(void)
{
    HLC_LOG_INFO("Hlc statistics init start.");

    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("HlcStatInit config is null, not init");
        return HLC_ERR;
    }

    if (g_hlcConfig->statPrintfSwitch != STAT_UP) {
        return HLC_OK;
    }

    if (HlcStatPathCreate(HLC_STATISTICS_PATH) != HLC_OK) {
        HLC_LOG_ERROR("Hlc create statistics path failed.");
        return HLC_ERR;
    }

    if (HlcStatTimerCreate(HLC_DELAY_FILE_BASE_NAME, HLC_STAT_FILE_EXTENSION) != HLC_OK) {
        HLC_LOG_ERROR("Hlc create delay timer failed.");
        return HLC_ERR;
    }

    if (HlcStatTimerCreate(HLC_LINK_FILE_BASE_NAME, HLC_STAT_FILE_EXTENSION) != HLC_OK) {
        DeleteTimerSafe((uint32_t)g_delayFd);
        HLC_LOG_ERROR("Hlc create link timer failed.");
        return HLC_ERR;
    }

    if (HlcStatTimerCreate(HLC_UB_EVENT_FILE_BASE_NAME, HLC_STAT_FILE_EXTENSION) != HLC_OK) {
        DeleteTimerSafe((uint32_t)g_delayFd);
        DeleteTimerSafe((uint32_t)g_linkFd);
        HLC_LOG_ERROR("Hlc create ubevent statistic timer failed.");
        return HLC_ERR;
    }

    HLC_LOG_INFO("Init hlc stat module success.");
    return HLC_OK;
}

void HlcStatDeInit(void)
{
    if (g_linkFd >= 0) {
        DeleteTimerSafe((uint32_t)g_linkFd);
        g_linkFd = -1;
    }

    if (g_delayFd >= 0) {
        DeleteTimerSafe((uint32_t)g_delayFd);
        g_delayFd = -1;
    }

    if (g_ubeventFd >= 0) {
        DeleteTimerSafe((uint32_t)g_ubeventFd);
        g_ubeventFd = -1;
    }
}

RETURN_CODE HlcPrintfLinkDelayInfo(const char *fileBaseName, const LatencyTaskType type, uint32_t fd)
{
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("HlcStatInit config is null");
        return HLC_ERR;
    }

    if (g_hlcConfig->statPrintfSwitch != STAT_UP) {
        return HLC_OK;
    }

    if (LATENCY_TYPE_ATTR[type].runtimeSlotSize != 1) {
        HLC_LOG_ERROR("Printf type error=%d", type);
        return HLC_ERR;
    }

    uint32_t size = 0;
    LatencyStatSlot *slot = LatencyPopFullData(type, fd, &size);
    uint64_t latencyData = LatencyPeek(slot);
    if (latencyData == 0) {
        FREE_PTR(slot);
        return HLC_OK;
    }

    FILE *statFile = NULL;
    char timeStr[MAX_TIME_STRING_SIZE] = {0};
    if (HlcGetTimeStr(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S") == NULL) {
        HLC_LOG_ERROR("Failed to get time string");
        FREE_PTR(slot);
        return HLC_ERR;
    }

    if (OpenAndLockFile(fileBaseName, &statFile, LOCK) != HLC_OK) {
        HLC_LOG_ERROR("Failed to open to link file");
        FREE_PTR(slot);
        return HLC_ERR;
    }

    const char* typeName = LATENCY_TYPE_ATTR[type].name;
    if (fprintf(statFile, "[%s][HLC][%u][%s]%lu(ns)\n", timeStr, fd, typeName, latencyData) < 0) {
        if (UnlockAndCloseFile(&statFile, LOCK) != HLC_OK) {
            HLC_LOG_ERROR("Failed to unlock or close delay file");
        }
        HLC_LOG_ERROR("Failed to write to delay file=%s", typeName);
        FREE_PTR(slot);
        return HLC_ERR;
    }

    if (UnlockAndCloseFile(&statFile, LOCK) != HLC_OK) {
        HLC_LOG_ERROR("Failed to unlock or close delay file");
        FREE_PTR(slot);
        return HLC_ERR;
    }
    FREE_PTR(slot);
    return HLC_OK;
}

static RETURN_CODE ClearFreeDelay(uint32_t fd, LatencyTaskType type)
{
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("HlcStatInit config is null");
        return HLC_ERR;
    }

    if (LATENCY_TYPE_ATTR[type].runtimeSlotSize != 1) {
        HLC_LOG_ERROR("Printf type error=%d", type);
        return HLC_ERR;
    }
    uint32_t size = 0;
    LatencyStatSlot *slot = LatencyPopFullData(type, fd, &size);
    FREE_PTR(slot);
    return HLC_OK;
}

void PrintfConnectDelay(uint32_t fd, LatencyTaskType type)
{
    if (type < 0 || type >= LATENCY_TASK_TYPE_NUM) {
        return;
    }
    if (HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, type, fd) != HLC_OK) {
        HLC_LOG_WARN("Print connect %s delay info failed.\n", LATENCY_TYPE_ATTR[type].name);
        return;
    }

    if (HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, SHM_LOCAL_MALLOC_LATENCY, fd) != HLC_OK) {
        HLC_LOG_WARN("Print connect SHM_LOCAL_MALLOC_LATENCY delay info failed.\n");
        return;
    }

    if (HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, SHM_REMOTE_MALLOC_LATENCY, fd) != HLC_OK) {
        HLC_LOG_WARN("Print connect SHM_REMOTE_MALLOC_LATENCY delay info failed.\n");
        return;
    }

    if (ClearFreeDelay(fd, SHM_REMOTE_FREE_LATENCY) != HLC_OK) {
        HLC_LOG_WARN("Print Clear free delay info failed.\n");
    }
    return;
}

void PrintfCloseDelay(uint32_t fd, LatencyTaskType type)
{
    if (type < 0 || type >= LATENCY_TASK_TYPE_NUM) {
        return;
    }
    if (HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, type, fd) != HLC_OK) {
        HLC_LOG_WARN("Print close %s delay info failed.\n", LATENCY_TYPE_ATTR[type].name);
    }

    if (HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, SHM_REMOTE_FREE_LATENCY, fd) != HLC_OK) {
        HLC_LOG_WARN("Print close SHM_REMOTE_FREE_LATENCY delay info failed.\n");
    }

    if (HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, SHM_LOCAL_FREE_LATENCY, fd) != HLC_OK) {
        HLC_LOG_WARN("Print close SHM_LOCAL_FREE_LATENCY delay info failed.\n");
    }

    return;
}

static RETURN_CODE PrintfFullDataInfoByType(FILE *file, const LatencyTaskType type,
    const uint32_t fd, const uint32_t isFileExist)
{
    uint32_t size = 0;
    LatencyStatSlot *slot = LatencyPopFullData(type, fd, &size);
    if (slot == NULL || size == 0) {
        FREE_PTR(slot);
        return HLC_OK;
    }

    if (isFileExist == 0 && fprintf(file, "%s\n", LATENCY_TYPE_ATTR[type].name) < 0) {
        HLC_LOG_ERROR("Failed to write to full data file");
        FREE_PTR(slot);
        return HLC_ERR;
    }

    for (uint32_t i = 0; i < size; i++) {
        if (slot[i].latency == 0) {
            continue;
        }
        if (fprintf(file, "%lu\n", slot[i].latency) < 0) {
            HLC_LOG_ERROR("Failed to write to full data file");
            FREE_PTR(slot);
            return HLC_ERR;
        }
    }
    FREE_PTR(slot);
    return HLC_OK;
}

static RETURN_CODE PrintfHeaderInfo(char *buffer, const LatencyTaskType type)
{
    if (*buffer == 0) {
        if (snprintf_s(buffer, MAX_FILE_PATH_SIZE, MAX_FILE_PATH_SIZE-1,
            "%s", LATENCY_TYPE_ATTR[type].name) < 0) {
            HLC_LOG_ERROR("Failed to format full data file path. Buffer overflow.");
            return HLC_ERR;
        }
        return HLC_OK;
    }

    if (snprintf_s(buffer, MAX_FILE_PATH_SIZE, MAX_FILE_PATH_SIZE-1,
        "%s,%s", buffer, LATENCY_TYPE_ATTR[type].name) < 0) {
        HLC_LOG_ERROR("Failed to format full data file path. Buffer overflow.");
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE PrintfDataInfo(FILE *file, uint32_t i)
{
    uint32_t isAllZero = 1;
    RETURN_CODE ret = HLC_OK;
    char dataBuffer[MAX_FILE_PATH_SIZE] = {0};

    for (LatencyTaskType type = 0; type < LATENCY_TASK_TYPE_NUM; type++) {
        if (LATENCY_TYPE_ATTR[type].runtimeSlotSize == 1) {
            continue;
        }

        if (i >= g_printfTaskStats[type].capacity || g_printfTaskStats[type].slots[i].latency == 0) {
            if (dataBuffer[0] == 0) {
                ret = snprintf_s(dataBuffer, MAX_FILE_PATH_SIZE, MAX_FILE_PATH_SIZE-1, "%s%s", dataBuffer, " ");
            } else {
                ret = snprintf_s(dataBuffer, MAX_FILE_PATH_SIZE, MAX_FILE_PATH_SIZE-1, "%s,%s", dataBuffer, " ");
            }
            if (ret < 0) {
                HLC_LOG_ERROR("Failed to format data string. Buffer overflow.");
                return HLC_ERR;
            }
            continue;
        }
        isAllZero = 0;
        if (dataBuffer[0] == 0) {
            ret = snprintf_s(dataBuffer, MAX_FILE_PATH_SIZE, MAX_FILE_PATH_SIZE-1, "%s%lu",
                dataBuffer, g_printfTaskStats[type].slots[i].latency);
        } else {
            ret = snprintf_s(dataBuffer, MAX_FILE_PATH_SIZE, MAX_FILE_PATH_SIZE-1, "%s,%lu",
                dataBuffer, g_printfTaskStats[type].slots[i].latency);
        }
        if (ret < 0) {
            HLC_LOG_ERROR("Failed to format data string. Buffer overflow.");
            return HLC_ERR;
        }
    }

    if (isAllZero == 0 && fprintf(file, "%s\n", dataBuffer) < 0) {
        HLC_LOG_ERROR("Failed to write to full data file");
        return HLC_ERR;
    }
    return HLC_OK;
}

static RETURN_CODE PrintfFullDataInfoALLType(FILE *file, const uint32_t isFileExist)
{
    char buffer[MAX_FILE_PATH_SIZE] = {0};
    for (LatencyTaskType type = 0; type < LATENCY_TASK_TYPE_NUM; type++) {
        if (LATENCY_TYPE_ATTR[type].runtimeSlotSize == 1) {
            continue;
        }

        if (isFileExist == 0 && PrintfHeaderInfo(buffer, type) != HLC_OK) {
            HLC_LOG_ERROR("Failed to format full data file path. Buffer overflow.");
            return HLC_ERR;
        };
    }

    if (isFileExist == 0 && fprintf(file, "%s\n", buffer) < 0) {
        HLC_LOG_ERROR("Failed to write to data header file");
        return HLC_ERR;
    }

    for (uint32_t i = 0; i < g_maxSize; i++) {
        if (PrintfDataInfo(file, i) != HLC_OK) {
            HLC_LOG_ERROR("Failed to printf full data info");
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

RETURN_CODE HlcPrintfLatencyFullData(const LatencyTaskType type, const uint32_t fd, const char *fileDirPath)
{
    if (fileDirPath == NULL) {
        HLC_LOG_ERROR("fileDirPath is null");
        return HLC_ERR;
    }
    if (HlcStatPathCreate(fileDirPath) != HLC_OK) {
        HLC_LOG_ERROR("Hlc create full data file path failed.");
        return HLC_ERR;
    }
    pid_t pid = getpid();
    char fullDataFilePath[MAX_FILE_PATH_SIZE] = {0};
    int ret = snprintf_s(fullDataFilePath, sizeof(fullDataFilePath), sizeof(fullDataFilePath) - 1, "%s/%s_%u_%d%s",
            fileDirPath, HLC_FULL_DATA_FILE_BASE_NAME, fd, pid, HLC_FULL_DATA_FILE_EXTENSION);
    if (ret < 0) {
        HLC_LOG_ERROR("Failed to format full data file path. Buffer overflow.");
        return HLC_ERR;
    }

    uint32_t isFileExist = 0;
    if (access(fullDataFilePath, F_OK) == 0) {
        isFileExist = 1;
    }
    int fullDataFd = open(fullDataFilePath, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW,
        S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    if (fullDataFd < 0) {
        HLC_LOG_ERROR("Create full data file error, file name=%s,errno=%d.", fullDataFilePath, errno);
        return HLC_ERR;
    }

    FILE *file = fdopen(fullDataFd, "a");
    if (file == NULL) {
        (void)close(fullDataFd);
        HLC_LOG_ERROR("Create full data file error, file name=%s,errno=%d.", fullDataFilePath, errno);
        return HLC_ERR;
    }

    if (type < 0 || type >= LATENCY_TASK_TYPE_NUM) {
        ret = PrintfFullDataInfoALLType(file, isFileExist);
    } else {
        ret = PrintfFullDataInfoByType(file, type, fd, isFileExist);
    }
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to printf full data");
        if (fclose(file) != 0) {
            HLC_LOG_ERROR("Close full data file error, file name=%s,errno=%d.", fullDataFilePath, errno);
        }
        return HLC_ERR;
    }

    if (fclose(file) != 0) {
        HLC_LOG_ERROR("Close full data file error, file name=%s,errno=%d.", fullDataFilePath, errno);
        return HLC_ERR;
    }
    return HLC_OK;
}
