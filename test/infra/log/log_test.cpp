/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <iostream>
#include <thread>
#include <fstream>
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

    static void SetUpTestCase()
    {
        const char *HLC_LOG_CONFIG_STR_TEST =
        "[global]\n"
        "strict init = true\n"
        "buffer min = 128\n"
        "buffer max = 1024\n"
        "rotate lock file = /tmp/zlog.lock\n"
        "file perms = 640\n"
        "[formats]\n"
        "log_fmt = \"[%d(%Y-%m-%d %H:%M:%S).%ms %d(%z)][%V][%p][%T][%f:%U:%L] %m%n\"\n"
        "[rules]\n"
        "hlc.debug \"./hlc_test.log\", 20MB*19 ~ \"/var/log/hlc/hlc_%d(%Y%m%d) #2s.log\"; log_fmt\n";

        int ret = zlog_reload_from_string(HLC_LOG_CONFIG_STR_TEST);
        if (ret != 0) {
            printf("zlog reload from string failed.\n");
        }
    }

    static void TearDownTestCase()
    {
        const char *HLC_LOG_CONFIG_STR_TEST =
        "[global]\n"
        "strict init = true\n"
        "buffer min = 128\n"
        "buffer max = 1024\n"
        "rotate lock file = /tmp/zlog.lock\n"
        "file perms = 640\n"
        "[formats]\n"
        "log_fmt = \"[%d(%Y-%m-%d %H:%M:%S).%ms %d(%z)][%V][%p][%T][%f:%U:%L] %m%n\"\n"
        "[rules]\n"
        "hlc.debug \"/var/log/hlc/hlc.log\", 20MB*19 ~ \"/var/log/hlc/hlc_%d(%Y%m%d)_#2s.log\"; log_fmt\n";

        int ret = zlog_reload_from_string(HLC_LOG_CONFIG_STR_TEST);
        if (ret != 0) {
            printf("zlog reload from string failed.\n");
        }
    }
};

TEST_F(LogTest, TEST_SYS_LOG_PRINT) {
    HLC_SYS_LOG_ERROR("hlc sys log error.");
    HLC_SYS_LOG_WARN("hlc sys log warn.");
    HLC_SYS_LOG_INFO("hlc sys log info.");
}

TEST_F(LogTest, TEST_LOG_MULTHREAD_PRINT) {
    std::ofstream truncateFile("./hlc_test.log", std::ios::trunc);
	truncateFile.close();

    std::thread t1([&]() {
        for (int i = 0; i < 10000; ++i) {
            HLC_LOG_DEBUG("thread: t1, num: %d", i);
        }
    });

    std::thread t2([&]() {
        for (int i = 0; i < 10000; ++i) {
            HLC_LOG_DEBUG("thread: t2, num: %d", i);
        }
    });

    std::thread t3([&]() {
        for (int i = 0; i < 10000; ++i) {
            HLC_LOG_INFO("thread: t3, num: %d", i);
        }
    });

    std::thread t4([&]() {
        for (int i = 0; i < 10000; ++i) {
            HLC_LOG_INFO("thread: t4, num: %d", i);
        }
    });

    std::thread t5([&]() {
        for (int i = 0; i < 10000; ++i) {
            HLC_LOG_ERROR("thread: t5, num: %d", i);
        }
    });

    std::thread t6([&]() {
        for (int i = 0; i < 10000; ++i) {
            HLC_LOG_ERROR("thread: t6, num: %d", i);
        }
    });

    t1.join();
    t2.join();
    t3.join();
    t4.join();
    t5.join();
    t6.join();

    int num1 = 0;
    int num2 = 0;
    int num3 = 0;
    int num4 = 0;
    int num5 = 0;
    int num6 = 0;

    std::ifstream file("./hlc_test.log");
    EXPECT_GE(true, file.is_open());

    std::string line;
    while (std::getline(file, line)) {
        if (line.find("t1") != std::string::npos) {
            num1++;
            continue;
        }

        if (line.find("t2") != std::string::npos) {
            num2++;
            continue;
        }

        if (line.find("t3") != std::string::npos) {
            num3++;
            continue;
        }

        if (line.find("t4") != std::string::npos) {
            num4++;
            continue;
        }

        if (line.find("t5") != std::string::npos) {
            num5++;
            continue;
        }

        if (line.find("t6") != std::string::npos) {
            num6++;
            continue;
        }
    }

    EXPECT_EQ(num1, 10000);
    EXPECT_EQ(num2, 10000);
    EXPECT_EQ(num3, 10000);
    EXPECT_EQ(num4, 10000);
    EXPECT_EQ(num5, 10000);
    EXPECT_EQ(num6, 10000);

    file.close();
}

TEST_F(LogTest, TEST_LOG_LIMIT) {
    std::ofstream truncateFile("./hlc_test.log", std::ios::trunc);
	truncateFile.close();

    for (uint32_t i = 0; i < 1000000; ++i) {
        HLC_LOG_ERROR_LIMIT("limit, num: %d", i);
    }

    std::ifstream file("./hlc_test.log");
    EXPECT_GE(true, file.is_open());

    int num = 0;
    std::string line;
    while (std::getline(file, line)) {
        if (line.find("limit") != std::string::npos) {
            num++;
        }
    }
    EXPECT_EQ(num, 1);
    file.close();
}

TEST_F(LogTest, TEST_LOG_SET_LEVEL) {
    std::ofstream truncateFile1("./hlc_test.log", std::ios::trunc);
	truncateFile1.close();

    EXPECT_EQ(SetLogLevel(HLC_LOG_WARN_LEVEL), HLC_OK);
    HLC_LOG_ERROR("hlc sys log error.");
    HLC_LOG_WARN("hlc sys log warn.");
    HLC_LOG_INFO("hlc sys log info.");
    HLC_LOG_DEBUG("hlc sys log debug.");

    std::ifstream file1("./hlc_test.log");
    EXPECT_GE(true, file1.is_open());

    int num = 0;
    std::string line;
    while (std::getline(file1, line)) {
        num++;
    }
    EXPECT_EQ(num, 2);
    file1.close();

    std::ofstream truncateFile2("./hlc_test.log", std::ios::trunc);
	truncateFile2.close();

    EXPECT_EQ(SetLogLevel(HLC_LOG_DEBUG_LEVEL), HLC_OK);
    HLC_LOG_ERROR("hlc sys log error.");
    HLC_LOG_WARN("hlc sys log warn.");
    HLC_LOG_INFO("hlc sys log info.");
    HLC_LOG_DEBUG("hlc sys log debug.");

    std::ifstream file2("./hlc_test.log");
    EXPECT_GE(true, file2.is_open());

    num = 0;
    while (std::getline(file2, line)) {
        num++;
    }
    EXPECT_EQ(num, 4);
    file2.close();

    EXPECT_EQ(SetLogLevel(HLC_LOG_ERROR_LEVEL), HLC_OK);
    EXPECT_EQ(SetLogLevel(HLC_LOG_INFO_LEVEL), HLC_OK);
}

zlog_category_t *zlog_get_category_stub(const char *cname)
{
    return NULL;
}

TEST_F(LogTest, TEST_LOG_INIT_FAIL) {
    Stub stub;
    stub.set(zlog_get_category, zlog_get_category_stub);
    EXPECT_EQ(HlcLogInit(), HLC_ERR);
    stub.reset(zlog_get_category);
}

int zlog_level_switch_stub(zlog_category_t * category, int level)
{
    return -1;
}

TEST_F(LogTest, TEST_LOG_SET_LEVEL_FAIL) {
    Stub stub;
    stub.set(zlog_level_switch, zlog_level_switch_stub);
    EXPECT_EQ(SetLogLevel(HLC_LOG_INFO_LEVEL), HLC_ERR);
    stub.reset(zlog_level_switch);
}