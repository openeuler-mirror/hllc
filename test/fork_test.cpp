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
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cstdlib>
#include "gtest/gtest.h"
#include "stub.h"
#include "hlc.h"
#include "hlc_config.h"
#include "common.h"
#include "shm_ubs.h"
#include "timer_mgr.h"
#include "ubr_mgr.h"
#include "ubr_trx.h"
#include "ubr_listener.h"
#include "udp_mcast.h"
#include "ubs_mem.h"
#include "ubs_mem_def.h"

extern "C" {
pid_t hlc_fork(void);
}

class ForkTest : public ::testing::Test {
public:
    static void SetUpTestCase()
    {
        (void)HlcInit();
    }

    static void TearDownTestCase()
    {
        HlcFini();
    }
};

static void *TimerCb(void *args)
{
    UNREFERENCE_PARAM(args);
    return nullptr;
}

static int ForkOk(void)
{
    return UBSM_OK;
}

static int ForkFail(void)
{
    return -1;
}

TEST_F(ForkTest, TEST_TIMER_FORK_REINIT) {
    EXPECT_EQ(TimerInit(), HLC_OK);
    TimerNotifyForkChild();
    struct itimerspec its = {};
    its.it_value.tv_sec = 1;
    its.it_interval.tv_sec = 1;
    int32_t fd = TimerStart(&its, TimerCb, nullptr, nullptr);
    EXPECT_GE(fd, 0);
    if (fd >= 0) {
        DeleteTimer((uint32_t)fd);
    }
    EXPECT_EQ(TimerReinitAfterFork(), HLC_OK);
    TimerNotifyForkChild();
    fd = TimerStart(&its, TimerCb, nullptr, nullptr);
    EXPECT_GE(fd, 0);
    if (fd >= 0) {
        DeleteTimer((uint32_t)fd);
    }
}

static void ResetTrx(UbrTrx *trx, UbrTrxType type, const char *name, uint8_t *addr)
{
    (void)memset(trx, 0, sizeof(*trx));
    trx->type = type;
    ATOMIC_STORE(trx->closeCnt, MAX_CLOSE_COUNT);
    ATOMIC_STORE(trx->closeState, UBR_CLOSE_FIRST);
    trx->localShm.addr = addr;
    trx->localShm.len = 64;
    (void)snprintf_s(trx->localShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", name);
}

TEST_F(ForkTest, TEST_SHM_FORK_LIFECYCLE) {
    Stub stub;
    stub.set(ubsmem_fork_prepare, ForkFail);
    EXPECT_EQ(UbsMemForkPrepare(), HLC_ERR);
    stub.reset(ubsmem_fork_prepare);
    stub.set(ubsmem_fork_prepare, ForkOk);
    EXPECT_EQ(UbsMemForkPrepare(), HLC_OK);
    stub.reset(ubsmem_fork_prepare);

    stub.set(ubsmem_fork_parent, ForkFail);
    EXPECT_EQ(UbsMemForkParent(), HLC_ERR);
    stub.reset(ubsmem_fork_parent);
    stub.set(ubsmem_fork_parent, ForkOk);
    EXPECT_EQ(UbsMemForkParent(), HLC_OK);
    stub.reset(ubsmem_fork_parent);

    stub.set(ubsmem_fork_child, ForkFail);
    EXPECT_EQ(UbsMemForkChild(), HLC_ERR);
    EXPECT_EQ(UbsMemForkChildKeep(), HLC_ERR);
    stub.reset(ubsmem_fork_child);
    stub.set(ubsmem_fork_child, ForkOk);
    EXPECT_EQ(UbsMemForkChild(), HLC_OK);
    stub.reset(ubsmem_fork_child);

    ShmUbsResetLockAfterFork();
    EXPECT_EQ(UbsRemapMulticastInheritedShm(), HLC_OK);
}

static int ForkMapSuccess(void *addr, size_t length, int prot, int flags,
    const char *name, off_t offset, void **localPtr)
{
    UNREFERENCE_PARAM(length);
    UNREFERENCE_PARAM(prot);
    UNREFERENCE_PARAM(flags);
    UNREFERENCE_PARAM(name);
    UNREFERENCE_PARAM(offset);
    *localPtr = (void *)((uint8_t *)addr + 0x10);
    return UBSM_OK;
}

static int ForkMapFail(void *addr, size_t length, int prot, int flags,
    const char *name, off_t offset, void **localPtr)
{
    UNREFERENCE_PARAM(addr);
    UNREFERENCE_PARAM(length);
    UNREFERENCE_PARAM(prot);
    UNREFERENCE_PARAM(flags);
    UNREFERENCE_PARAM(name);
    UNREFERENCE_PARAM(offset);
    UNREFERENCE_PARAM(localPtr);
    return -1;
}

TEST_F(ForkTest, TEST_SHM_FORK_CHILD_KEEP_REMAP) {
    static uint8_t localBuf[128] = {0};
    static uint8_t metaBuf[128] = {0};
    UbrMgr backup = g_ubrMgr;
    g_ubrMgr.trxCap = 1;
    g_ubrMgr.trxNum = 1;
    g_ubrMgr.trxMgr = (UbrTrx *)calloc(1, sizeof(UbrTrx));
    g_ubrMgr.trxMgrUnitStatus = (UbrMgrUnitStatus *)calloc(1, sizeof(UbrMgrUnitStatus));
    ASSERT_NE(g_ubrMgr.trxMgr, nullptr);
    ASSERT_NE(g_ubrMgr.trxMgrUnitStatus, nullptr);
    g_ubrMgr.trxMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
    ResetTrx(&g_ubrMgr.trxMgr[0], TCP_TRX, "HLC_FORK_UT_LOCAL", localBuf);
    (void)memset(&g_ubrMgr.trxMgr[0].localMetaShm, 0, sizeof(SHM));
    g_ubrMgr.trxMgr[0].localMetaShm.addr = metaBuf;
    g_ubrMgr.trxMgr[0].localMetaShm.len = 64;
    (void)snprintf_s(g_ubrMgr.trxMgr[0].localMetaShm.name, SHM_MAX_NAME_BUFF_LEN,
        SHM_MAX_NAME_BUFF_LEN - 1, "%s", "HLC_FORK_UT_META");

    Stub stub;
    stub.set(ubsmem_fork_child, ForkOk);
    stub.set(ubsmem_shmem_map, ForkMapSuccess);
    EXPECT_EQ(UbsMemForkChildKeep(), HLC_OK);
    EXPECT_EQ(g_ubrMgr.trxMgr[0].localShm.addr, localBuf + 0x10);
    EXPECT_EQ(g_ubrMgr.trxMgr[0].localMetaShm.addr, metaBuf + 0x10);

    ResetTrx(&g_ubrMgr.trxMgr[0], TCP_TRX, "HLC_FORK_UT_LOCAL", localBuf);
    g_ubrMgr.trxMgr[0].localMetaShm.addr = metaBuf;
    g_ubrMgr.trxMgr[0].localMetaShm.len = 64;
    (void)snprintf_s(g_ubrMgr.trxMgr[0].localMetaShm.name, SHM_MAX_NAME_BUFF_LEN,
        SHM_MAX_NAME_BUFF_LEN - 1, "%s", "HLC_FORK_UT_META");
    stub.reset(ubsmem_shmem_map);
    stub.set(ubsmem_shmem_map, ForkMapFail);
    EXPECT_EQ(UbsMemForkChildKeep(), HLC_OK);
    EXPECT_EQ(g_ubrMgr.trxMgr[0].localShm.addr, nullptr);
    stub.reset(ubsmem_shmem_map);
    stub.reset(ubsmem_fork_child);

    free(g_ubrMgr.trxMgr);
    free(g_ubrMgr.trxMgrUnitStatus);
    g_ubrMgr = backup;
}

TEST_F(ForkTest, TEST_MCAST_FORK_SHM_COLLECT_AND_REINIT) {
    EXPECT_EQ(UdpCollectMulticastInheritedShm(NULL), 0U);
    SHM *shms = reinterpret_cast<SHM *>(0x1);
    EXPECT_EQ(UdpCollectMulticastInheritedShm(&shms), 0U);
    EXPECT_EQ(shms, nullptr);
    UdpReinitMulticastInheritedShm(nullptr, 0);
    ResetMulticastMapTimerState();
    UdpMcastResetLockAfterFork();

    if (CreateMulticastStatusTable() != HLC_OK) {
        return;
    }
    uint32_t num = UdpCollectMulticastInheritedShm(&shms);
    ASSERT_NE(shms, nullptr);
    EXPECT_GE(num, 1U);

    uint8_t fake[32] = {0};
    SHM entries[5] = {};
    (void)snprintf_s(entries[0].name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
        "%s_%s_%u", SHM_NAME_PREFIX, MULTICAST_STATUS_TABLE_NAME, g_hlcConfig->nodeLocation);
    entries[0].addr = fake;
    entries[0].len = sizeof(fake);
    (void)snprintf_s(entries[1].name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
        "%s_%s_2", SHM_NAME_PREFIX, MULTICAST_STATUS_TABLE_NAME);
    entries[1].addr = fake;
    entries[1].len = sizeof(fake);
    entries[2].addr = fake;
    entries[2].len = sizeof(fake);
    (void)snprintf_s(entries[3].name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
        "%s_%s_bad", SHM_NAME_PREFIX, MULTICAST_STATUS_TABLE_NAME);
    entries[3].addr = fake;
    entries[3].len = sizeof(fake);
    (void)snprintf_s(entries[4].name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
        "%s_%s_%u", SHM_NAME_PREFIX, MULTICAST_STATUS_TABLE_NAME, MAX_NODE_NUM + 1U);
    entries[4].addr = fake;
    entries[4].len = sizeof(fake);
    UdpReinitMulticastInheritedShm(entries, 5);

    free(shms);
    DestroyMulticastStatusTable();
}

static int g_fakeForkMode = 0;

static pid_t FakeFork(void)
{
    if (g_fakeForkMode == 0) {
        return (pid_t)-1;
    }
    if (g_fakeForkMode == 1) {
        return 0;
    }
    return (pid_t)1234;
}

static void *FakeDlsym(void *handle, const char *symbol)
{
    UNREFERENCE_PARAM(handle);
    UNREFERENCE_PARAM(symbol);
    return (void *)FakeFork;
}

static void *NullDlsym(void *handle, const char *symbol)
{
    UNREFERENCE_PARAM(handle);
    UNREFERENCE_PARAM(symbol);
    return nullptr;
}

static bool UbrHasLiveTrue(void)
{
    return true;
}

static bool UbrHasLiveFalse(void)
{
    return false;
}

static bool ShmReadyTrue(void)
{
    return true;
}

static uint32_t ReArmOk(void)
{
    return 0;
}

static RETURN_CODE StartMapTimerOk(void)
{
    return HLC_OK;
}

TEST_F(ForkTest, TEST_HLC_FORK_INTERCEPT) {
    Stub stub;
    stub.set(dlsym, NullDlsym);
    errno = 0;
    EXPECT_EQ(hlc_fork(), (pid_t)-1);
    EXPECT_EQ(errno, ENOSYS);
    stub.reset(dlsym);

    stub.set(dlsym, FakeDlsym);
    stub.set(UbsShmReadyGuard, ShmReadyTrue);
    stub.set(UbrHasLiveInheritedConnection, UbrHasLiveFalse);
    g_fakeForkMode = 0;
    EXPECT_EQ(hlc_fork(), (pid_t)-1);

    g_fakeForkMode = 2;
    EXPECT_EQ(hlc_fork(), (pid_t)1234);

    stub.set(UbrHasLiveInheritedConnection, UbrHasLiveTrue);
    stub.set(UbrReArmInheritedHeartbeats, ReArmOk);
    stub.set(UbrReArmInheritedCloseTimers, ReArmOk);
    stub.set(StartMulticastMapTimer, StartMapTimerOk);
    g_fakeForkMode = 1;
    EXPECT_EQ(hlc_fork(), (pid_t)0);

    stub.set(UbrHasLiveInheritedConnection, UbrHasLiveFalse);
    EXPECT_EQ(hlc_fork(), (pid_t)0);

    stub.reset(StartMulticastMapTimer);
    stub.reset(UbrReArmInheritedCloseTimers);
    stub.reset(UbrReArmInheritedHeartbeats);
    stub.reset(UbrHasLiveInheritedConnection);
    stub.reset(UbsShmReadyGuard);
    stub.reset(dlsym);
}

TEST_F(ForkTest, TEST_ATFORK_CHILD_HANDLER) {
    typedef pid_t (*RealForkFunc)(void);
    RealForkFunc realFork = (RealForkFunc)dlsym(RTLD_NEXT, "fork");
    ASSERT_NE(realFork, nullptr);
    pid_t pid = realFork();
    ASSERT_GE(pid, 0);
    if (pid == 0) {
        exit(0);
    }
    int status = 0;
    EXPECT_EQ(waitpid(pid, &status, 0), pid);
    EXPECT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}
