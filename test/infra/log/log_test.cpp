/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include "gtest/gtest.h"
#include "log.h"
#include "common.h"
#include "stub.h"
 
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

TEST(LogTest, TEST_LOG_PRINT) {
    HLC_LOG_ERROR("hlc sys log error.");
    HLC_LOG_WARN("hlc sys log warn.");
    HLC_LOG_INFO("hlc sys log info.");
    HLC_LOG_DEBUG("hlc sys log debug.");
    HLC_LOG_ERROR("======================");
}

TEST(LogTest, TEST_LOG_SET_LEVEL) {
    EXPECT_EQ(SetLogLevel(HLC_LOG_WARN_LEVEL), HLC_OK);
    HLC_LOG_ERROR("hlc sys log error.");
    HLC_LOG_WARN("hlc sys log warn.");
    HLC_LOG_INFO("hlc sys log info.");
    HLC_LOG_DEBUG("hlc sys log debug.");
    HLC_LOG_ERROR("======================");
    EXPECT_EQ(SetLogLevel(HLC_LOG_DEBUG_LEVEL), HLC_OK);
    HLC_LOG_ERROR("hlc sys log error.");
    HLC_LOG_WARN("hlc sys log warn.");
    HLC_LOG_INFO("hlc sys log info.");
    HLC_LOG_DEBUG("hlc sys log debug.");
    HLC_LOG_ERROR("======================");
    EXPECT_EQ(SetLogLevel(HLC_LOG_ERROR_LEVEL), HLC_OK);
    EXPECT_EQ(SetLogLevel(HLC_LOG_INFO_LEVEL), HLC_OK);
}

zlog_category_t *zlog_get_category_stub(const char *cname)
{
    return NULL;
}

TEST(LogTest, TEST_LOG_INIT_FAIL) {
    Stub stub;
    stub.set(zlog_get_category, zlog_get_category_stub);
    EXPECT_EQ(HlcLogInit(), HLC_ERR);
    stub.reset(zlog_get_category);
}

int zlog_level_switch_stub(zlog_category_t * category, int level)
{
    return -1;
}

TEST(LogTest, TEST_LOG_SET_LEVEL_FAIL) {
    Stub stub;
    stub.set(zlog_level_switch, zlog_level_switch_stub);
    EXPECT_EQ(SetLogLevel(HLC_LOG_INFO_LEVEL), HLC_ERR);
    stub.reset(zlog_level_switch);
}