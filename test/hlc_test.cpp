/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include "gtest/gtest.h"
#include "common.h"
#include "hlc.h"
#include "log.h"
#include "stub.h"

int HlcLogInitStub()
{
    return HLC_ERR;
}

TEST(HLC_TEST, TEST_HLC_INIT_FAIL) {
    Stub stub;
    stub.set(HlcLogInit, HlcLogInitStub);
    EXPECT_EQ(HlcInit(), HLC_ERR);
    stub.reset(HlcLogInit);
}

int main(int argc, char *argv[])
{
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

