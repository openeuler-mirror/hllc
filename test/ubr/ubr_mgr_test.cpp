/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <pthread.h>
#include "securec.h"
#include "gtest/gtest.h"
#include "stub.h"
#include "hlc.h"
#include "thread_lock.h"
#include "latency_mgr.h"
#include "ubr_mgr.h"

#define THREADS 4
#define PRE_THREADS_TRX_NUMS 10
#define PRE_THREADS_LISTENER_NUMS 4

int g_trxSum = 0;
int g_listenerSum = 0;
pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;

class UbrMgrTest : public ::testing::Test{
public:
    UbrMgrTest() {
    }
 
    virtual ~UbrMgrTest() {
    }

    static void SetUpTestCase() {
        HlcInit();
        InitFdStats(0);
    }

    static void TearDownTestCase()
    {
        HlcFini();
    }
};

void *AcquireTrx(void *start)
{
    uint32_t start_id = *(uint32_t *)start;
    for (int i = start_id * PRE_THREADS_TRX_NUMS; i < (start_id + 1) * PRE_THREADS_TRX_NUMS; i++) {
        LOCK_GUARD(g_mtx);
        UbrTrx *trx;
        EXPECT_EQ(AcquireUbrTrxFromMgr(&trx), HLC_OK);
        g_trxSum += i;
    }
    return NULL;
}

TEST_F(UbrMgrTest, TEST_ACQUIRE_TRX) {
    pthread_t tid[THREADS];
    uint32_t nums[THREADS];
    for (uint32_t i = 0; i < THREADS; ++i) {
        nums[i] = i;
        pthread_create(&tid[i], NULL, AcquireTrx, &nums[i]);
    }

    for (uint32_t i = 0; i < THREADS; ++i) {
        pthread_join(tid[i], NULL);
    }

    EXPECT_EQ(g_trxSum, 780);
}

TEST_F(UbrMgrTest, TEST_ACQUIRE_TRX_FAIL) {
    EXPECT_EQ(AcquireUbrTrxFromMgr(NULL), HLC_ERR);
}

void *ReleaseTrx(void *start)
{
    uint32_t start_id = *(uint32_t *)start;
    for (int i = start_id * PRE_THREADS_TRX_NUMS; i < (start_id + 1) * PRE_THREADS_TRX_NUMS; i++) {
        LOCK_GUARD(g_mtx);
        UbrTrx trx;
        trx.trxMgrIndex = i;
        EXPECT_EQ(ReleaseUbrTrxFromMgr(&trx), HLC_OK);
        g_trxSum -= i;
    }
    return NULL;
}

TEST_F(UbrMgrTest, TEST_RELEASE_TRX) {
    pthread_t tid[THREADS];
    uint32_t nums[THREADS];
    for (uint32_t i = 0; i < THREADS; ++i) {
        nums[i] = i;
        pthread_create(&tid[i], NULL, ReleaseTrx, &nums[i]);
    }

    for (uint32_t i = 0; i < THREADS; ++i) {
        pthread_join(tid[i], NULL);
    }

    EXPECT_EQ(g_trxSum, 0);
}

TEST_F(UbrMgrTest, TEST_RELEASE_TRX_FAIL) {
    EXPECT_EQ(ReleaseUbrTrxFromMgr(NULL), HLC_ERR);
}

void *AcquireListener(void *start)
{
    uint32_t start_id = *(uint32_t *)start;
    for (int i = start_id * PRE_THREADS_LISTENER_NUMS; i < (start_id + 1) * PRE_THREADS_LISTENER_NUMS; i++) {
        LOCK_GUARD(g_mtx);
        UbrListener *listener;
        EXPECT_EQ(AcquireUbrListenerFromMgr(&listener), HLC_OK);
        g_listenerSum += i;
    }
    return NULL;
}

TEST_F(UbrMgrTest, TEST_ACQUIRE_LISTENER) {
    pthread_t tid[THREADS];
    uint32_t nums[THREADS];
    for (uint32_t i = 0; i < THREADS; ++i) {
        nums[i] = i;
        pthread_create(&tid[i], NULL, AcquireListener, &nums[i]);
    }

    for (uint32_t i = 0; i < THREADS; ++i) {
        pthread_join(tid[i], NULL);
    }

    EXPECT_EQ(g_listenerSum, 120);
}

TEST_F(UbrMgrTest, TEST_ACQUIRE_LISTENER_FAIL) {
    EXPECT_EQ(AcquireUbrListenerFromMgr(NULL), HLC_ERR);
}

void *ReleaseListener(void *start)
{
    uint32_t start_id = *(uint32_t *)start;
    for (int i = start_id * PRE_THREADS_LISTENER_NUMS; i < (start_id + 1) * PRE_THREADS_LISTENER_NUMS; i++) {
        LOCK_GUARD(g_mtx);
        UbrListener listener;
        listener.listenerMgrIndex = i;
        EXPECT_EQ(ReleaseUbrListenerFromMgr(&listener), HLC_OK);
        g_listenerSum -= i;
    }
    return NULL;
}

TEST_F(UbrMgrTest, TEST_RELEASE_LISTENER) {
    pthread_t tid[THREADS];
    uint32_t nums[THREADS];
    for (uint32_t i = 0; i < THREADS; ++i) {
        nums[i] = i;
        pthread_create(&tid[i], NULL, ReleaseListener, &nums[i]);
    }

    for (uint32_t i = 0; i < THREADS; ++i) {
        pthread_join(tid[i], NULL);
    }

    EXPECT_EQ(g_listenerSum, 0);
}

TEST_F(UbrMgrTest, TEST_RELEASE_LISTENER_FAIL) {
    EXPECT_EQ(ReleaseUbrListenerFromMgr(NULL), HLC_ERR);
}

void* mallocStub(size_t size)
{
    return NULL;
}

errno_t memsetStub(void *dest, size_t destMax, int c, size_t count)
{
    return 1;
}

TEST_F(UbrMgrTest, TEST_UBRMGR_INIT_FAIL) {
    Stub stub;
    stub.set(malloc, mallocStub);
    EXPECT_EQ(UbrMgrInit(), HLC_ERR);
    stub.reset(malloc);

    stub.set(memset_s, memsetStub);
    EXPECT_EQ(UbrMgrInit(), HLC_ERR);
    stub.reset(memset_s);
}

TEST_F(UbrMgrTest, TEST_UBRMGR_GETCNT_FAIL) {
    EXPECT_EQ(GetHlcDealMsgMaxCnt(1, NULL), HLC_ERR);
}

TEST_F(UbrMgrTest, TEST_UBRMGR_END) {
    UbrMgrFini();
    UbrMgrInit();
}

/**
 * 场景: LinkInfoInit 申请链路信息表，LinkInfoFini 释放并复位计数
 * 预期: 初始化后两张表非空；释放后均为空且 linkNum 归零，重复 Fini 安全
 */
TEST_F(UbrMgrTest, TEST_LINK_INFO_INIT_FINI) {
    LinkInfoInit();
    EXPECT_NE(g_linkInfoMgr.allLinkInfo, (void *)NULL);
    EXPECT_NE(g_linkInfoMgr.linkMgrUnitStatus, (void *)NULL);

    g_linkInfoMgr.linkNum = 1;
    LinkInfoFini();
    EXPECT_EQ(g_linkInfoMgr.allLinkInfo, (void *)NULL);
    EXPECT_EQ(g_linkInfoMgr.linkMgrUnitStatus, (void *)NULL);
    EXPECT_EQ(g_linkInfoMgr.linkNum, 0u);

    /* 已释放后再次调用应直接返回 */
    LinkInfoFini();
    EXPECT_EQ(g_linkInfoMgr.allLinkInfo, (void *)NULL);

    /* 恢复现场，避免影响后续用例 */
    LinkInfoInit();
}

/**
 * 场景: 配置未初始化时 LinkInfoInit 直接返回
 * 预期: g_hlcConfig 为 NULL 时不做任何分配
 */
TEST_F(UbrMgrTest, TEST_LINK_INFO_INIT_NO_CONFIG) {
    LinkInfoFini(); // 先释放，确认 NULL 配置不会重新分配
    HlcConfig *saved = g_hlcConfig;
    g_hlcConfig = NULL;
    LinkInfoInit();
    EXPECT_EQ(g_linkInfoMgr.allLinkInfo, (void *)NULL);
    g_hlcConfig = saved;
    LinkInfoInit();
}
