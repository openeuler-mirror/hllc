/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: statistics UT头文件
* Created: 2025/07/20
 */

#ifndef STATISTICS_TEST_H
#define STATISTICS_TEST_H

#include "gtest/gtest.h"
#include "ubr_mgr.h"
#include "hlc.h"
#include "stub.h"
#include "statistics_util.h"
#include "statistics.h"

class StatisticsTest : public ::testing::Test{
public:
    StatisticsTest() {}
    virtual ~StatisticsTest() {}
    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }
protected:
    void SetUp() override {
        g_hlcConfig->statPrintfSwitch = STAT_UP;
    }

    void TearDown() override {
    }
};

void StatTimerCreate()
{
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = g_hlcConfig->statPrintfCycle, .tv_nsec = 0},
        .it_value = {.tv_sec = g_hlcConfig->statPrintfCycle, .tv_nsec = 0}
    };
    g_delayFd = TimerStart(&timeSpec, HlcPrintfDelayStatInfoCallBack, NULL, NULL);
    g_linkFd = TimerStart(&timeSpec, HlcPrintfLinkInfoCallBack, NULL, NULL);
    g_ubeventFd = TimerStart(&timeSpec, HLCPrintfUbEventCallBack, NULL, NULL);
}

#endif // STATISTICS_TEST_H