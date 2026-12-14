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

#include <sys/socket.h>
#include <thread>
#include <cstdint>
#include <errno.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include "stub.h"
#include "gtest/gtest.h"
#include "hlc.h"
#include "socket_mgr.h"
#include "ubr_mgr.h"
#include "shm_mgr.h"
#include "latency_mgr.h"
#include "tcp_socket_def.h"
#include "ub_event_cb.h"

extern char g_listenName[SHM_MAX_NAME_BUFF_LEN];
extern char g_clientName[SHM_MAX_NAME_BUFF_LEN];
extern char g_serverName[SHM_MAX_NAME_BUFF_LEN];

class UbEventCbTest : public ::testing::Test{
public:
    UbEventCbTest() {}
 
    virtual ~UbEventCbTest() {}

    static void SetUpTestCase()
    {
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
        g_hlcConfig->flyingIoTimeOut = 1;
        g_hlcConfig->connectTimeout = 30;
    }

    static void TearDownTestCase()
    {
        HlcFini();
    }
};

TEST_F(UbEventCbTest, TEST_LISTEN_CB) {
    // server
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    struct sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr);
    serverAddr.sin_port = htons(50324);
    int rc = bind(listenFd, (struct sockaddr*)&serverAddr, sizeof(serverAddr));
    ASSERT_NE(rc, -1);
    rc = listen(listenFd, 10);
    ASSERT_NE(rc, -1);
    const char *listenShmName = "HLC_127.0.0.1:50324_LISTENER";
    rc = UbEventCallback(listenShmName, UBMEM_MAR_NOPORT_VLD_INT_ERR);
    ASSERT_EQ(rc, HLC_OK);
}

void HlcServerCB(int listenFd, int &cfd)
{
    struct sockaddr_in remoteAddr;
    socklen_t addrLen = (socklen_t)sizeof(struct sockaddr_in);
    cfd = accept(listenFd, (struct sockaddr*)&remoteAddr, &addrLen);
    ASSERT_NE(cfd, -1);
}

void HlcClientCB(int &cfd)
{
    cfd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(cfd, -1);

    struct sockaddr_in clientAddr;
    clientAddr.sin_family = AF_INET;
    clientAddr.sin_port = htons(50313);
    inet_pton(AF_INET, "127.0.0.1", &clientAddr.sin_addr.s_addr);
    int rc = bind(cfd, (struct sockaddr*)&clientAddr, sizeof(struct sockaddr_in));
    ASSERT_NE(rc, -1);

    struct sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(50325);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    rc = connect(cfd, (struct sockaddr*)&serverAddr, sizeof(struct sockaddr_in));
    ASSERT_NE(rc, -1);
}

TEST_F(UbEventCbTest, TEST_TRX_CB) {
    // server
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listenFd, -1);
    struct sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(50325);
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr.s_addr);
    int rc = bind(listenFd, (struct sockaddr*)&serverAddr, sizeof(serverAddr));
    ASSERT_NE(rc, -1);
    rc = listen(listenFd, 10);
    ASSERT_NE(rc, -1);

    int serverFd = -1;
    std::thread serverTh1(HlcServerCB, listenFd, std::ref(serverFd));
    int clientFd = -1;
    std::thread clientTh1(HlcClientCB, std::ref(clientFd));
    clientTh1.join();
    serverTh1.join();

    const char *clientShmName = "HLC_127.0.0.1:50313_C";
    rc = UbEventCallback(clientShmName, UBMEM_MAR_NOPORT_VLD_INT_ERR);
    ASSERT_EQ(rc, HLC_OK);
    rc = UbEventCallback(clientShmName, UBMEM_MAR_NOPORT_VLD_INT_ERR);
    ASSERT_EQ(rc, HLC_OK);

    close(serverFd);
    close(clientFd);
    close(listenFd);
}

TEST_F(UbEventCbTest, TEST_CB_FAILED) {
    ASSERT_EQ(UbEventCallback(nullptr, UBMEM_HEALTHY ), HLC_ERR);
    UbrMgr ubrMgr = g_ubrMgr;
    const char *name = "test_name";
    g_ubrMgr.trxMgr = NULL;
    ASSERT_EQ(UbEventCallback(name, UBMEM_HEALTHY ), HLC_ERR);
    g_ubrMgr.trxMgr = ubrMgr.trxMgr;
    g_ubrMgr.listenerMgr = NULL;
    ASSERT_EQ(UbEventCallback(name, UBMEM_MAR_NOPORT_VLD_INT_ERR), HLC_ERR);
    g_ubrMgr.listenerMgr = ubrMgr.listenerMgr;
    ASSERT_EQ(UbEventCallback(name, UBMEM_MAR_NOPORT_VLD_INT_ERR), HLC_ERR);
    ASSERT_EQ(UbrPassiveClearTrx(nullptr, 0, UBR_HEARTBEAT), HLC_ERR);
}