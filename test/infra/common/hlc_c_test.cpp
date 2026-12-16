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
/*
 * Description: HLC 生命周期接入层（hlc.c）状态机 UT 用例
 *
 * 覆盖点：HlcRuntimeEnter/Leave 计数与退出态拒绝、HlcRuntimeIsExiting、
 * HlcIsShuttingDown、HlcInit 幂等与初始化失败态、HlcFini 全量清理 / 重复调用跳过、
 * HlcFini 在活跃调用未归零时的等待与 EXITING 态对外拒绝进入。
 */


#include <errno.h>
#include <atomic>
#include <chrono>
#include <thread>
#include "gtest/gtest.h"
#include "common.h"
#include "hlc.h"
#include "hlc_runtime.h"

/* hlc_startup.h 未加 extern "C"；common.h 已在此之前以 C++ 方式包含，
 * 此处仅引入 HLC_INIT_LEVEL 枚举与 g_hlcInitLevel 的外部声明。 */
extern "C" {
#include "hlc_startup.h"
/* 定义于 hlc.c 的非静态全局，用于构造初始化失败态。 */
extern bool g_isHlcInitFailed;
}

class HlcRuntimeTest : public ::testing::Test {
public:
    void SetUp() override
    {
        ASSERT_EQ(HlcInit(), HLC_OK);
    }

    void TearDown() override
    {
        /* 每个用例结束时都保证回到 RUNNING；不在 TearDown 主动 Fini，
         * 避免影响同一测试进程内后续测试套件的初始化前提。 */
    }
};

/* ****************************************************************************
测试用例描述:初始化完成后生命周期状态
预期结果:
1. 未处于退出中
2. 未处于 shutting down
**************************************************************************** */
TEST_F(HlcRuntimeTest, RUNTIME_NOT_EXITING_AFTER_INIT)
{
    EXPECT_FALSE(HlcRuntimeIsExiting());
    EXPECT_EQ(HlcIsShuttingDown(), 0);
}

/* ****************************************************************************
测试用例描述:活跃调用计数成对进入/退出
预期结果:
1. 每次 Enter 成功
2. 计数归零前不进入 EXITING
**************************************************************************** */
TEST_F(HlcRuntimeTest, RUNTIME_ENTER_LEAVE_BALANCED)
{
    EXPECT_EQ(HlcRuntimeEnter(), HLC_OK);
    EXPECT_EQ(HlcRuntimeEnter(), HLC_OK);
    EXPECT_FALSE(HlcRuntimeIsExiting());

    HlcRuntimeLeave();
    EXPECT_FALSE(HlcRuntimeIsExiting());

    HlcRuntimeLeave();
    EXPECT_FALSE(HlcRuntimeIsExiting());
}

/* ****************************************************************************
测试用例描述:计数为 0 时调用 Leave（防御分支）
预期结果:不崩溃、不改变状态，后续 Enter/Leave 仍可正常配对
**************************************************************************** */
TEST_F(HlcRuntimeTest, RUNTIME_LEAVE_WITH_ZERO_CALLS)
{
    HlcRuntimeLeave(); /* 计数已为 0，走错误记录分支 */
    EXPECT_FALSE(HlcRuntimeIsExiting());

    EXPECT_EQ(HlcRuntimeEnter(), HLC_OK);
    EXPECT_FALSE(HlcRuntimeIsExiting());
    HlcRuntimeLeave();
}

/* ****************************************************************************
测试用例描述:重复 HlcInit 幂等
预期结果:已处于 ALL 级别时再次 Init 返回成功且仍为 RUNNING
**************************************************************************** */
TEST_F(HlcRuntimeTest, INIT_IDEMPOTENT)
{
    EXPECT_EQ(HlcInit(), HLC_OK);
    EXPECT_EQ(HlcInit(), HLC_OK);
    EXPECT_FALSE(HlcRuntimeIsExiting());
    EXPECT_EQ(HlcIsShuttingDown(), 0);
}

/* ****************************************************************************
测试用例描述:初始化失败标记存在时 HlcInit 直接返回错误
预期结果:
1. g_isHlcInitFailed=true 时 HlcInit 返回 HLC_ERR
2. 清除标记并恢复级别后 HlcInit 成功
**************************************************************************** */
TEST_F(HlcRuntimeTest, INIT_FAILED_FLAG_RETURNS_ERROR)
{
    const HLC_INIT_LEVEL savedLevel = g_hlcInitLevel;
    const bool savedFailed = g_isHlcInitFailed;

    g_hlcInitLevel = HLC_INIT_NONE;
    g_isHlcInitFailed = true;
    EXPECT_EQ(HlcInit(), HLC_ERR);

    g_isHlcInitFailed = savedFailed;
    g_hlcInitLevel = savedLevel;
    EXPECT_EQ(HlcInit(), HLC_OK);
    EXPECT_FALSE(HlcRuntimeIsExiting());
}

/* ****************************************************************************
测试用例描述:HlcFini 全量清理后，再次 HlcFini 因状态非 RUNNING 而跳过
预期结果:
1. 首次 Fini 完成全量清理，级别归 NONE、状态 FINI、shutting down 置位
2. 二次 Fini 不再执行清理流程
3. 重新 HlcInit 后恢复 RUNNING 且 shutting down 复位
**************************************************************************** */
TEST_F(HlcRuntimeTest, FINI_SKIP_WHEN_NOT_RUNNING)
{
    HlcFini();
    EXPECT_EQ(g_hlcInitLevel, HLC_INIT_NONE);
    EXPECT_FALSE(HlcRuntimeIsExiting());
    EXPECT_EQ(HlcIsShuttingDown(), 1);

    /* 第二次 Fini：状态已为 FINI，CAS 失败走跳过分支，不应再改动级别 */
    HlcFini();
    EXPECT_EQ(g_hlcInitLevel, HLC_INIT_NONE);
    EXPECT_FALSE(HlcRuntimeIsExiting());

    EXPECT_EQ(HlcInit(), HLC_OK);
    EXPECT_EQ(HlcIsShuttingDown(), 0);
    EXPECT_FALSE(HlcRuntimeIsExiting());
}

/* ****************************************************************************
测试用例描述:存在活跃调用时 HlcFini 进入 EXITING 并等待；此时新调用被拒绝
预期结果:
1. HlcFini 置 EXITING / shutting down 后阻塞等待活跃调用归零
2. EXITING 期间 HlcRuntimeEnter 返回 HLC_ERR 且 errno=ECANCELED
3. 活跃调用 Leave 后唤醒 HlcFini，完成清理
4. 重新 HlcInit 后恢复 RUNNING
**************************************************************************** */
TEST_F(HlcRuntimeTest, FINI_WAIT_AND_REJECT_ENTER_WHILE_EXITING)
{
    ASSERT_EQ(HlcRuntimeEnter(), HLC_OK); /* 持有 1 个活跃调用，阻止 Fini 立即完成 */

    std::atomic<bool> finiDone(false);
    std::thread finiThread([&finiDone]() {
        HlcFini();
        finiDone.store(true);
    });

    bool exiting = false;
    for (int i = 0; i < 2000; ++i) {
        if (HlcRuntimeIsExiting()) {
            exiting = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_TRUE(exiting);
    EXPECT_EQ(HlcIsShuttingDown(), 1);

    errno = 0;
    EXPECT_EQ(HlcRuntimeEnter(), HLC_ERR);
    EXPECT_EQ(errno, ECANCELED);

    /* 释放最后一个活跃调用，触发 Fini 等待的广播并让其完成清理 */
    HlcRuntimeLeave();
    finiThread.join();
    EXPECT_TRUE(finiDone.load());

    EXPECT_FALSE(HlcRuntimeIsExiting());
    EXPECT_EQ(g_hlcInitLevel, HLC_INIT_NONE);

    EXPECT_EQ(HlcInit(), HLC_OK);
    EXPECT_EQ(HlcIsShuttingDown(), 0);
    EXPECT_FALSE(HlcRuntimeIsExiting());
}

/* ****************************************************************************
测试用例描述:登记 HlcFini 到 atexit
预期结果:重复登记均返回成功（atexit 后进先出，HlcFini 内部 CAS 保证只清理一次）
**************************************************************************** */
TEST_F(HlcRuntimeTest, ATEXIT_REGISTER_RETURNS_OK)
{
    EXPECT_EQ(HlcAtexitRegister(), HLC_OK);
    EXPECT_EQ(HlcAtexitRegister(), HLC_OK);
}
