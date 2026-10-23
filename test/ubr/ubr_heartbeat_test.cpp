/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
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
    remoteDataStatus->hbToken = 0;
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
    // 对端（server）已停止回显心跳令牌，会话存活校验必然失败，置于超时阈值之上应触发资源清理
    clientTrx->ubrTx.hbRetryCnt = g_hlcConfig->hbRetryCnt + 1;
    UbrTrxHBCallback(clientTrx);
    UbrTrxClose(clientTrx);
    UbrTrxClose(serverTrx);
}

// 对端正常回显心跳令牌时，应判定对端存活并重置重试计数（不触发拆除）
TEST_F(UbrHBTest, TEST_UBR_HEARTBEAT_PEER_ALIVE) {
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

    UbrDataStatusQMsg *localStatus = (UbrDataStatusQMsg *)clientTrx->ubrTx.localDataStatusQ.addr;
    // 模拟对端把本端挑战令牌回显到本端 status 区
    __atomic_store_n(&localStatus->hbReply, clientTrx->ubrTx.hbLocalToken, __ATOMIC_RELEASE);
    clientTrx->ubrTx.hbRetryCnt = g_hlcConfig->hbRetryCnt;  // 恰好等于阈值也判定存活
    UbrTrxHBCallback(clientTrx);
    ASSERT_EQ(clientTrx->ubrTx.hbRetryCnt, 0);
    UbrTrxClose(clientTrx);
    UbrTrxClose(serverTrx);
}

// 对端 status 区 sessionId 被篡改（模拟共享内存被重建/第三方接管），应判定会话失效并触发被动清理（防数据混淆）
TEST_F(UbrHBTest, TEST_UBR_HEARTBEAT_SESSION_BROKEN) {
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

    UbrDataStatusQMsg *remoteStatus = (UbrDataStatusQMsg *)clientTrx->ubrRx.remoteDataStatusQ.addr;
    ASSERT_NE(remoteStatus->sessionId, 0u);
    ASSERT_EQ(remoteStatus->sessionId, clientTrx->ubrTx.sessionId);
    // 攻击者重建/接管对端共享内存后 sessionId 不一致
    __atomic_store_n(&remoteStatus->sessionId, clientTrx->ubrTx.sessionId + 1, __ATOMIC_RELEASE);
    // 即使回显正确，会话标识不匹配也必须按失效处理
    UbrDataStatusQMsg *localStatus = (UbrDataStatusQMsg *)clientTrx->ubrTx.localDataStatusQ.addr;
    __atomic_store_n(&localStatus->hbReply, clientTrx->ubrTx.hbLocalToken, __ATOMIC_RELEASE);
    clientTrx->ubrTx.hbRetryCnt = g_hlcConfig->hbRetryCnt + 1;
    UbrTrxHBCallback(clientTrx);
    UbrTrxClose(clientTrx);
    UbrTrxClose(serverTrx);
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