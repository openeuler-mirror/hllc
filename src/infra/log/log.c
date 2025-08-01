/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <syslog.h>
#include <sys/stat.h>
#include <stdint.h>
#include <errno.h>
#include "common.h"
#include "hlc_config.h"
#include "log.h"

#ifndef UT
const char *HLC_LOG_CONFIG_STR =
"[global]\n"
"strict init = true\n"
"buffer min = 128\n"
"buffer max = 1024\n"
"rotate lock file = /tmp/zlog.lock\n"
"file perms = 640\n"
"[formats]\n"
"log_fmt = \"[%d(%Y-%m-%d %H:%M:%S).%ms %d(%z)][%V][%p][%T][%f:%U:%L] %m%n\"\n"
"[rules]\n"
"hlc.debug \"/var/log/hlc/hlc.log\", 16M*30 ~ \"/var/log/hlc/hlc_#2s.log\"; log_fmt\n";
const char *LOG_DIR = "/var/log/hlc/";
#else
const char *HLC_LOG_CONFIG_STR =
"[global]\n"
"strict init = true\n"
"buffer min = 128\n"
"buffer max = 1024\n"
"rotate lock file = /tmp/zlog.lock\n"
"file perms = 640\n"
"[formats]\n"
"log_fmt = \"[%d(%Y-%m-%d %H:%M:%S).%ms %d(%z)][%V][%p][%T][%f:%U:%L] %m%n\"\n"
"[rules]\n"
"hlc.debug \"hlc/hlc.log\", 16M*30 ~ \"hlc/hlc_#2s.log\"; log_fmt\n";
const char *LOG_DIR = "hlc/";
#endif

zlog_category_t* HLC_LOG_HANDLE;
static uint8_t g_logInitialized = 0;
static void SyslogInit(void)
{
    openlog("HLC", LOG_CONS | LOG_NDELAY | LOG_PID, LOG_USER);
}

static void SyslogFini(void)
{
    closelog();
}

static int CreateHlcLogPath(const char * hlcLogPath)
{
    if (hlcLogPath == NULL) {
        HLC_SYS_LOG_ERROR("Hlc log path is null.");
        return HLC_ERR;
    }

    struct stat st;
    if (stat(hlcLogPath, &st) == 0 && S_ISDIR(st.st_mode)) {  // 目录已存在
        return HLC_OK;
    }

    int ret = mkdir(hlcLogPath, 0755);
    if (ret != 0) {
        HLC_SYS_LOG_ERROR("Create hlc log directory failed, errno=%d.", errno);
        return HLC_ERR;
    }
    return HLC_OK;
}

int HlcLogInit(void)
{
    if (g_logInitialized) {
        return HLC_OK;
    }
    SyslogInit();
    int ret = CreateHlcLogPath(LOG_DIR);
    if (ret != HLC_OK) {
        HLC_SYS_LOG_ERROR("Hlc create log path failed.");
        SyslogFini();
        return HLC_ERR;
    }
    ret = zlog_init_from_string(HLC_LOG_CONFIG_STR);
    if (ret != 0) {
        HLC_SYS_LOG_ERROR("Hlc parse log config failed.");
        SyslogFini();
        return HLC_ERR;
    }
    HLC_LOG_HANDLE = zlog_get_category("hlc");
    if (!HLC_LOG_HANDLE) {
        HLC_SYS_LOG_ERROR("Hlc log get category failed.");
        HlcLogFini();
        return HLC_ERR;
    }
    g_logInitialized = 1;
    return HLC_OK;
}

void HlcLogFini(void)
{
    zlog_fini();
    SyslogFini();
    g_logInitialized = 0;
}

int SetLogLevel(const HlcLogLevel level)
{
    int ret = 0;
    switch (level) {
        case HLC_LOG_ERROR_LEVEL:
            ret = zlog_level_switch(HLC_LOG_HANDLE, ZLOG_LEVEL_ERROR);
            break;
        case HLC_LOG_WARN_LEVEL:
            ret = zlog_level_switch(HLC_LOG_HANDLE, ZLOG_LEVEL_WARN);
            break;
        case HLC_LOG_INFO_LEVEL:
            ret = zlog_level_switch(HLC_LOG_HANDLE, ZLOG_LEVEL_INFO);
            break;
        case HLC_LOG_DEBUG_LEVEL:
            ret = zlog_level_switch(HLC_LOG_HANDLE, ZLOG_LEVEL_DEBUG);
            break;
        default:
            ret = -1;
    }
    if (ret != 0) {
        HLC_SYS_LOG_ERROR("Hlc set log level failed.");
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE HlcLogLevelInit(void)
{
    SetLogLevel((HlcLogLevel)g_hlcConfig->hlcLogLevel); // 设置Hlc日志等级
    return HLC_OK;
}