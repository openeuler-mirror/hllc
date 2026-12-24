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

#ifndef LOG_H_
#define LOG_H_

#include <syslog.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef FILENAME
#define FILENAME (strrchr(__FILE__, '/') ? (strrchr(__FILE__, '/') + 1) : __FILE__)
#endif
 
#define LOG_MAX_LENGTH 2048

typedef enum TagHlcLogLevel {
    HLC_LOG_INFO_LEVEL = 0,
    HLC_LOG_WARN_LEVEL = 1,
    HLC_LOG_ERROR_LEVEL = 2,
    HLC_LOG_NONE_LEVEL = 3
} HlcLogLevel;

void SetLogLevel(const HlcLogLevel level);
HlcLogLevel GetLogLevel(void);
RETURN_CODE HlcLogLevelInit(void);

void HlcErrorLog(const char *fileName, const char *funcName, int lineNum, const char *fmt, ...);
void HlcWarnLog(const char *fileName, const char *funcName, int lineNum, const char *fmt, ...);
void HlcInfoLog(const char *fileName, const char *funcName, int lineNum, const char *fmt, ...);

#define HLC_LOG_ERROR(fmt, ...) HlcErrorLog(FILENAME, __func__, __LINE__, fmt, ##__VA_ARGS__)
#define HLC_LOG_WARN(fmt, ...) HlcWarnLog(FILENAME, __func__, __LINE__, fmt, ##__VA_ARGS__)
#define HLC_LOG_INFO(fmt, ...) HlcInfoLog(FILENAME, __func__, __LINE__, fmt, ##__VA_ARGS__)

// HLC_DEBUG_LOG只在debug包输出，不是debug级别的日志
#ifdef DEBUG
#define HLC_DEBUG_LOG(fmt, ...) HLC_LOG_INFO(fmt, ##__VA_ARGS__)
#else
#define HLC_DEBUG_LOG(fmt, ...)  // 空实现
#endif

#ifndef HLC_LOG_INTERVAL
#define HLC_LOG_INTERVAL 30  // limit日志时间间隔(s) => 30s
#endif

static inline uint64_t GetCurSeconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t timestamp = (uint64_t)ts.tv_sec;
    return timestamp;
}

#define HLC_LOG_LIMIT(logger, fmt, ...)                 \
    do {                                                \
        static uint64_t lastTime = 0;                   \
        uint64_t curTime = GetCurSeconds();             \
        if (curTime - lastTime >= HLC_LOG_INTERVAL) {   \
            lastTime = curTime;                         \
            logger(fmt, ##__VA_ARGS__);                 \
        }                                               \
    } while (0)

#define HLC_LOG_ERROR_LIMIT(fmt, ...) HLC_LOG_LIMIT(HLC_LOG_ERROR, fmt, ##__VA_ARGS__)
#define HLC_LOG_WARN_LIMIT(fmt, ...) HLC_LOG_LIMIT(HLC_LOG_WARN, fmt, ##__VA_ARGS__)
#define HLC_LOG_INFO_LIMIT(fmt, ...) HLC_LOG_LIMIT(HLC_LOG_INFO, fmt, ##__VA_ARGS__)

RETURN_CODE HlcLogInit(void);
void HlcLogFini(void);

#ifdef __cplusplus
}
#endif
#endif  // LOG_H_