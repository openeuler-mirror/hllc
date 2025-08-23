/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: UDP UT头文件
* Created: 2025/08/23
*/

#ifndef UDP_TEST_H_
#define UDP_TEST_H_
#include "hlc.h"

#define MAX_MEM_SEG 64
void *resources[MAX_MEM_SEG] = {0};
static int curSlot = 0;
class UdpTest : public ::testing::Test{
public:
    UdpTest() {}
    virtual ~UdpTest() {}
    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcFini();
        for(int i = 0; i < MAX_MEM_SEG; i++) {
            if(resources[i] != NULL) {
                free(resources[i]);
                resources[i] = NULL;
            }
        }
        curSlot = 0;
    }
};

#endif // UDP_TEST_H_