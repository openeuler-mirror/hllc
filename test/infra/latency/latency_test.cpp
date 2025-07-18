/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: latency test case
* Created: 2025/07/18
 */
#include <stdint.h>
#include "gtest/gtest.h"
#include "latency.h"
#include "latency_mgr.h"

TEST(LatencyTest, TEST) {
    uint64_t start = LatencyStart();
    LatencyEnd(TCP_RTT_LATENCY, start);
    EXPECT_EQ(LatencyFetchP90(TCP_RTT_LATENCY), 0);
}