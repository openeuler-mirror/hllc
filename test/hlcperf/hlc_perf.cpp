/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <stdio.h>
#include "gtest/gtest.h"
#include "hlcparse.h"
#include "common.h"
#include "stub.h"
 
class HlcPerfTest : public ::testing::Test{
public:
    HlcPerfTest() {
    }
 
    virtual ~HlcPerfTest() {
    }
};

TEST(HlcPerfTest, TEST_SYS_LOG_PRINT) {
    EXPECT_EQ(0, HLC_ERR);
}
