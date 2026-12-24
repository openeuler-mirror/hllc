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

#include <iostream>
#include <thread>
#include <fstream>
#include <stdio.h>
#include "gtest/gtest.h"
#include "log.h"
#include "hlc.h"
#include "stub.h"

class LogTest : public ::testing::Test{
public:
    LogTest() {}
 
    virtual ~LogTest() {}

    static void SetUpTestCase()
    {
        HlcInit();
    }

    static void TearDownTestCase()
    {
        HlcFini();
    }
};

TEST_F(LogTest, TEST_LOG_LIMIT) {
    std::ofstream truncateFile("./hlc/hlc_test.log", std::ios::trunc);
	truncateFile.close();

    for (uint32_t i = 0; i < 1000000; ++i) {
        HLC_LOG_ERROR_LIMIT("limit, num: %d", i);
    }

    std::ifstream file("./hlc/hlc_test.log");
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
    std::ofstream truncateFile1("./hlc/hlc_test.log", std::ios::trunc);
	truncateFile1.close();

    SetLogLevel(HLC_LOG_WARN_LEVEL);
    HLC_LOG_ERROR("hlc sys log error.");
    HLC_LOG_WARN("hlc sys log warn.");
    HLC_LOG_INFO("hlc sys log info.");

    std::ifstream file1("./hlc/hlc_test.log");
    EXPECT_GE(true, file1.is_open());

    int num = 0;
    std::string line;
    while (std::getline(file1, line)) {
        num++;
    }
    EXPECT_EQ(num, 2);
    file1.close();

    std::ofstream truncateFile2("./hlc/hlc_test.log", std::ios::trunc);
	truncateFile2.close();

    SetLogLevel(HLC_LOG_ERROR_LEVEL);
    HLC_LOG_ERROR("hlc sys log error.");
    HLC_LOG_WARN("hlc sys log warn.");
    HLC_LOG_INFO("hlc sys log info.");

    std::ifstream file2("./hlc/hlc_test.log");
    EXPECT_GE(true, file2.is_open());

    num = 0;
    while (std::getline(file2, line)) {
        num++;
    }
    EXPECT_EQ(num, 1);
    file2.close();

    SetLogLevel(HLC_LOG_INFO_LEVEL);
}