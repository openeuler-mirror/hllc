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
#include <stdint.h>
#include <time.h>
#include <inttypes.h>
#include "gtest/gtest.h"
#include "hlc_config.h"
#include "latency.h"
#include "hlc.h"
#include "latency_util.h"
#include "latency_mgr.h"
#include "latency_test.h"

#define LATENCY_TEST_NUM 1025
#define P90 0.9
#define P95 0.95
#define P50 0.5
#define P99 0.99
extern LatencyFdStat *g_latencyStats;
TEST_F(LatencyTest, TEST_F) {
    uint32_t ret = HlcInit();
    ASSERT_EQ(ret, HLC_OK);
    InitFdStats(0);
    uint64_t start = LatencyStart();
    usleep(10);
    LatencyEnd(0, TCP_RTT_LATENCY, start);
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(TCP_RTT_LATENCY, 0, &size);
    uint64_t result = LatencyFetchAvg(slots, size);

    printf("Avg latency : %" PRIu64 "\n", result);
    EXPECT_GT(result, 0);
    DestroyFdStats(0);
}

TEST_F(LatencyTest, LATENCY_FILLING_TEST) {
    InitFdStats(0);
    for (uint32_t i = 0; i < LATENCY_TEST_NUM; i++) {
        uint64_t start = LatencyStart();
        usleep(10);
        LatencyEnd(0, TCP_RTT_LATENCY, start);
    }
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(TCP_RTT_LATENCY, 0, &size);
    uint64_t ret = LatencyFetchAvg(slots, size);
    EXPECT_GT(ret, 0);
    printf("Avg latency : %" PRIu64 "\n", ret);
}

TEST_F(LatencyTest, LATENCY_OVERFLOW_TEST) {
    InitFdStats(0);
    for (uint32_t i = 0; i < LATENCY_TEST_NUM; i++) {
        uint64_t start = LatencyStart();
        LatencyTaskStat *taskStat = &g_latencyStats[0].tasks[TCP_RTT_LATENCY];
        uint64_t latencyBefore = taskStat->slots[taskStat->cur].latency;
        usleep(10);
        LatencyEnd(0, TCP_RTT_LATENCY, 0xFFFFFFFFFFFFFFFF);
        uint64_t latencyAfter = taskStat->slots[taskStat->cur].latency;
        EXPECT_EQ(latencyBefore, latencyAfter);
    }
    DestroyFdStats(0);
}

TEST_F(LatencyTest, LATENCY_ENLARGE_PRINT_ALL_TEST) {
    InitFdStats(0);
    ASSERT_EQ(g_latencyStats[0].tasks[CUSTOMIZE_1].capacity, 1024);

    int32_t enlargeSize = 10;
    EnlargeFdStats(0, CUSTOMIZE_1, enlargeSize);
    ASSERT_EQ(g_latencyStats[0].tasks[CUSTOMIZE_1].capacity, enlargeSize);

    for (uint32_t i = 0; i < enlargeSize - 1; i++) {
        uint64_t start = LatencyStart();
        usleep(10);
        LatencyEnd(0, CUSTOMIZE_1, start);
    }
    EXPECT_EQ(g_latencyStats[0].tasks[CUSTOMIZE_1].cur, enlargeSize - 1);

    uint32_t size = 0;
    LatencyStatSlot *slot = LatencyPopFullData(CUSTOMIZE_1, 0, &size);
    EXPECT_EQ(size, enlargeSize);
    ASSERT_TRUE(slot != NULL);
    EXPECT_EQ(g_latencyStats[0].tasks[CUSTOMIZE_1].cur, 0);

    for (int32_t i = 0; i < size; i ++) {
        printf("%d: %" PRIu64 " ", i, slot[i].latency);
    }
    
    printf("\n");
    FREE_PTR(slot);
}

TEST_F(LatencyTest, SORT_TEST) {
    InitFdStats(0);
    for (uint32_t i = 0; i < LATENCY_TEST_NUM; i++) {
        uint64_t start = LatencyStart();
        usleep(10);
        LatencyEnd(0, TCP_RTT_LATENCY, start);
    }
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(TCP_RTT_LATENCY, 0, &size);
    SortSlots(slots, size);
    EXPECT_EQ(LatencyTest::IsSorted(slots, size), HLC_OK);
    
    uint64_t ret = LatencyFetchAvg(slots, size);
    printf("Avg latency : %" PRIu64 "\n", ret);
    EXPECT_GT(ret, 0);

}

TEST_F(LatencyTest, SORT_SMALL_AMOUNT_TEST) {
    DestroyFdStats(0);
    InitFdStats(0);
    for (uint32_t i = 0; i < 1; i++) {
        uint64_t start = LatencyStart();
        usleep(10);
        LatencyEnd(0, TCP_RTT_LATENCY, start);
    }

    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(TCP_RTT_LATENCY, 0, &size);
    SortSlots(slots, size);
    EXPECT_EQ(LatencyTest::IsSorted(slots, size), HLC_OK);

    uint64_t ret = LatencyFetchAvg(slots, size);
    printf("Avg latency : %" PRIu64 "\n", ret);
    EXPECT_GT(ret, 0);

    LatencyPercentileData data = {0};
    RETURN_CODE retCode = LatencyFetchByPercentile(slots, size, &data);
    EXPECT_EQ(retCode, HLC_OK);
}

TEST_F(LatencyTest, PERCENTILE_TEST) {
    InitFdStats(1);
    for (uint32_t i = 0; i < LATENCY_TEST_NUM; i++) {
        uint64_t start = LatencyStart();
        usleep(10);
        LatencyEnd(1, TCP_RTT_LATENCY, start);
    }
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(TCP_RTT_LATENCY, 1, &size);

    LatencyPercentileData data = {0};
    RETURN_CODE ret = LatencyFetchByPercentile(slots, size, &data);
    ASSERT_EQ(ret, HLC_OK);

    printf("p50 latency : %" PRIu64 "\n", data.p50);
    EXPECT_GT(data.p50, 0);

    printf("P90 latency : %" PRIu64 "\n", data.p90);
    EXPECT_GT(data.p90, 0);

    printf("P95 latency : %" PRIu64 "\n", data.p95);
    EXPECT_GT(data.p95, 0);

    printf("p99 latency : %" PRIu64 "\n", data.p99);
    EXPECT_GT(data.p99, 0);
}

TEST_F(LatencyTest, PEEK_TEST) {
    InitFdStats(0);
    for (uint32_t i = 0; i < LATENCY_TEST_NUM; i++) {
        uint64_t start = LatencyStart();
        usleep(1);
        LatencyEnd(0, UBR_CONNECT_LATENCY, start);
    }
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(UBR_CONNECT_LATENCY, 0, &size);
    uint64_t ret = LatencyPeek(slots);
    EXPECT_GT(ret, 0);
    printf("%s head latency in fd(%d) is %" PRIu64 "\n", LATENCY_TYPE_ATTR[UBR_CONNECT_LATENCY].name, 0, ret);
}

TEST_F(LatencyTest, HLC_DESTROY_TEST) {
    HlcFini();
    EXPECT_EQ(NULL, g_latencyStats);
    int32_t ret = HlcInit();
    ASSERT_EQ(ret, HLC_OK);
    EXPECT_TRUE(g_latencyStats != NULL);
}

/* 异常分支与边界覆盖 */
TEST_F(LatencyTest, LATENCY_INVALID_PARAM_TEST) {
    // InitFdStats 非法 fd
    EXPECT_EQ(InitFdStats(-1), HLC_ERR);
    EXPECT_EQ(InitFdStats((int32_t)g_hlcConfig->maxSystemFd), HLC_ERR);

    // DestroyFdStats 非法 fd
    EXPECT_EQ(DestroyFdStats(-1), HLC_ERR);

    // 已初始化再次初始化
    EXPECT_EQ(LatencyInit(), HLC_OK);

    // EnlargeFdStats 不支持扩表的类型
    EXPECT_EQ(EnlargeFdStats(0, TCP_RTT_LATENCY, 10), HLC_ERR);

    // 获取类接口空指针
    LatencyPercentileData data = {0};
    EXPECT_EQ(LatencyFetchByPercentile(NULL, 0, &data), HLC_ERR);
    EXPECT_EQ(LatencyFetchAvg(NULL, 0), 0);
    EXPECT_EQ(LatencyPeek(NULL), 0);

    // fd 超过系统上限
    uint32_t bigFd = g_hlcConfig->maxSystemFd + 1;
    EXPECT_EQ(LatencyPeekByType(TCP_RTT_LATENCY, bigFd), 0);
    uint32_t size = 100;
    EXPECT_EQ(LatencyPopFullData(TCP_RTT_LATENCY, bigFd, &size), (LatencyStatSlot *)NULL);
    EXPECT_EQ(size, 0);

    // 未初始化 fd（tasks 为空）
    EXPECT_EQ(LatencyPeekByType(TCP_RTT_LATENCY, 7), 0);
    size = 100;
    EXPECT_EQ(LatencyPopFullData(TCP_RTT_LATENCY, 7, &size), (LatencyStatSlot *)NULL);
    EXPECT_EQ(size, 0);
}