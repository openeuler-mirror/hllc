/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
 
#include "gtest/gtest.h"
#include "common.h"
#include "hlc.h"


TEST(HLC_TEST, TEST_1_1) {
    EXPECT_EQ(7 * 6, 42);
    HlcInit(1);
    HlcInit(0);
}


int main(int argc, char *argv[])
{
    testing::InitGoogleTest(&argc, argv);

    int ret = RUN_ALL_TESTS();
    return ret;
}

