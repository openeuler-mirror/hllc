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
}

TEST(HlcPerfTest, TEST_HLCPERFUBR)
{
    const char *arg1[] = {"hlcperf ubr"};
    int ret = ParseArgument(sizeof(arg1) / sizeof(char *), (char **)arg1);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg2[] = {"hlcperf", "ubr", "connect", "0.0.0.0:2000"};
    ret = ParseArgument(sizeof(arg2) / sizeof(char *), (char **)arg2);
    EXPECT_EQ(ret, HLC_OK);

    const char *arg3[] = {"hlcperf","ubr", "listen", "0.0.0.0:0"};
    ret = ParseArgument(sizeof(arg3) / sizeof(char *), (char **)arg3);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg4[] = {"hlcperf","ubr", "close", "0.0.0.0:2000"};
    ret = ParseArgument(sizeof(arg4) / sizeof(char *), (char **)arg4);
    EXPECT_EQ(ret, HLC_OK);

    const char *arg5[] = {"hlcperf", "ubr", "send", "0.0.0.0:2000"};
    ret = ParseArgument(sizeof(arg5) / sizeof(char *), (char **)arg5);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg6[] = {"hlcperf","ubr" ,"recv", "0.0.0.0:2000", "1", "2", "3"};
    ret = ParseArgument(sizeof(arg6) / sizeof(char *), (char **)arg6);
    EXPECT_EQ(ret, HLC_OK);

    const char *arg7[] = {"hlcperf", "ubr", "reply", "0.0.0.0:2000", "1", "2", "3"};
    ret = ParseArgument(sizeof(arg7) / sizeof(char *), (char **)arg7);
    EXPECT_EQ(ret, HLC_OK);
}

TEST(HlcPerfTest, TEST_HLCPERFTCP)
{
    const char *arg1[] = {"hlcperf", "tcp"};
    int ret = ParseArgument(sizeof(arg1) / sizeof(char *), (char **)arg1);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg2[] = {"hlcperf", "tcp", "connect", "0.0.0.0:2000"};
    ret = ParseArgument(sizeof(arg2) / sizeof(char *), (char **)arg2);
    EXPECT_EQ(ret, HLC_OK);

    const char *arg3[] = {"hlcperf","tcp", "listen", "0.0.0.0:0"};
    ret = ParseArgument(sizeof(arg3) / sizeof(char *), (char **)arg3);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg4[] = {"hlcperf","tcp", "close", "0.0.0.0:2000"};
    ret = ParseArgument(sizeof(arg4) / sizeof(char *), (char **)arg4);
    EXPECT_EQ(ret, HLC_OK);

    const char *arg5[] = {"hlcperf", "tcp", "send", "0.0.0.0:2000"};
    ret = ParseArgument(sizeof(arg5) / sizeof(char *), (char **)arg5);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg6[] = {"hlcperf","tcp", "recv", "0.0.0.0:2000", "1", "2", "3"};
    ret = ParseArgument(sizeof(arg6) / sizeof(char *), (char **)arg6);
    EXPECT_EQ(ret, HLC_OK);

    const char *arg7[] = {"hlcperf", "tcp", "reply", "0.0.0.0:2000", "1", "2", "3"};
    ret = ParseArgument(sizeof(arg7) / sizeof(char *), (char **)arg7);
    EXPECT_EQ(ret, HLC_OK);
}

TEST(HlcPerfTest, TEST_HLCPERFUDP)
{
    const char *arg1[] = {"hlcperf", "udp"};
    int ret = ParseArgument(sizeof(arg1) / sizeof(char *), (char **)arg1);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg2[] = {"hlcperf", "udp", "send", "0.0.0.0:2000"};
    ret = ParseArgument(sizeof(arg2) / sizeof(char *), (char **)arg2);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg3[] = {"hlcperf","udp", "recv", "0.0.0.0:2000"};
    ret = ParseArgument(sizeof(arg3) / sizeof(char *), (char **)arg3);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg4[] = {"hlcperf", "udp", "reply", "0.0.0.0:2000", "1", "2", "3"};
    ret = ParseArgument(sizeof(arg4) / sizeof(char *), (char **)arg4);
    EXPECT_EQ(ret, HLC_OK);

    const char *arg5[] = {"hlcperf", "udp", "multirecv", "0.0.0.0:2000", "1", "2", "3"};
    ret = ParseArgument(sizeof(arg5) / sizeof(char *), (char **)arg5);
    EXPECT_EQ(ret, HLC_OK);
}

TEST(HlcPerfTest, TEST_TIMEOUT)
{
    const char *arg1[] = {"hlcperf", "timeout"};
    int ret = ParseArgument(sizeof(arg1) / sizeof(char *), (char **)arg1);
    EXPECT_EQ(ret, HLC_ERR);

    const char *arg2[] = {"hlcperf", "timeout", "connect", "0"};
    ret = ParseArgument(sizeof(arg2) / sizeof(char *), (char **)arg2);
    EXPECT_EQ(ret, HLC_OK);
}