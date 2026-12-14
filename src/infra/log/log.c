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

#include <syslog.h>
#include <stdint.h>
#include <errno.h>
#include "common.h"
#include "hlc_config.h"
#include "log.h"

static uint8_t g_logInitialized = 0;
HlcLogLevel  g_hlcLogLevel = HLC_LOG_INFO_LEVEL;

typedef struct {
    const char *logLevel;
    const char *fileName;
    const char *funcName;
    int lineNum;
} HlcLogParam;

static void HlcLogProcess(char *buf, HlcLogParam logParam, const char *fmt, va_list args)
{
    int ret = vsnprintf_s(buf, LOG_MAX_LENGTH, (LOG_MAX_LENGTH - 1), fmt, args);
    if (ret < 0) {
        syslog(LOG_ERR, "HlcLog vsnprintf_s error.");
        return;
    }
    char header[LOG_MAX_LENGTH] = {0};
    const char *headFmt = "[%d][%s][%s:%s:%d] ";
    int num = 0;
    num = snprintf_s(header, LOG_MAX_LENGTH, (LOG_MAX_LENGTH - 1), headFmt,
        gettid(), logParam.logLevel, logParam.fileName, logParam.funcName, logParam.lineNum);
    if (num < 0) {
        syslog(LOG_ERR, "HlcLog snprintf_s error.");
        return;
    }
    ret = strncat_s(header + num, (size_t)(LOG_MAX_LENGTH - num - 1), buf, strlen(buf));
    if (ret < 0) {
        syslog(LOG_ERR, "HlcLog strncat_s error.");
        return;
    }
    // 防日志注入：将远端可控字符串中的控制字符替换为空格（含 0x7f DEL，与 SanitizeControlChars 保持一致）
    for (char *pch = header; *pch != '\0'; pch++) {
        unsigned char ch = (unsigned char)*pch;
        if (ch < 0x20 || ch == 0x7f) {
            *pch = ' ';
        }
    }
    ret = memcpy_s(buf, LOG_MAX_LENGTH, header, LOG_MAX_LENGTH);
    if (ret != EOK) {
        syslog(LOG_ERR, "HlcLog memcpy_s error.");
        return;
    }
}

void SetLogLevel(const HlcLogLevel level)
{
    g_hlcLogLevel = level;
}

HlcLogLevel GetLogLevel(void)
{
    return g_hlcLogLevel;
}

RETURN_CODE HlcLogLevelInit(void)
{
    SetLogLevel((HlcLogLevel)g_hlcConfig->hlcLogLevel); // 设置Hlc日志等级
    return HLC_OK;
}

RETURN_CODE HlcLogInit(void)
{
    if (g_logInitialized) {
        return HLC_OK;
    }
    openlog("HLC", LOG_CONS | LOG_NDELAY | LOG_PID, LOG_USER);
    g_logInitialized = 1;

    HLC_LOG_INFO("Init hlc log success.");
    return HLC_OK;
}

void HlcLogFini(void)
{
    closelog();
    g_logInitialized = 0;
}

void HlcErrorLog(const char *fileName, const char *funcName, int lineNum, const char *fmt, ...)
{
    if (GetLogLevel() <= HLC_LOG_ERROR_LEVEL) {
        va_list args;
        va_start(args, fmt);
        char buf[LOG_MAX_LENGTH] = {0};
        HlcLogParam logParam = {.logLevel = "ERROR", .fileName = fileName, .funcName = funcName, .lineNum = lineNum};
        HlcLogProcess(buf, logParam, fmt, args);
        syslog(LOG_ERR, "%s", buf);
        va_end(args);
    }
}

void HlcWarnLog(const char *fileName, const char *funcName, int lineNum, const char *fmt, ...)
{
    if (GetLogLevel() <= HLC_LOG_WARN_LEVEL) {
        va_list args;
        va_start(args, fmt);
        char buf[LOG_MAX_LENGTH] = {0};
        HlcLogParam logParam = {.logLevel = "WARN", .fileName = fileName, .funcName = funcName, .lineNum = lineNum};
        HlcLogProcess(buf, logParam, fmt, args);
        syslog(LOG_WARNING, "%s", buf);
        va_end(args);
    }
}

void HlcInfoLog(const char *fileName, const char *funcName, int lineNum, const char *fmt, ...)
{
    if (GetLogLevel() <= HLC_LOG_INFO_LEVEL) {
        va_list args;
        va_start(args, fmt);
        char buf[LOG_MAX_LENGTH] = {0};
        HlcLogParam logParam = {.logLevel = "INFO", .fileName = fileName, .funcName = funcName, .lineNum = lineNum};
        HlcLogProcess(buf, logParam, fmt, args);
        syslog(LOG_INFO, "%s", buf);
        va_end(args);
    }
}
