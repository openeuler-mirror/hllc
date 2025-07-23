/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include "gtest/gtest.h"
#include "hlcparse.h"
#include "common.h"
#include "stub.h"

class HlcPerfTest : public ::testing::Test {
public:
    HlcPerfTest() {}

    virtual ~HlcPerfTest() {}
};

TEST(HlcPerfTest, TEST_HLCPERFBASE)
{
    PrintHelp();
    const char *arg1[] = {"hlcperf"};
    int ret = ParseArgument(sizeof(arg1) / sizeof(char *), (char **)arg1);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg2[] = {"hlcperf", "error"};
    ret = ParseArgument(sizeof(arg2) / sizeof(char *), (char **)arg2);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg3[] = {"hlcperf","init"};
    ret = ParseArgument(sizeof(arg3) / sizeof(char *), (char **)arg3);
    EXPECT_EQ(ret, HLC_OK);

    const char *arg4[] = {"hlcperf", "more", "more"};
    ret = ParseArgument(sizeof(arg4) / sizeof(char *), (char **)arg4);
    EXPECT_EQ(ret, HLC_ERR);
}

/*
TEST(HlcPerfTest, TEST_HLCPERFUBR)
{
    const char *arg1[] = {"hlcperf ubr"};
    int ret = ParseArgument(sizeof(arg1) / sizeof(char *), (char **)arg1);
    EXPECT_EQ(ret, HLC_ERR);
}

TEST(HlcPerfTest, TEST_HLCPERFTCP)
{
    const char *arg1[] = {"hlcperf", "tcp"};
    int ret = ParseArgument(sizeof(arg1) / sizeof(char *), (char **)arg1);
    EXPECT_EQ(ret, HLC_ERR);
}

TEST(HlcPerfTest, TEST_HLCPERFUDP)
{
    const char *arg1[] = {"hlcperf", "udp"};
    int ret = ParseArgument(sizeof(arg1) / sizeof(char *), (char **)arg1);
    EXPECT_EQ(ret, HLC_ERR);
}
*/