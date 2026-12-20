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

#include <pthread.h>
#include "securec.h"
#include "gtest/gtest.h"
#include "stub.h"
#include "hlc.h"
#include "ubr_wait_util.h"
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
    void TearDown() override { WaitUbrAsyncClear(); }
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

/* ------------------------------------------------------------------------------------------------
 * fork 相关能力单元测试
 * ---------------------------------------------------------------------------------------------- */

struct UbrMgrBackup {
    UbrMgr mgr;
};

extern "C" {
extern pthread_mutex_t g_ubrTrxMgrMtx;
extern pthread_mutex_t g_ubrListenerMgrMtx;
extern pthread_mutex_t g_linkInfoMgrMtx;
}

static RETURN_CODE SimpleHBTimerStub(UbrTrx *trx)
{
    UNREFERENCE_PARAM(trx);
    return HLC_OK;
}

static RETURN_CODE SimpleCloseTimerStub(UbrTrx *trx)
{
    UNREFERENCE_PARAM(trx);
    return HLC_OK;
}

static RETURN_CODE FailTimerStub(UbrTrx *trx)
{
    UNREFERENCE_PARAM(trx);
    return HLC_ERR;
}

static void BackupUbrMgr(UbrMgrBackup *backup)
{
    backup->mgr = g_ubrMgr;
}

static void RestoreUbrMgr(const UbrMgrBackup *backup)
{
    free(g_ubrMgr.trxMgr);
    free(g_ubrMgr.trxMgrUnitStatus);
    free(g_ubrMgr.listenerMgr);
    free(g_ubrMgr.listenerMgrUnitStatus);
    g_ubrMgr = backup->mgr;
}

static void FreeUbrMgrArrays(void)
{
    g_ubrMgr.trxMgr = NULL;
    g_ubrMgr.trxMgrUnitStatus = NULL;
    g_ubrMgr.listenerMgr = NULL;
    g_ubrMgr.listenerMgrUnitStatus = NULL;
    g_ubrMgr.trxCap = 0;
    g_ubrMgr.trxNum = 0;
    g_ubrMgr.listenerCap = 0;
    g_ubrMgr.listenerNum = 0;
}

static void ResetTrxToLive(UbrTrx *trx, UbrTrxType type, const char *name, uint8_t *addr)
{
    (void)memset(trx, 0, sizeof(*trx));
    trx->type = type;
    ATOMIC_STORE(trx->closeCnt, MAX_CLOSE_COUNT);
    ATOMIC_STORE(trx->closeState, UBR_CLOSE_FIRST);
    trx->localShm.addr = addr;
    trx->localShm.len = 64;
    (void)snprintf_s(trx->localShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", name);
}

static void SetShm(SHM *shm, const char *name, uint8_t *addr, size_t len)
{
    (void)memset(shm, 0, sizeof(*shm));
    shm->addr = addr;
    shm->len = len;
    (void)snprintf_s(shm->name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", name);
}

/**
 * 场景: fork 时刻存在活动 trx / 活动 listener / 均已关闭等组合
 * 预期: 仅当存在“已映射且未进入关闭流程”的 trx 或已映射 listener 时返回 true
 */
TEST_F(UbrMgrTest, TEST_UBR_HAS_LIVE_INHERITED_CONNECTION) {
    UbrMgrBackup backup;
    BackupUbrMgr(&backup);
    FreeUbrMgrArrays();

    EXPECT_FALSE(UbrHasLiveInheritedConnection());

    g_ubrMgr.trxCap = 2;
    g_ubrMgr.trxMgr = (UbrTrx *)calloc(2, sizeof(UbrTrx));
    g_ubrMgr.trxMgrUnitStatus = (UbrMgrUnitStatus *)calloc(2, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.trxMgr, nullptr);
    ASSERT_NE(g_ubrMgr.trxMgrUnitStatus, nullptr);

    uint8_t localAddr[64] = {0};
    ResetTrxToLive(&g_ubrMgr.trxMgr[0], TCP_TRX, "HLC_TRX_LIVE", localAddr);
    EXPECT_FALSE(UbrHasLiveInheritedConnection()); // 槽位 FREE，不计入

    g_ubrMgr.trxMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
    EXPECT_TRUE(UbrHasLiveInheritedConnection());

    g_ubrMgr.trxMgr[0].localShm.addr = NULL;
    EXPECT_FALSE(UbrHasLiveInheritedConnection());

    g_ubrMgr.trxMgr[0].localShm.addr = localAddr;
    ATOMIC_STORE(g_ubrMgr.trxMgr[0].closeCnt, MAX_CLOSE_COUNT - 1);
    EXPECT_FALSE(UbrHasLiveInheritedConnection()); // 已进入关闭流程

    ATOMIC_STORE(g_ubrMgr.trxMgr[0].closeCnt, MAX_CLOSE_COUNT);
    ATOMIC_STORE(g_ubrMgr.trxMgr[0].closeState, UBR_CLOSE_SECOND);
    EXPECT_FALSE(UbrHasLiveInheritedConnection());

    /* 仅 listener 活动 */
    ATOMIC_STORE(g_ubrMgr.trxMgr[0].closeState, UBR_CLOSE_FIRST);
    g_ubrMgr.trxMgrUnitStatus[0] = UBR_MGR_UNIT_FREE;
    g_ubrMgr.listenerCap = 1;
    g_ubrMgr.listenerMgr = (UbrListener *)calloc(1, sizeof(UbrListener));
    g_ubrMgr.listenerMgrUnitStatus = (UbrMgrUnitStatus *)calloc(1, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.listenerMgr, nullptr);
    ASSERT_NE(g_ubrMgr.listenerMgrUnitStatus, nullptr);
    g_ubrMgr.listenerMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
    EXPECT_FALSE(UbrHasLiveInheritedConnection()); // listener shm 未映射
    g_ubrMgr.listenerMgr[0].listenerShm.addr = localAddr;
    EXPECT_TRUE(UbrHasLiveInheritedConnection());

    RestoreUbrMgr(&backup);
}

/**
 * 场景: 收集 fork 时继承的 shm，包含 4 个 trx shm、listener shm、重复名称与非法条目
 * 预期: 非法参数返回 0；合法条目按 name 去重后全部收集，数量与内容正确
 */
TEST_F(UbrMgrTest, TEST_UBR_COLLECT_LOCAL_INHERITED_SHM) {
    UbrMgrBackup backup;
    BackupUbrMgr(&backup);
    FreeUbrMgrArrays();

    EXPECT_EQ(UbrCollectLocalInheritedShm(NULL), 0U);
    SHM *shms = reinterpret_cast<SHM *>(0x1);
    EXPECT_EQ(UbrCollectLocalInheritedShm(&shms), 0U);
    EXPECT_EQ(shms, nullptr);

    g_ubrMgr.trxCap = 2;
    g_ubrMgr.trxMgr = (UbrTrx *)calloc(2, sizeof(UbrTrx));
    g_ubrMgr.trxMgrUnitStatus = (UbrMgrUnitStatus *)calloc(2, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.trxMgr, nullptr);
    ASSERT_NE(g_ubrMgr.trxMgrUnitStatus, nullptr);
    uint8_t addr[64] = {0};
    ResetTrxToLive(&g_ubrMgr.trxMgr[0], TCP_TRX, "HLC_LOCAL", addr);
    SetShm(&g_ubrMgr.trxMgr[0].localMetaShm, "HLC_LOCAL_META", addr, 32);
    SetShm(&g_ubrMgr.trxMgr[0].remoteShm, "HLC_REMOTE", addr, 32);
    SetShm(&g_ubrMgr.trxMgr[0].remoteMetaShm, "HLC_REMOTE_META", addr, 32);
    SetShm(&g_ubrMgr.trxMgr[0].localMetaShm, "HLC_LOCAL_META", addr, 32); // 重复名，应去重
    g_ubrMgr.trxMgrUnitStatus[0] = UBR_MGR_UNIT_USED;

    g_ubrMgr.listenerCap = 1;
    g_ubrMgr.listenerMgr = (UbrListener *)calloc(1, sizeof(UbrListener));
    g_ubrMgr.listenerMgrUnitStatus = (UbrMgrUnitStatus *)calloc(1, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.listenerMgr, nullptr);
    ASSERT_NE(g_ubrMgr.listenerMgrUnitStatus, nullptr);
    g_ubrMgr.listenerMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
    SetShm(&g_ubrMgr.listenerMgr[0].listenerShm, "HLC_LISTENER", addr, 32);

    uint32_t shmNum = UbrCollectLocalInheritedShm(&shms);
    ASSERT_NE(shms, nullptr);
    EXPECT_EQ(shmNum, 5U); // 4 个 trx shm + 1 个 listener shm
    EXPECT_STREQ(shms[0].name, "HLC_LOCAL");
    EXPECT_STREQ(shms[1].name, "HLC_LOCAL_META");
    EXPECT_STREQ(shms[2].name, "HLC_REMOTE");
    EXPECT_STREQ(shms[3].name, "HLC_REMOTE_META");
    EXPECT_STREQ(shms[4].name, "HLC_LISTENER");
    EXPECT_EQ(shms[4].addr, addr);

    /* 未映射 listener 与非法 shm 条目被跳过 */
    g_ubrMgr.listenerMgr[0].listenerShm.addr = NULL;
    g_ubrMgr.trxMgr[0].remoteShm.addr = NULL;
    g_ubrMgr.trxMgr[0].remoteShm.len = 0;
    free(shms);
    shms = NULL;
    EXPECT_EQ(UbrCollectLocalInheritedShm(&shms), 3U);

    free(shms);
    RestoreUbrMgr(&backup);
}

/**
 * 场景: keep-mode 子进程将重映射后的新地址回写 trx/listener 的 SHM 槽位与派生指针
 * 预期: 命中条目按 delta 平移派生指针；NULL 派生指针保持 NULL；重映射失败条目整体置空；未命中条目不变
 */
TEST_F(UbrMgrTest, TEST_UBR_REINIT_INHERITED_SHM_ADDRS) {
    UbrMgrBackup backup;
    BackupUbrMgr(&backup);
    FreeUbrMgrArrays();

    EXPECT_EQ(UbrReinitInheritedShmAddrs(NULL, 0), 0U);
    SHM empty[1] = {};
    EXPECT_EQ(UbrReinitInheritedShmAddrs(empty, 0), 0U);

    g_ubrMgr.trxCap = 1;
    g_ubrMgr.trxMgr = (UbrTrx *)calloc(1, sizeof(UbrTrx));
    g_ubrMgr.trxMgrUnitStatus = (UbrMgrUnitStatus *)calloc(1, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.trxMgr, nullptr);
    ASSERT_NE(g_ubrMgr.trxMgrUnitStatus, nullptr);
    uint8_t oldBase[256] = {0};
    uint8_t newBase[256] = {0};
    UbrTrx *trx = &g_ubrMgr.trxMgr[0];
    ResetTrxToLive(trx, TCP_TRX, "HLC_LOCAL", oldBase);
    trx->ubrTx.localTxEventQ.addr = oldBase + 0x10;
    trx->ubrRx.localRxEventQ.addr = NULL;
    trx->ubrTx.localDataStatusQ.addr = oldBase + 0x20;
    trx->ubrRx.localDataQ.addr = oldBase + 0x30;
    SetShm(&trx->localMetaShm, "HLC_LOCAL_META", oldBase + 0x40, 32);
    trx->ubrTx.localMetaStatusQ.addr = oldBase + 0x50;
    g_ubrMgr.trxMgrUnitStatus[0] = UBR_MGR_UNIT_USED;

    SHM mapped[2] = {};
    SetShm(&mapped[0], "HLC_LOCAL", newBase, 64);
    SetShm(&mapped[1], "HLC_LOCAL_META", NULL, 32); // 重映射失败
    uint32_t updated = UbrReinitInheritedShmAddrs(mapped, 2);
    EXPECT_EQ(updated, 2U); // local 命中回写 + localMeta 命中但重映射失败置空
    EXPECT_EQ(trx->localShm.addr, newBase);
    EXPECT_EQ(trx->ubrTx.localTxEventQ.addr, newBase + 0x10);
    EXPECT_EQ(trx->ubrRx.localRxEventQ.addr, nullptr);
    EXPECT_EQ(trx->ubrTx.localDataStatusQ.addr, newBase + 0x20);
    EXPECT_EQ(trx->ubrRx.localDataQ.addr, newBase + 0x30);
    EXPECT_EQ(trx->localMetaShm.addr, nullptr);
    EXPECT_EQ(trx->ubrTx.localMetaStatusQ.addr, nullptr);

    /* listener 回写 */
    g_ubrMgr.listenerCap = 1;
    g_ubrMgr.listenerMgr = (UbrListener *)calloc(1, sizeof(UbrListener));
    g_ubrMgr.listenerMgrUnitStatus = (UbrMgrUnitStatus *)calloc(1, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.listenerMgr, nullptr);
    ASSERT_NE(g_ubrMgr.listenerMgrUnitStatus, nullptr);
    g_ubrMgr.listenerMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
    SetShm(&g_ubrMgr.listenerMgr[0].listenerShm, "HLC_LISTENER", oldBase + 0x80, 32);
    SetShm(&mapped[0], "HLC_LISTENER", newBase + 0x80, 32);
    EXPECT_EQ(UbrReinitInheritedShmAddrs(mapped, 1), 1U);
    EXPECT_EQ(g_ubrMgr.listenerMgr[0].listenerShm.addr, newBase + 0x80);

    RestoreUbrMgr(&backup);
}

/**
 * 场景: fork 前置提升/回滚 trx 共享引用计数
 * 预期: 只处理活动 TCP/UDP trx；0→2、N→N+1；回滚仅在计数>1 时递减
 */
TEST_F(UbrMgrTest, TEST_UBR_TRX_FORK_BUMP_AND_ROLLBACK) {
    UbrMgrBackup backup;
    BackupUbrMgr(&backup);
    FreeUbrMgrArrays();

    EXPECT_EQ(UbrTrxForkBumpLiveTcpTrxs(), 0U);
    UbrTrxForkRollbackLiveTcpTrxs(); // 无 manager 时安全返回

    g_ubrMgr.trxCap = 4;
    g_ubrMgr.trxMgr = (UbrTrx *)calloc(4, sizeof(UbrTrx));
    g_ubrMgr.trxMgrUnitStatus = (UbrMgrUnitStatus *)calloc(4, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.trxMgr, nullptr);
    ASSERT_NE(g_ubrMgr.trxMgrUnitStatus, nullptr);
    uint8_t tcpShm[64] = {0};
    uint8_t udpShm[64] = {0};
    uint8_t otherShm[64] = {0};
    ResetTrxToLive(&g_ubrMgr.trxMgr[0], TCP_TRX, "HLC_TCP", tcpShm);
    ResetTrxToLive(&g_ubrMgr.trxMgr[1], UDP_TRX, "HLC_UDP", udpShm);
    ResetTrxToLive(&g_ubrMgr.trxMgr[2], UBR_TRX, "HLC_UBR", otherShm);
    ResetTrxToLive(&g_ubrMgr.trxMgr[3], TCP_TRX, "HLC_TCP_FREE", otherShm);
    g_ubrMgr.trxMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
    g_ubrMgr.trxMgrUnitStatus[1] = UBR_MGR_UNIT_USED;
    g_ubrMgr.trxMgrUnitStatus[2] = UBR_MGR_UNIT_USED;
    g_ubrMgr.trxMgrUnitStatus[3] = UBR_MGR_UNIT_FREE;
    g_ubrMgr.trxCap = 4;

    AtomicInt *tcpCnt = reinterpret_cast<AtomicInt *>(tcpShm + UBR_TRX_FORK_REF_OFFSET);
    AtomicInt *udpCnt = reinterpret_cast<AtomicInt *>(udpShm + UBR_TRX_FORK_REF_OFFSET);
    ATOMIC_STORE((*tcpCnt), 0);
    ATOMIC_STORE((*udpCnt), 1);
    EXPECT_EQ(UbrTrxForkBumpLiveTcpTrxs(), 2U);
    EXPECT_EQ(ATOMIC_LOAD((*tcpCnt)), 2);
    EXPECT_EQ(ATOMIC_LOAD((*udpCnt)), 2);

    UbrTrxForkRollbackLiveTcpTrxs();
    EXPECT_EQ(ATOMIC_LOAD((*tcpCnt)), 1);
    EXPECT_EQ(ATOMIC_LOAD((*udpCnt)), 1);

    ATOMIC_STORE((*tcpCnt), 2);
    ATOMIC_STORE((*udpCnt), 0);
    EXPECT_EQ(UbrTrxForkBumpLiveTcpTrxs(), 2U);
    EXPECT_EQ(ATOMIC_LOAD((*tcpCnt)), 3);
    EXPECT_EQ(ATOMIC_LOAD((*udpCnt)), 2);

    RestoreUbrMgr(&backup);
}

/**
 * 场景: fork 前置提升/回滚 listener 共享引用计数
 * 预期: 只处理已映射的活动 listener；计数 0→2、N→N+1；回滚仅在计数>1 时递减
 */
TEST_F(UbrMgrTest, TEST_UBR_LISTENER_FORK_BUMP_AND_ROLLBACK) {
    UbrMgrBackup backup;
    BackupUbrMgr(&backup);
    FreeUbrMgrArrays();

    EXPECT_EQ(UbrListenerForkBumpLive(), 0U);
    UbrListenerForkRollbackLive();

    g_ubrMgr.listenerCap = 2;
    g_ubrMgr.listenerMgr = (UbrListener *)calloc(2, sizeof(UbrListener));
    g_ubrMgr.listenerMgrUnitStatus = (UbrMgrUnitStatus *)calloc(2, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.listenerMgr, nullptr);
    ASSERT_NE(g_ubrMgr.listenerMgrUnitStatus, nullptr);
    uint8_t *listenerBuf = (uint8_t *)malloc(SHM_ALLOC_SIZE);
    ASSERT_NE(listenerBuf, nullptr);
    SetShm(&g_ubrMgr.listenerMgr[0].listenerShm, "HLC_LISTENER", listenerBuf, SHM_ALLOC_SIZE);
    SetShm(&g_ubrMgr.listenerMgr[1].listenerShm, "HLC_LISTENER2", NULL, SHM_ALLOC_SIZE);
    g_ubrMgr.listenerMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
    g_ubrMgr.listenerMgrUnitStatus[1] = UBR_MGR_UNIT_USED;

    AtomicInt *cnt = reinterpret_cast<AtomicInt *>(listenerBuf + UBR_LISTENER_FORK_REF_OFFSET);
    ATOMIC_STORE((*cnt), 0);
    EXPECT_EQ(UbrListenerForkBumpLive(), 1U);
    EXPECT_EQ(ATOMIC_LOAD((*cnt)), 2);
    UbrListenerForkRollbackLive();
    EXPECT_EQ(ATOMIC_LOAD((*cnt)), 1);

    ATOMIC_STORE((*cnt), 1);
    EXPECT_EQ(UbrListenerForkBumpLive(), 1U);
    EXPECT_EQ(ATOMIC_LOAD((*cnt)), 2);
    UbrListenerForkRollbackLive();
    EXPECT_EQ(ATOMIC_LOAD((*cnt)), 1);

    free(listenerBuf);
    RestoreUbrMgr(&backup);
}

/**
 * 场景: keep-mode 子进程重建继承连接的心跳/close timer
 * 预期: 无 manager 或无非活动 trx 返回 0；活动 trx 成功注册后计数为 1；注册失败不计数
 */
TEST_F(UbrMgrTest, TEST_UBR_REARM_INHERITED_TIMERS) {
    UbrMgrBackup backup;
    BackupUbrMgr(&backup);
    FreeUbrMgrArrays();

    EXPECT_EQ(UbrReArmInheritedHeartbeats(), 0U);
    EXPECT_EQ(UbrReArmInheritedCloseTimers(), 0U);

    g_ubrMgr.trxCap = 2;
    g_ubrMgr.trxMgr = (UbrTrx *)calloc(2, sizeof(UbrTrx));
    g_ubrMgr.trxMgrUnitStatus = (UbrMgrUnitStatus *)calloc(2, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.trxMgr, nullptr);
    ASSERT_NE(g_ubrMgr.trxMgrUnitStatus, nullptr);
    uint8_t addr[64] = {0};
    ResetTrxToLive(&g_ubrMgr.trxMgr[0], TCP_TRX, "HLC_LIVE", addr);
    ResetTrxToLive(&g_ubrMgr.trxMgr[1], TCP_TRX, "HLC_NOT_LIVE", NULL);
    g_ubrMgr.trxMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
    g_ubrMgr.trxMgrUnitStatus[1] = UBR_MGR_UNIT_USED;

    Stub stub;
    stub.set(UbrAddHBTimer, SimpleHBTimerStub);
    stub.set(UbrAddCloseTimer, SimpleCloseTimerStub);
    EXPECT_EQ(UbrReArmInheritedHeartbeats(), 1U);
    EXPECT_EQ(UbrReArmInheritedCloseTimers(), 1U);
    stub.reset(UbrAddHBTimer);
    stub.reset(UbrAddCloseTimer);

    stub.set(UbrAddHBTimer, FailTimerStub);
    stub.set(UbrAddCloseTimer, FailTimerStub);
    EXPECT_EQ(UbrReArmInheritedHeartbeats(), 0U);
    EXPECT_EQ(UbrReArmInheritedCloseTimers(), 0U);
    stub.reset(UbrAddHBTimer);
    stub.reset(UbrAddCloseTimer);

    RestoreUbrMgr(&backup);
}

/**
 * 场景: fork 后重置 ubr manager 的进程内锁
 * 预期: 调用后互斥锁仍可正常加解锁（未死锁/未损坏）
 */
TEST_F(UbrMgrTest, TEST_UBR_MGR_RESET_LOCK_AFTER_FORK) {
    UbrMgrResetLockAfterFork();
    EXPECT_EQ(pthread_mutex_trylock(&g_ubrTrxMgrMtx), 0);
    EXPECT_EQ(pthread_mutex_unlock(&g_ubrTrxMgrMtx), 0);
    EXPECT_EQ(pthread_mutex_trylock(&g_ubrListenerMgrMtx), 0);
    EXPECT_EQ(pthread_mutex_unlock(&g_ubrListenerMgrMtx), 0);
    EXPECT_EQ(pthread_mutex_trylock(&g_linkInfoMgrMtx), 0);
    EXPECT_EQ(pthread_mutex_unlock(&g_linkInfoMgrMtx), 0);
}
