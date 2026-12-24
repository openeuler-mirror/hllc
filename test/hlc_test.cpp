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
#include <syslog.h>
#include <sys/stat.h>
#include <stdarg.h>
#include <ctime>
#include <iomanip>
#include <sstream>
#include "gtest/gtest.h"
#include "common.h"
#include "hlc.h"
#include "stub.h"

FILE *g_testLogFile = NULL;

static int CreateHlcLogPath(const char * hlcLogPath)
{
    if (hlcLogPath == NULL) {
        printf("Hlc test log path is null.\n");
        return HLC_ERR;
    }

    struct stat st;
    if (stat(hlcLogPath, &st) == 0 && S_ISDIR(st.st_mode)) {  // 目录已存在
        return HLC_OK;
    }
 
    int ret = mkdir(hlcLogPath, 0755);
    if (ret != 0) {
        printf("Create hlc test log directory failed, errno=%d.\n", errno);
        return HLC_ERR;
    }
    return HLC_OK;
}

static int HlcTestLogInit(void)
{
    int ret = CreateHlcLogPath("./hlc");
    if (ret != HLC_OK) {
        printf("Hlc create log path failed.\n");
        return HLC_ERR;
    }
    g_testLogFile = fopen("hlc/hlc_test.log", "a");
    if (g_testLogFile == NULL) {
        printf("Hlc test log open failed.\n");
        return HLC_ERR;
    }
    return HLC_OK;
}

static void HlcTestLogFini(void)
{
    if (fclose(g_testLogFile) == EOF) {
        printf("Hlc test log close failed.\n");
    }
    g_testLogFile = NULL;
}

void syslog_stub(int __pri, const char *__fmt, ...)
{
    char buffer[2048];
    va_list args;
    va_start(args, __fmt);
    vsnprintf(buffer, sizeof(buffer), __fmt, args);
    va_end(args);
    time_t nowTime = time(nullptr);
    std::tm* local = localtime(&nowTime);
    std::stringstream ss;
    ss << std::put_time(local, "%Y-%m-%d %H:%M:%S");
    fprintf(g_testLogFile, "[%s]%s\n", ss.str().c_str(), buffer);
    fflush(g_testLogFile);
    va_end(args);
}

int main(int argc, char *argv[])
{
    int ret = system("mount -o size=256M -o remount /dev/shm");
    if (ret == -1) {
        printf("remount /dev/shm failed.\n");
        return ret;
    }
    ret = HlcTestLogInit();
    if (ret != HLC_OK) {
        printf("Hlc test log init.\n");
        return ret;
    }
    Stub stub;
    stub.set(syslog, syslog_stub);
    testing::InitGoogleTest(&argc, argv);
    ret = RUN_ALL_TESTS();
    stub.reset(syslog);
    HlcTestLogFini();
    return ret;
}
