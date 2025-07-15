/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef LOG_H_
#define LOG_H_

#include <syslog.h>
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

extern zlog_category_t* HLC_LOG_HANDLE;

#define HLC_LOG_ERROR(fmt, ...) zlog_error(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__)
#define HLC_LOG_WARN(fmt, ...) zlog_warn(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__)
#define HLC_LOG_INFO(fmt, ...) zlog_info(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__)
#define HLC_LOG_DEBUG(fmt, ...) zlog_debug(HLC_LOG_HANDLE, fmt, ##__VA_ARGS__)

#define HLC_SYS_LOG_ERROR(fmt, ...) syslog(LOG_ERR, fmt, ##__VA_ARGS__)
#define HLC_SYS_LOG_WARN(fmt, ...) syslog(LOG_WARNING, fmt, ##__VA_ARGS__)
#define HLC_SYS_LOG_INFO(fmt, ...) syslog(LOG_INFO, fmt, ##__VA_ARGS__)

int HlcLogInit();
void HlcLogFini();

int SetLogLevel(const HlcLogLevel level);

#ifdef __cplusplus
}
#endif
#endif // LOG_H_