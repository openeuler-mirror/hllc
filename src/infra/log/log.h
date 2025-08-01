/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef LOG_H_
#define LOG_H_

#include <syslog.h>
#include <stdint.h>
#include <time.h>
#include "common.h"
#include "zlog.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum TagHlcLogLevel {
    HLC_LOG_DEBUG_LEVEL = 0,
    HLC_LOG_INFO_LEVEL = 1,
    HLC_LOG_WARN_LEVEL = 2,
    HLC_LOG_ERROR_LEVEL = 3
} HlcLogLevel;

extern zlog_category_t *HLC_LOG_HANDLE;

#define HLC_LOG_ERROR(fmt, ...) zlog_error(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__)
#define HLC_LOG_WARN(fmt, ...) zlog_warn(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__)
#define HLC_LOG_INFO(fmt, ...) zlog_info(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__)
#define HLC_LOG_DEBUG(fmt, ...) zlog_debug(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__)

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
            logger(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__); \
        }                                               \
    } while (0)

#define HLC_LOG_ERROR_LIMIT(fmt, ...) HLC_LOG_LIMIT(zlog_error, fmt, ##__VA_ARGS__)
#define HLC_LOG_WARN_LIMIT(fmt, ...) HLC_LOG_LIMIT(zlog_warn, fmt, ##__VA_ARGS__)
#define HLC_LOG_INFO_LIMIT(fmt, ...) HLC_LOG_LIMIT(zlog_info, fmt, ##__VA_ARGS__)
#define HLC_LOG_DEBUG_LIMIT(fmt, ...) HLC_LOG_LIMIT(zlog_debug, fmt, ##__VA_ARGS__)

#define HLC_SYS_LOG_ERROR(fmt, ...) syslog(LOG_ERR, fmt, ##__VA_ARGS__)
#define HLC_SYS_LOG_WARN(fmt, ...) syslog(LOG_WARNING, fmt, ##__VA_ARGS__)
#define HLC_SYS_LOG_INFO(fmt, ...) syslog(LOG_INFO, fmt, ##__VA_ARGS__)

RETURN_CODE HlcLogInit(void);
void HlcLogFini(void);

int SetLogLevel(const HlcLogLevel level);
RETURN_CODE HlcLogLevelInit(void);

#ifdef __cplusplus
}
#endif
#endif  // LOG_H_