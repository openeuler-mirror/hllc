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