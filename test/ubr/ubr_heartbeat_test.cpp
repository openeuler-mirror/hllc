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

#include <thread>
#include "gtest/gtest.h"
#include "stub.h"
#include "ubr_mgr.h"
#include "ubr_trx.h"
#include "shm_mgr.h"
#include "common.h"
#include "hlc.h"
#include "latency_mgr.h"
#include "ubr_listener.h"
#include "hlc_config.h"
#include "timer_mgr.h"

#define SEND_BUF_LEN 101
extern char g_listenName[SHM_MAX_NAME_BUFF_LEN];
extern char g_clientName[SHM_MAX_NAME_BUFF_LEN];
extern char g_serverName[SHM_MAX_NAME_BUFF_LEN];

class UbrHBTest : public ::testing::Test{
public:
    UbrHBTest() {
    }
 
    virtual ~UbrHBTest() {
    }

    static void SetUpTestCase() {
        HlcInit();
        InitFdStats(0);
        SetShmType(SHM_TYPE_IPC);
        pid_t pid = getpid();
        snprintf_s(g_listenName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
            "%d_%s", pid, SERVER_LISTENER_NAME_SUFFIX);
        snprintf_s(g_clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
            "%d_%s", pid, CLIENT_SHM_NAME_SUFFIX);
        snprintf_s(g_serverName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1,
            "%d_%s", pid, SERVER_SHM_NAME_SUFFIX);
        g_hlcConfig->connectTimeout = 30;
    }

    static void TearDownTestCase()
    {
        HlcFini();
    }
};

void HbClient(UbrTrx *&trx) {
    RETURN_CODE rc = UbrTrxConnect(g_listenName, g_clientName, 0, &trx, UBR_TRX, 0);
    if (rc != HLC_OK) {
        printf("UbrTrxConnect failed, rc=%d\n", rc);
    }
    ASSERT_EQ(rc, HLC_OK);
    DeleteTimerSafe(trx->hbTimerFd);
}

void HbServer(UbrTrx *&trx, UbrListener *listener)
{
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &trx, UBR_TRX)) == HLC_RETRY) {};
    if (rc != HLC_OK) {
        printf("Listener accept failed.\n");
    }
    ASSERT_EQ(rc, HLC_OK);
    DeleteTimerSafe(trx->hbTimerFd);
    DeleteTimerSafe(trx->timerFd);
    UbrDataStatusQMsg* remoteDataStatus = (UbrDataStatusQMsg *)trx->ubrRx.remoteDataStatusQ.addr;
    remoteDataStatus->heartBeat = 0;
}

TEST_F(UbrHBTest, TEST_UBR_HEARTBEAT) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed.\n");
        return;
    }
    UbrTrx *serverTrx = nullptr;
    std::thread serverT(HbServer, std::ref(serverTrx), listener);
    UbrTrx *clientTrx = nullptr;
    std::thread clientT(HbClient, std::ref(clientTrx));
    serverT.join();
    clientT.join();

    int ret = UbrListenerDestroy(listener);
    ASSERT_EQ(ret, HLC_OK);
    clientTrx->ubrTx.hbRetryCnt = g_hlcConfig->hbRetryCnt + 1;
    UbrTrxHBCallback(clientTrx);
}

TEST_F(UbrHBTest, TEST_UBR_HEARTBEAT_BLIND_WRITE) {
    UbrTrx trx = {};
    UbrDataStatusQMsg localStatus = {};
    UbrDataStatusQMsg remoteStatus = {};
    uint8_t dummy = 0;

    trx.localShm.addr = &dummy;
    trx.ubrRx.localRxEventQ.addr = &dummy;
    trx.ubrTx.localTxEventQ.addr = &dummy;
    trx.ubrTx.localDataStatusQ.addr = (uint8_t *)&localStatus;
    trx.ubrRx.remoteDataStatusQ.addr = (uint8_t *)&remoteStatus;
    trx.ubrTx.trxState = UBR_STATE_CONNECTED;
    trx.ubrRx.trxState = UBR_STATE_CONNECTED;

    trx.ubrTx.hbSeq = 41;
    localStatus.heartBeat = 5;  /* 与 hbLastSeen 不同，提前返回，不触发清理 */
    trx.ubrTx.hbLastSeen = 0;

    UbrTrxHBCallback(&trx);

    /* 盲写：仅用本进程私有序号写远端，不再读远端 heartBeat */
    EXPECT_EQ(trx.ubrTx.hbSeq, 42);
    EXPECT_EQ(remoteStatus.heartBeat, 42);
}

RETURN_CODE ReturnError();
TEST_F(UbrHBTest, TEST_UBR_HEARTBEAT_PARAMS_CHECK) {
    UbrAddHBTimer(nullptr);

    UbrTrx trx;
    Stub stub;
    stub.set(TimerStart, ReturnError);
    UbrAddHBTimer(&trx);
    stub.reset(TimerStart);

    UbrTrxHBCallback(nullptr);
}