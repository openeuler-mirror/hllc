/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
 
#include <stdio.h>
#include "gtest/gtest.h"
#include "log.h"
 
class LogTest : public ::testing::Test{
public:
    LogTest() {
    }
 
    virtual ~LogTest() {
    }
};
 
TEST(LogTest, TEST_SYS_LOG_PRINT) {
    HLC_SYS_LOG_ERROR("hlc sys log error.");
    HLC_SYS_LOG_WARN("hlc sys log warn.");
    HLC_SYS_LOG_INFO("hlc sys log info.");
}