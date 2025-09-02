/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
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

TEST_F(ValidationUtilsTest, TEST_MASK_VALIDATE) {
    // 测试有效子网掩码
    EXPECT_EQ(IsMaskStr("0"), HLC_OK);    // 最小值
    EXPECT_EQ(IsMaskStr("16"), HLC_OK);   // 有效掩码
    EXPECT_EQ(IsMaskStr("32"), HLC_OK);   // 最大值

    // 测试无效子网掩码
    EXPECT_EQ(IsMaskStr(""), HLC_ERR);     // 空字符串
    EXPECT_EQ(IsMaskStr("12a"), HLC_ERR);  // 包含非数字字符
    EXPECT_EQ(IsMaskStr("256"), HLC_ERR);  // 数值超过32
    EXPECT_EQ(IsMaskStr("01"), HLC_ERR);  // 前导零
    EXPECT_EQ(IsMaskStr("-1"), HLC_ERR);   // 负数
}

TEST_F(ValidationUtilsTest, TEST_IP_MASK_VALIDATE) {
    // 测试有效IP/Mask组合
    EXPECT_EQ(IsIpMaskStr("192.168.1.1/24"), HLC_OK);    // 标准格式
    EXPECT_EQ(IsIpMaskStr("0.0.0.0/0"), HLC_OK);        // 最小值
    EXPECT_EQ(IsIpMaskStr("255.255.255.255/32"), HLC_OK); // 最大值

    // 测试无效IP/Mask组合
    EXPECT_EQ(IsIpMaskStr(""), HLC_ERR);               // 空字符串
    EXPECT_EQ(IsIpMaskStr("192.168.1"), HLC_ERR);      // 缺少掩码部分
    EXPECT_EQ(IsIpMaskStr("192.168.1.1/"), HLC_ERR);    // 缺少掩码数值
    EXPECT_EQ(IsIpMaskStr("192.168.1.1/24/1"), HLC_ERR); // 多余的分隔符
    EXPECT_EQ(IsIpMaskStr("192.168.1.1/33"), HLC_ERR);  // 掩码超过32
    EXPECT_EQ(IsIpMaskStr("192.168.1.1/abc"), HLC_ERR); // 非数字掩码
    EXPECT_EQ(IsIpMaskStr("192.168.1.1.1/24"), HLC_ERR); // 无效的IP格式
}

TEST_F(ValidationUtilsTest, TEST_TIMEOUT_VALIDATE) {
    struct timespec startTime;
    if (UNLIKELY(clock_gettime(CLOCK_MONOTONIC, &startTime) == -1)) {
        printf("Get start time failed.errno=%d", errno);
    }
    // 测试有效超时时间

    EXPECT_EQ(HasTimedOut(&startTime, 1), HLC_OK);    // 正常超时时间
    sleep(1);
    EXPECT_EQ(HasTimedOut(&startTime, 1), HLC_ERR);   // 超时
}