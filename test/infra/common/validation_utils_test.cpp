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
#include "common.h"
#include "hlc.h"
#include "hlc_config.h"
#include "gtest/gtest.h"
#include "validation_utils.h"
 
class ValidationUtilsTest : public ::testing::Test{
public:
    ValidationUtilsTest() {
    }
 
    virtual ~ValidationUtilsTest() {}
    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcConfigInit();
        HlcFini();
    }
};
 
TEST_F(ValidationUtilsTest, TEST_IP_VALIDATE) {
    // 测试有效IP地址
    EXPECT_EQ(IsIpv4Str("192.168.1.1"), HLC_OK);    // 标准IPv4地址
    EXPECT_EQ(IsIpv4Str("0.0.0.0"), HLC_OK);        // 最小值
    EXPECT_EQ(IsIpv4Str("255.255.255.255"), HLC_OK); // 最大值
    EXPECT_EQ(IsIpv4Str("10.0.0.1"), HLC_OK);       // 有效地址
    EXPECT_EQ(IsIpv4Str("172.16.254.1"), HLC_OK);   // 有效地址

    // 测试无效IP地址
    EXPECT_EQ(IsIpv4Str(""), HLC_ERR);               // 空字符串
    EXPECT_EQ(IsIpv4Str("192.168.1"), HLC_ERR);      // 缺少一个分段
    EXPECT_EQ(IsIpv4Str("192.168.1.1.1"), HLC_ERR);  // 多余的分段
    EXPECT_EQ(IsIpv4Str("192.168.01.1"), HLC_ERR);  // 前导零
    EXPECT_EQ(IsIpv4Str("256.255.255.255"), HLC_ERR); // 超过255的数值
    EXPECT_EQ(IsIpv4Str("192.168.1.1a"), HLC_ERR);   // 包含非数字字符
    EXPECT_EQ(IsIpv4Str("-1.0.0.0"), HLC_ERR);      // 负数
    EXPECT_EQ(IsIpv4Str("123.456.789.10"), HLC_ERR); // 数值超过255
}

TEST_F(ValidationUtilsTest, TEST_TIMEOUT_VALIDATE) {
    uint64_t startTime = GetCurNanoSeconds();
    // 测试有效超时时间

    EXPECT_EQ(HasTimedOut(startTime, 1), HLC_OK);    // 正常超时时间
    sleep(1);
    EXPECT_EQ(HasTimedOut(startTime, 1), HLC_ERR);   // 超时
}