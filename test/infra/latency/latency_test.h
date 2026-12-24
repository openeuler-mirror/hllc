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
    static int32_t IsSorted(LatencyStatSlot *slots, uint32_t cap)
    {
        if (cap <= 1) {
            return HLC_OK;
        }
        for (uint32_t i = 0; i < cap - 1; i++) {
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