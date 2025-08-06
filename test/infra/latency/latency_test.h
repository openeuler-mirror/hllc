/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: latency test头文件
* Created: 2025/07/18
 */

#ifndef LATENCY_TEST_H_
#define LATENCY_TEST_H_
#include "hlc.h"
#include "latency_test.h"
class LatencyTest : public ::testing::Test{
public:
    LatencyTest() {}
    virtual ~LatencyTest() {}
    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }
    static int32_t IsSorted(LatencyStatSlot *slots)
    {
        uint32_t maxStat = g_hlcConfig->latencyStatNum;
        if (maxStat <= 1) {
            return HLC_OK;
        }

        for (uint32_t i = 0; i < maxStat - 1; i++) {
            if ((slots + i + 1)->latency == 0) {
                continue;
            }
            if ((slots + i)->latency > (slots + i + 1)->latency) {
                printf("i: %d, value i : %lu, value i+1: %lu\n", i, (slots + i)->latency, (slots + i + 1)->latency);
                return HLC_ERR;
            }
        }
        return HLC_OK;
    }
};
#endif // LATENCY_TEST_H_