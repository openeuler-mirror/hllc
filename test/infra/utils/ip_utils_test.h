/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <iostream>
#include <stdio.h>
#include <string>
#include "gtest/gtest.h"
#include "hlc.h"
#include "hlc_config.h"
#include "ip_utils.h"
#include "stub.h"

class IpUtilsTest : public ::testing::Test{
public:
    IpUtilsTest() {
    }

    virtual ~IpUtilsTest() {
    }
    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcConfigInit();
        HlcFini();
    }
};
