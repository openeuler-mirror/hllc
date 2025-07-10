/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef LOG_H_
#define LOG_H_

#include <syslog.h>
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif
 
#define HLC_SYS_LOG_ERROR(fmt, ...) syslog(LOG_ERR, fmt, ##__VA_ARGS__)
#define HLC_SYS_LOG_WARN(fmt, ...) syslog(LOG_WARNING, fmt, ##__VA_ARGS__)
#define HLC_SYS_LOG_INFO(fmt, ...) syslog(LOG_INFO, fmt, ##__VA_ARGS__)

void SyslogInit();
void SyslogFini();

#ifdef __cplusplus
}
#endif
#endif // LOG_H_