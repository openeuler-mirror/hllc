/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: UDP UT头文件
* Created: 2025/08/23
*/

#ifndef UDP_TEST_H_
#define UDP_TEST_H_
#include "latency.h"
#include "hlc.h"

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
    }
};

#endif // UDP_TEST_H_