/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include "statistics_test.h"
#include "hlc.h"
#include <unistd.h>

int StatMock(const char *__restrict __file, struct stat *__restrict __buf)
{
    UNREFERENCE_PARAM(__file);
    UNREFERENCE_PARAM(__buf);
    errno = ENOENT;
    return -1;
}

int MkdirMock(const char *__path, __mode_t __mode)
{
    UNREFERENCE_PARAM(__path);
    UNREFERENCE_PARAM(__mode);
    errno = ENOENT;
    return -1;
}

int SnprintfMock(char *strDest, size_t destMax, size_t count, const char *format, ...)
{
    UNREFERENCE_PARAM(strDest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(count);
    UNREFERENCE_PARAM(format);
    errno = ENOENT;
    return -1;
}

TEST(StatisticsTest, STAT_INIT_SUCCESS) {
    InitFdStats(1);
    for (uint32_t i = 0; i < 10000; i++) {
        uint64_t start = LatencyStart();
        LatencyEnd(1, TCP_RTT_LATENCY, start);
    }
    g_hlcConfig->statPrintfSwitch = 1;
    g_hlcConfig->statPrintfCycle = 2;

    EXPECT_EQ(GetActiveTimerNum(), 0);
    EXPECT_EQ(HlcStatInit(), HLC_OK);
    EXPECT_EQ(GetActiveTimerNum(), 2);
    printf("g_delayFd=%d,g_linkFd=%d\n", g_delayFd, g_linkFd);
    sleep(g_hlcConfig->statPrintfCycle + 1);

    DeleteTimer(g_delayFd);
    DeleteTimer(g_linkFd);
    EXPECT_EQ(GetActiveTimerNum(), 0);

}

TEST(StatisticsTest, LINK_STAT_SUCCESS) {
    InitFdStats(2);
    uint64_t start = LatencyStart();
    LatencyEnd(2, UBR_CONNECT_LATENCY, start);
    int ret = HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, UBR_CONNECT_LATENCY, 2);
    EXPECT_EQ(ret, 0);

    start = LatencyStart();
    LatencyEnd(2, UBR_CLOSE_LATENCY, start);
    ret = HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, UBR_CLOSE_LATENCY, 2);
    EXPECT_EQ(ret, 0);
}

TEST(StatisticsTest, MKDIR_MOCK) {
    Stub stub;
    stub.set(stat, StatMock);
    stub.set(mkdir, MkdirMock);
    EXPECT_EQ(HlcStatPathCreate(), HLC_ERR);
    stub.reset(mkdir);
    stub.reset(stat);
}