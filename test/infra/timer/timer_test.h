/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Timer UT头文件
* Created: 2025/07/10
 */

#ifndef TIMER_TEST_H_
#define TIMER_TEST_H_
#include "gtest/gtest.h"
#include "hlc.h"
#include "timer_mgr.h"
class TimerTest : public ::testing::Test{
public:
    TimerTest() {}
    virtual ~TimerTest() {
    }
    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }
};

void *TimerCallBack(void * args);

#endif // TIMER_TEST_H_