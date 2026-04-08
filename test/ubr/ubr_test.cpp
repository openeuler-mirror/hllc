/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#include <sys/file.h>
#include <fcntl.h>
#include <thread>
#include <filesystem>
#include <mutex>
#include <condition_variable>
#include <sys/epoll.h>
#include "gtest/gtest.h"
#include "stub.h"
#include "ubr_mgr.h"
#include "shm_mgr.h"
#include "common.h"
#include "hlc.h"
#include "latency_mgr.h"
#include "ubr_listener.h"
#include "hlc_config.h"
#include "timer_mgr.h"
#include "ubr_util.h"
#include "tcp_socket_def.h"
#include "tcp_mgr.h"

#define SEND_BUF_LEN 101
char g_listenName[SHM_MAX_NAME_BUFF_LEN] = {0};
char g_clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
char g_serverName[SHM_MAX_NAME_BUFF_LEN] = {0};

class UbrTest : public ::testing::Test{
public:
    UbrTest() {
    }
 
    virtual ~UbrTest() {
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

    static void TearDownTestCase(){
        HlcFini();
    }
};

RETURN_CODE UbrTrxMapLocalShmMockOk(UbrTrx *trx, SHM *localShm)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(localShm);
    return HLC_OK;
}

RETURN_CODE UbrTrxMapLocalShmMock(UbrTrx *trx, SHM *localShm)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(localShm);
    return HLC_ERR;
}

RETURN_CODE UbrTrxMapRemoteShmMock(UbrTrx *trx, SHM *remoteShm)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(remoteShm);
    return HLC_ERR;
}

RETURN_CODE ApplyAndMapLocalShmStub(UbrTrx *trx, SHM *localTrxShm, const char *localName)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(localTrxShm);
    UNREFERENCE_PARAM(localName);
    return HLC_ERR;
}

RETURN_CODE AcquireFileLockStub(const char* listenerName, int* lockFd, mode_t mode)
{
    UNREFERENCE_PARAM(listenerName);
    UNREFERENCE_PARAM(lockFd);
    UNREFERENCE_PARAM(mode);
    return HLC_ERR;
}

RETURN_CODE ShmLocalCallocMock(SHM *shm)
{
    UNREFERENCE_PARAM(shm);
    return HLC_ERR;
}

RETURN_CODE ShmRemoteMallocMock(SHM *shm)
{
    UNREFERENCE_PARAM(shm);
    return HLC_ERR;
}

RETURN_CODE GetHlcDealMsgMaxCntMock(const uint32_t capacity, uint32_t *dealMsgMaxCnt)
{
    UNREFERENCE_PARAM(capacity);
    UNREFERENCE_PARAM(dealMsgMaxCnt);
    return HLC_ERR;
}

RETURN_CODE AcquireUbrTrxFromMgrStub(UbrTrx **trx)
{
    UNREFERENCE_PARAM(trx);
    return HLC_ERR;
}

int SnprintfMocks(char *strDest, size_t destMax, size_t count, const char *format, ...)
{
    UNREFERENCE_PARAM(strDest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(count);
    UNREFERENCE_PARAM(format);
    errno = ENOENT;
    return -1;
}

int StatMockErr(const char *__restrict __file, struct stat *__restrict __buf)
{
    UNREFERENCE_PARAM(__file);
    UNREFERENCE_PARAM(__buf);
    errno = ENOENT;
    return -1;
}

int MkdirMockErr(const char *__path, __mode_t __mode)
{
    UNREFERENCE_PARAM(__path);
    UNREFERENCE_PARAM(__mode);
    errno = ENOENT;
    return -1;
}

int OpenMock(const char *pathname, int flags)
{
    UNREFERENCE_PARAM(pathname);
    UNREFERENCE_PARAM(flags);
    errno = EACCES;
    return -1;
}

int UnlinkMockOk(const char *__name)
{
    UNREFERENCE_PARAM(__name);
    return 0;
}

int FlockMockBlock(int __fd, int __operation)
{
    UNREFERENCE_PARAM(__fd);
    UNREFERENCE_PARAM(__operation);
    errno = EWOULDBLOCK;
    return -1;
}

int FlockMockErr(int __fd, int __operation)
{
    UNREFERENCE_PARAM(__fd);
    UNREFERENCE_PARAM(__operation);
    errno = EACCES;
    return -1;
}

RETURN_CODE UbrTrxConnectReqMockErr(SHM *listenerQShm, SHM *localTrxShm, UbrTrx *trx, const char *localName)
{
    UNREFERENCE_PARAM(localTrxShm);
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(listenerQShm);
    UNREFERENCE_PARAM(localName);
    return HLC_ERR;
}

errno_t memsetMockErr(void *dest, size_t destMax, int c, size_t count)
{
    UNREFERENCE_PARAM(dest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(c);
    UNREFERENCE_PARAM(count);
    errno = ENOENT;
    return -1;
}
RETURN_CODE UbrMapRemoteShmAddTimerMockErr(SHM *localTrxShm, UbrTrx *trx, const char *localName)
{
    UNREFERENCE_PARAM(localTrxShm);
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(localName);
    return HLC_ERR;
}

RETURN_CODE HasTimedOutMock(const uint64_t startTime, const uint32_t timeout)
{
    UNREFERENCE_PARAM(startTime);
    UNREFERENCE_PARAM(timeout);
    return HLC_ERR_TIMEOUT;
}

void Client(UbrTrx *trx, const char *buf) {
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", g_clientName);
    RETURN_CODE rc = UbrTrxConnect(g_listenName, clientName, 0, &trx, UBR_TRX);
    if (rc != HLC_OK) {
        printf("UbrTrxConnect failed, rc=%d\n", rc);
    }
    ASSERT_EQ(rc, HLC_OK);
    int sendLen = UbrTrxSend(trx, buf, strlen(buf) + 1);
    EXPECT_EQ(sendLen, strlen(buf) + 1);
    char recvBuf[1024];
    int recvLen = 0;
    while (1) {
        recvLen = UbrTrxRecv(trx, recvBuf, 1024);
        if (recvLen != HLC_RETRY){
            break;
        }
    }
    ASSERT_NE(recvLen, HLC_ERR);
    EXPECT_EQ(recvLen, strlen(buf) + 1);
    printf("Client recv: %s\n", recvBuf);
    printf("Client End.\n");
}

void Server(UbrTrx *trx, UbrListener *listener)
{
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &trx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }

    ASSERT_EQ(rc, HLC_OK);
    char recvBuf[1024];
    int recvLen = 0;
    while (1) {
        recvLen = UbrTrxRecv(trx, recvBuf, 1024);
        if (recvLen != HLC_RETRY){
            break;
        }
    }
    ASSERT_NE(recvLen, HLC_ERR);
    printf("Server recv: %s\n", recvBuf);
    int sendLen = UbrTrxSend(trx, recvBuf, strlen(recvBuf) + 1);
    EXPECT_EQ(sendLen, recvLen);
    int ret = UbrListenerDestroy(listener);
    printf("UbrListenerDestroy: %d\n", ret);
    UbrTrxClose(trx);
    sleep(1);
    printf("Server End.\n");
}

TEST_F(UbrTest, TEST_UBR_CONNECT_SHORT_MSG) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    UbrTrx *serverTrx = nullptr;
    std::thread serverT(Server, serverTrx, listener);
    UbrTrx *clientTrx = nullptr;
    std::thread clientT(Client, clientTrx, "TEST_UBR_CONNECT test");

    clientT.join();
    serverT.join();
}

TEST_F(UbrTest, TEST_UBR_CONNECT_LONG_MSG) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }

    UbrTrx *clientTrx = nullptr;
    char buf[101] = {0};
    for (uint32_t i = 0; i < sizeof(buf) - 1; ++i) {
        buf[i] = '0' + i % 10;
    }
    std::thread clientT(Client, clientTrx, buf);
    UbrTrx *serverTrx = nullptr;
    char recvBuf[1024];
    std::thread serverT(Server, serverTrx, listener);
    clientT.join();
    serverT.join();
}

void ServerShortBuf(UbrTrx *trx, UbrListener *listener) {
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &trx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }
    char recvBuf[65] = {0};
    int recvLen = 0;
    char totalRecvBuf[1024];
    uint32_t totalRecvLen = 0;
    while (1) {
        if (totalRecvLen == 101) {
            break;
        }
        memset(recvBuf, 0, 65);
        recvLen = UbrTrxRecv(trx, recvBuf, 64);
        if (recvLen >= 0) {
            printf("recvLen: %d\n", recvLen);
            printf("recvBuf: %s\n", recvBuf);
            memcpy(totalRecvBuf + totalRecvLen, recvBuf, recvLen);
            totalRecvLen += recvLen;
            printf("totalRecvLen: %d\n", totalRecvLen);
        }
        sleep(1);
    }
    printf("Server recv: %s\n", totalRecvBuf);
    int sendLen = UbrTrxSend(trx, totalRecvBuf, strlen(totalRecvBuf) + 1);
    EXPECT_EQ(sendLen, totalRecvLen);
    UbrListenerDestroy(listener);
    UbrTrxClose(trx);
    sleep(1);
    printf("Server End.\n");
}

TEST_F(UbrTest, TEST_UBR_CONNECT_SHORT_BUF) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }

    UbrTrx *clientTrx = nullptr;
    char buf[101] = {0};
    for (uint32_t i = 0; i < sizeof(buf) - 1; ++i) {
        buf[i] = '0' + i % 10;
    }
    std::thread clientT(Client, clientTrx, buf);
    UbrTrx *serverTrx = nullptr;
    std::thread serverT(ServerShortBuf, serverTrx, listener);
    clientT.join();
    serverT.join();
}

void ClientIO(UbrTrx *trx, const char *buf, int ioNum) {
    RETURN_CODE rc = UbrTrxConnect(g_listenName, g_clientName, 0, &trx, UBR_TRX);
    if (rc != HLC_OK) {
        printf("UbrTrxConnect failed, rc=%d\n", rc);
    }
    for (uint i = 0; i < ioNum; ++i) {
        int sendLen = UbrTrxSend(trx, buf, strlen(buf) + 1);
        EXPECT_EQ(sendLen, strlen(buf) + 1);
        char recvBuf[1024] = {0};
        int recvLen = 0;
        while (1) {
            recvLen = UbrTrxRecv(trx, recvBuf, 1024);
            if (recvLen != HLC_RETRY){
                break;
            }
        }
        ASSERT_NE(recvLen, HLC_ERR);
        EXPECT_EQ(recvLen, strlen(buf) + 1);
        for (uint8_t j = 0; j < SEND_BUF_LEN; ++j) {
            EXPECT_EQ(*(uint8_t*)(buf + j), *(uint8_t*)(recvBuf + j));
        }
    }
    printf("Client End.\n");
}

void ServerIO(UbrTrx *trx, UbrListener *listener, int ioNum)
{
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &trx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }

    for (uint32_t i = 0; i<ioNum; ++i) {
        char recvBuf[1024] = {0};
        int recvLen = 0;
        while (1) {
            recvLen = UbrTrxRecv(trx, recvBuf, 1024);
            if (recvLen != HLC_RETRY){
                break;
            }
        }
        ASSERT_NE(recvLen, HLC_ERR);
        int sendLen = UbrTrxSend(trx, recvBuf, strlen(recvBuf) + 1);
        EXPECT_EQ(sendLen, recvLen);
    }
    UbrListenerDestroy(listener);
    UbrTrxClose(trx);
    sleep(1);
    printf("Server End.\n");
}

// TEST_F(UbrTest, TEST_UBR_CONNECT_IOPS) {
//     UbrListener *listener = UbrListenerCreate(g_listenName, 0);
//     if (listener == NULL) {
//         printf("UbrListenerCreate failed\n");
//         return;
//     }

//     UbrTrx *clientTrx = nullptr;
//     char buf[SEND_BUF_LEN] = {0};
//     for (uint8_t i = 1; i < SEND_BUF_LEN; ++i) {
//         buf[i-1] = i;
//     }
//     std::thread clientT(ClientIO, clientTrx, buf, 200000);
//     UbrTrx *serverTrx = nullptr;
//     std::thread serverT(ServerIO, serverTrx, listener, 200000);
//     clientT.join();
//     serverT.join();
// }

RETURN_CODE AcquireUbrListenerFromMgrStub(UbrListener **listener)
{
    return HLC_ERR;
}

errno_t snprintf_s_stub()
{
    return -1;
}

RETURN_CODE ShmLocalCallocStub(SHM *shm)
{
    return HLC_ERR;
}

TEST_F(UbrTest, TEST_UBR_LISTENER_CREATE_FAIL) {
    Stub stub;
    stub.set(AcquireUbrListenerFromMgr, AcquireUbrListenerFromMgrStub);
    EXPECT_TRUE(UbrListenerCreate(NULL, 0) == NULL);
    stub.reset(AcquireUbrListenerFromMgr);

    stub.set(snprintf_s, snprintf_s_stub);
    EXPECT_TRUE(UbrListenerCreate(NULL, 0) == NULL);
    stub.reset(snprintf_s);

    stub.set(ShmLocalCalloc, ShmLocalCallocStub);
    EXPECT_TRUE(UbrListenerCreate("NULL", 0) == NULL);
    stub.reset(ShmLocalCalloc);
}

TEST_F(UbrTest, TEST_UBR_LISTENER_DESTROY_FAIL) {
    EXPECT_EQ(UbrListenerDestroy(NULL), HLC_ERR);
}

RETURN_CODE UbrTrxMapShmStub(UbrTrx *trx, SHM *localShm, SHM *remoteShm)
{
    return HLC_ERR;
}

RETURN_CODE ShmRemoteMallocStub(SHM *shm)
{
    return HLC_ERR;
}

uint32_t TimerStartStub(const struct itimerspec *time, void *(*cb)(void *), void *args)
{
    return HLC_ERR;
}

TEST_F(UbrTest, TEST_UBR_LISTENER_ACCEPT_FAIL) {
    EXPECT_EQ(UbrListenerAccept(NULL, 0, NULL, UBR_TRX), HLC_ERR);

    Stub stub;
    UbrListener lst = {0};
    UbrListenerData ld[ALL_NODE_NUM] = {0};
    lst.listenerShm.addr = (uint8_t *)ld;
    UbrTrx *ubrTrx;
    EXPECT_EQ(UbrListenerAccept(&lst, 0, &ubrTrx, UBR_TRX), HLC_RETRY);
    ld[0].flag = UBR_MSG_CHUNK_EXIST;
    EXPECT_EQ(UbrListenerAccept(&lst, 0, &ubrTrx, UBR_TRX), HLC_RETRY);
    ld[0].len = 1;
    stub.set(ShmRemoteMalloc, ShmRemoteMallocStub);
    EXPECT_EQ(UbrListenerAccept(&lst, 0, &ubrTrx, UBR_TRX), HLC_ERR);
    stub.reset(ShmRemoteMalloc);
}

TEST_F(UbrTest, TEST_UBR_RECV_FAIL) {
    EXPECT_EQ(UbrTrxRecv(NULL, NULL, 0), HLC_ERR);
    UbrTrx ubrTrx = {0};
    EXPECT_EQ(UbrTrxRecv(&ubrTrx, NULL, 0), HLC_ERR);
    char buf[10] = {0};
    EXPECT_EQ(UbrTrxRecv(&ubrTrx, buf, 0), HLC_ERR);
}

TEST_F(UbrTest, TEST_UBR_CLOSE_FAIL) {
    EXPECT_EQ(UbrTrxClose(NULL), HLC_ERR);
}

void CreateLinkClient(UbrTrx *&trx, const char *buf, const char* clientName) {
    RETURN_CODE rc = UbrTrxConnect(g_listenName, clientName, 0, &trx, UBR_TRX);
    if (rc != HLC_OK) {
        printf("UbrTrxConnect failed, rc=%d\n", rc);
    }
    printf("Client End.\n");
}

void SendLinkMsg(UbrTrx *trx, const char *buf)
{
    int sendLen = UbrTrxSend(trx, buf, strlen(buf) + 1);
    EXPECT_EQ(sendLen, strlen(buf) + 1);
    char recvBuf[1024];
    int recvLen = 0;
    while (1) {
        recvLen = UbrTrxRecv(trx, recvBuf, 1024);
        if (recvLen != HLC_RETRY){
            break;
        }
    }
    ASSERT_NE(recvLen, HLC_ERR);
    EXPECT_EQ(recvLen, strlen(buf) + 1);
    printf("Client recv: %s\n", recvBuf);
    printf("Send end\n");
}

void RecvLinkMsg(UbrTrx *trx)
{
    char recvBuf[1024];
    int recvLen = 0;
    while (1) {
        recvLen = UbrTrxRecv(trx, recvBuf, 1024);
        if (recvLen != HLC_RETRY){
            break;
        }
    }
    ASSERT_NE(recvLen, HLC_ERR);
    printf("Server recv: %s\n", recvBuf);
    int sendLen = UbrTrxSend(trx, recvBuf, strlen(recvBuf) + 1);
    EXPECT_EQ(sendLen, recvLen);
    printf("Recv End.\n");
}

TEST_F(UbrTest, TEST_UBR_MULTILINK_SHORT_MSG) {
    HLC_LOG_ERROR("TEST_UBR_MULTILINK_SHORT_MSG start.\n");
    UbrTrx *clientTrx = nullptr;
    UbrTrx *clientTrx1 = nullptr;
    UbrTrx *serverTrx = nullptr;
    UbrTrx *serverTrx1 = nullptr;
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    char clientName1[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:22");
    snprintf_s(clientName1, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:23");
    std::thread clientT(CreateLinkClient, std::ref(clientTrx), "TEST_UBR_CONNECT test", clientName);
    std::thread clientT1(CreateLinkClient, std::ref(clientTrx1), "TEST_UBR_CONNECT test1", clientName1);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx1, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }
    std::thread sendT(SendLinkMsg, clientTrx, "TEST_UBR_CONNECT test");
    std::thread recvT(RecvLinkMsg, serverTrx);
    std::thread sendT1(SendLinkMsg, clientTrx1, "TEST_UBR_CONNECT test1");
    std::thread recvT1(RecvLinkMsg, serverTrx1);
    clientT.join();
    clientT1.join();
    sendT1.join();
    sendT.join();
    recvT.join();
    recvT1.join();
    UbrTrxClose(serverTrx);
    UbrTrxClose(serverTrx1);
    UbrListenerDestroy(listener);
}

void DataCheckFailedClient(UbrTrx *&trx) {
    RETURN_CODE rc = UbrTrxConnect(g_listenName, g_clientName, 0, &trx, UBR_TRX);
    ASSERT_EQ(rc, HLC_OK);
}

TEST_F(UbrTest, TEST_UBR_DATA_CHECK_FAILED) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    ASSERT_NE(listener, nullptr);

    char sendBuf[SEND_BUF_LEN] = {0};
    for (uint32_t i = 0; i < SEND_BUF_LEN; ++i) {
        sendBuf[i] = i;
    }
    UbrTrx *clientTrx = nullptr;
    std::thread clientTh(DataCheckFailedClient, std::ref(clientTrx));

    UbrTrx *serverTrx = nullptr;
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    ASSERT_EQ(rc, HLC_OK);

    // 发送数据
    int sendLen = UbrTrxSend(clientTrx, sendBuf, SEND_BUF_LEN);
    ASSERT_EQ(sendLen, SEND_BUF_LEN);
    // 篡改数据
    uint8_t errNum = 250;
    UbrMsgFormat *dataMsg = (UbrMsgFormat *)clientTrx->ubrTx.remoteDataQ.addr;
    for (uint i = 0; i < UBR_MSG_PAYLOAD_LEN; ++i) {
        if (i % 10 == 0) {
            dataMsg[0].payload.inner[i] = errNum;
        }
    }
    // 接收数据
    char recvBuf[1024] = {0};
    int recvLen = HLC_RETRY;
    while ((recvLen = UbrTrxRecv(serverTrx, recvBuf, 1024)) == HLC_RETRY) {};
    EXPECT_EQ(recvLen, SEND_BUF_LEN);
    // 数据校验
    for (uint32_t i = 0; i < SEND_BUF_LEN; ++i) {
        if (recvBuf[i] != sendBuf[i]) {
            printf("Data check failed: idx=%d, recvValue=%d, realValue=%d\n", i, recvBuf[i], sendBuf[i]);
        }
    }
    UbrTrxClose(clientTrx);
    UbrListenerDestroy(listener);
    clientTh.join();
}

void CloseMsg(UbrTrx *trx, RETURN_CODE &rc)
{
    rc = UbrTrxClose(trx);
}

void SendMsg(UbrTrx *trx, const char *buf, const int sendCount)
{
    int totalSendLen = sendCount;
    std::vector<std::thread> threads;
    while (totalSendLen > 0) {
        int sendLen = UbrTrxSend(trx, buf, strlen(buf) + 1);
        if (sendLen == HLC_ERR) {
            printf("UbrTrxSend failed\n");
            break;
        }
        EXPECT_EQ(sendLen, strlen(buf) + 1);
        --totalSendLen;
        if (totalSendLen == (sendCount / 2)) {
            RETURN_CODE rc;
            std::thread CloseT(CloseMsg, trx, std::ref(rc));
            threads.push_back(std::move(CloseT));
        }
    }
    for (auto &t : threads) {
        if (t.joinable()) {
            t.join();
        }
    }
    printf("sendCount=%d", totalSendLen);
    printf("Send end\n");
}

void RecvMsg(UbrTrx *trx, const int recvCount)
{
    int totalRecvLen = recvCount;
    char recvBuf[1024];
    int recvLen = 0;
    while (totalRecvLen > 0) {
        while (1) {
            recvLen = UbrTrxRecv(trx, recvBuf, 1024);
            if (recvLen != HLC_RETRY){
                break;
            }
        }
        if (recvLen == HLC_ERR) {
            printf("UbrTrxRecv failed\n");
            break;
        }
        --totalRecvLen;
    }

    printf("Recv End.\n");
}

TEST_F(UbrTest, TEST_UBR_CLOSE) {
    HLC_LOG_ERROR("TEST_UBR_CLOSE start.\n");
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:24");
    std::thread clientT(CreateLinkClient, std::ref(clientTrx), "TEST_UBR_CONNECT test", clientName);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }

    std::thread sendT(SendMsg, clientTrx, "TEST_UBR_CONNECT test", 10000);
    std::thread recvT(RecvMsg, serverTrx, 10000);

    clientT.join();
    sendT.join();
    recvT.join();
    sleep(2);
    UbrListenerDestroy(listener);
}

TEST_F(UbrTest, TEST_UBR_MUL_CLOSE) {
    HLC_LOG_ERROR("TEST_UBR_MULTILINK_SHORT_MSG start.\n");
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:25");
    std::thread clientT(CreateLinkClient, std::ref(clientTrx), "TEST_UBR_CONNECT test", clientName);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }

    std::thread sendT(SendLinkMsg, clientTrx, "TEST_UBR_CONNECT test");
    std::thread recvT(RecvLinkMsg, serverTrx);
    clientT.join();
    sendT.join();
    recvT.join();
    UbrTrxClose(clientTrx);
    UbrTrxClose(clientTrx);
    UbrListenerDestroy(listener);
}

void CreateLink(UbrTrx **clientTrx, UbrTrx **serverTrx, UbrListener **listener)
{
    HLC_LOG_ERROR("Create link start.");
    *listener = UbrListenerCreate(g_listenName, 0);
    if (*listener == NULL) {
 
        printf("UbrListenerCreate failed\n");
        return;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:25");
    std::thread clientT(CreateLinkClient, std::ref(*clientTrx), "TEST_UBR_CONNECT test", clientName);
 
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(*listener, 0, serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }

    std::thread sendT(SendLinkMsg, *clientTrx, "TEST_UBR_CONNECT test");
    std::thread recvT(RecvLinkMsg, *serverTrx);
    clientT.join();
    sendT.join();
    recvT.join();
}
 
TEST_F(UbrTest, TEST_UBR_MUL_CLOSE_CLIENT) {
    UbrListener *listener = nullptr;
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
 
    CreateLink(&clientTrx, &serverTrx, &listener);
    
    RETURN_CODE rc = UbrTrxClose(clientTrx);
    ASSERT_EQ(rc, HLC_OK);
    rc = UbrTrxClose(clientTrx);
    ASSERT_EQ(rc, HLC_ERR);
    UbrListenerDestroy(listener);
}
 
TEST_F(UbrTest, TEST_UBR_SYN_CLOSE_CLIENT) {
    UbrListener *listener = nullptr;
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    uint32_t timerNum = GetActiveTimerNum();
    CreateLink(&clientTrx, &serverTrx, &listener);
    ASSERT_EQ(GetActiveTimerNum(), timerNum + 4);
 
    RETURN_CODE rc, rc1;
    std::thread closeT(CloseMsg, clientTrx, std::ref(rc));
    std::thread close1T(CloseMsg, clientTrx, std::ref(rc1));
    closeT.join();
    close1T.join();
    usleep(100);
    if (rc == HLC_OK || rc1 == HLC_OK) {
        printf("Disconnect success.\n");
    }
    sleep(1);
    ASSERT_EQ(GetActiveTimerNum(), timerNum);
    UbrListenerDestroy(listener);
}
 
TEST_F(UbrTest, TEST_UBR_SYN_CLOSE_CLIENT_SERVER) {
    UbrListener *listener = nullptr;
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    uint32_t timerNum = GetActiveTimerNum();
 
    CreateLink(&clientTrx, &serverTrx, &listener);
    HLC_LOG_ERROR("TEST_UBR_SYN_CLOSE_CLIENT start.");
    RETURN_CODE closeRc, close1Rc;
    std::thread closeT(CloseMsg, clientTrx, std::ref(closeRc));
    std::thread close1T(CloseMsg, serverTrx, std::ref(close1Rc));
    if (closeRc == HLC_OK || close1Rc == HLC_OK) {
        printf("Disconnect success.\n");
    }
    closeT.join();
    close1T.join();
    sleep(1);
    ASSERT_EQ(GetActiveTimerNum(), timerNum);
 
    UbrListenerDestroy(listener);
    HLC_LOG_ERROR("TEST_UBR_SYN_CLOSE_CLIENT end.");
    sleep(1);
}

void WriteLinkMsg(TcpComSocket *sock, const char *buf) {
    // 使用 Writev 发送数据
    printf("Write start\n");
    struct iovec iov;
    iov.iov_base = (void *)buf;
    iov.iov_len = strlen(buf) + 1;
    int sendLen = TcpWritev(sock, &iov, 1);
    printf("write success\n");
    assert(sendLen == (int)strlen(buf) + 1);

    char recvBuf[1024];
    int recvLen = 0;
    while (1) {
        struct iovec recvIov;
        recvIov.iov_base = recvBuf;
        recvIov.iov_len = sizeof(recvBuf);
        recvLen = TcpReadv(sock, &recvIov, 1);
        if (recvLen != HLC_RETRY) {
            break;
        }
        printf("read retry\n");
    }
    assert(recvLen != HLC_ERR);
    printf("recvLen: %d\n", recvLen);
    assert(recvLen == (int)strlen(buf) + 1);
    printf("Client read: %s\n", recvBuf);
    printf("Write end\n");
}

void ReadLinkMsg(TcpComSocket *sock) {
    printf("Read start\n");
    char recvBuf[1024];
    int recvLen = 0;
    while (1) {
        struct iovec recvIov;
        recvIov.iov_base = recvBuf;
        recvIov.iov_len = sizeof(recvBuf);
        recvLen = TcpReadv(sock, &recvIov, 1);
        if (recvLen != HLC_RETRY) {
            break;
        }
        printf("read retry\n");
    }
    assert(recvLen != HLC_ERR);
    printf("recvLen = %d\n", recvLen);
    printf("Server read: %s\n", recvBuf);

    // 使用 Writev 发送数据
    struct iovec sendIov;
    sendIov.iov_base = (void *)recvBuf;
    sendIov.iov_len = strlen(recvBuf) + 1;
    int sendLen = TcpWritev(sock, &sendIov, 1);
    printf("sendLen = %d\n", sendLen);
    //assert(sendLen == recvLen);
    printf("Read End.\n");
}

TEST_F(UbrTest, TEST_UBR_RWV) {
    HLC_LOG_ERROR("TEST_UBR_RWV start.\n");
    TcpComSocket clientSock;
    clientSock.sock.sock.sflag = 0;
    TcpComSocket serverSock;
    serverSock.sock.sock.sflag = 0;
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:25");
    std::thread clientT(CreateLinkClient, std::ref(clientTrx), "TEST_UBR_CONNECT test", clientName);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }
    clientSock.trx = clientTrx;
    clientSock.sock.sock.status = SOCKET_STATUS_CONNECTED;
    serverSock.trx = serverTrx;
    serverSock.sock.sock.status = SOCKET_STATUS_CONNECTED;

    std::thread sendT(WriteLinkMsg, &clientSock, "TEST_UBR_CONNECT test");
    std::thread recvT(ReadLinkMsg, &serverSock);
    clientT.join();
    sendT.join();
    recvT.join();
    UbrTrxClose(clientTrx);
    UbrListenerDestroy(listener);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_TIMEOUT) {
    g_hlcConfig->connectTimeout = 1;
    g_hlcConfig->disconnectTimeout = 1;
    UbrSetTimeout(UBR_TASK_CONNECT_MAP_AFTER, 2);
    uint32_t timerNum = GetActiveTimerNum();
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:22");
    std::thread clientT(CreateLinkClient, std::ref(clientTrx), "TEST_UBR_CONNECT test", clientName);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }
    clientT.join();
    UbrListenerDestroy(listener);
    ASSERT_EQ(GetActiveTimerNum(), timerNum);
    UbrSetTimeout(UBR_TASK_CONNECT_MAP_AFTER, 0);
}

TEST_F(UbrTest, TEST_UBR_ACCEPT_TIMEOUT) {
    g_hlcConfig->connectTimeout = 2;
    g_hlcConfig->disconnectTimeout = 2;
    UbrSetTimeout(UBR_TASK_ACCEPT_MAP_AFTER, 3);

    uint32_t timerNum = GetActiveTimerNum();
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:22");
    std::thread clientT(CreateLinkClient, std::ref(clientTrx), "TEST_UBR_CONNECT test", clientName);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }
    clientT.join();
    UbrListenerDestroy(listener);
    ASSERT_EQ(GetActiveTimerNum(), timerNum);
    UbrSetTimeout(UBR_TASK_ACCEPT_MAP_AFTER, 0);
}

TEST_F(UbrTest, TEST_UBR_CLOSE_TIMEOUT) {
    g_hlcConfig->connectTimeout = 2;
    g_hlcConfig->disconnectTimeout = 2;
    UbrSetTimeout(UBR_TASK_CLOSE, 3);

    uint32_t timerNum = GetActiveTimerNum();
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:22");
    std::thread clientT(CreateLinkClient, std::ref(clientTrx), "TEST_UBR_CONNECT test", clientName);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }
    clientT.join();
    UbrListenerDestroy(listener);
    ASSERT_EQ(UbrTrxClose(clientTrx), HLC_ERR_TIMEOUT);
    ASSERT_EQ(GetActiveTimerNum(), timerNum);
    UbrSetTimeout(UBR_TASK_ACCEPT_MAP_AFTER, 0);
}

TEST_F(UbrTest, TEST_UBR_MAP_SHM_FAIL) {
    UbrTrx trx = {0};
    ASSERT_EQ(UbrTrxMapShm(nullptr, nullptr, nullptr), HLC_ERR);
    ASSERT_EQ(UbrTrxMapShm(&trx, nullptr, nullptr), HLC_ERR);
    Stub stub;
    stub.set(UbrTrxMapLocalShm, UbrTrxMapLocalShmMockOk);
    ASSERT_EQ(UbrTrxMapShm(nullptr, nullptr, nullptr), HLC_ERR);
    ASSERT_EQ(UbrTrxMapShm(&trx, nullptr, nullptr), HLC_ERR);
    stub.reset(UbrTrxMapLocalShm);
}

TEST_F(UbrTest, TEST_UBR_LOCAL_SHM_FAIL) {
    UbrTrx trx = {0};
    SHM localTrxShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, 0};
    char localName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(localName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:23");
    ASSERT_EQ(ApplyAndMapLocalShm(nullptr, nullptr, nullptr), HLC_ERR);
    Stub stub;
    stub.set(snprintf_s, SnprintfMocks);
    ASSERT_EQ(ApplyAndMapLocalShm(&trx, &localTrxShm, localName), HLC_ERR);
    stub.reset(snprintf_s);

    stub.set(ShmLocalCalloc, ShmLocalCallocMock);
    ASSERT_EQ(ApplyAndMapLocalShm(&trx, &localTrxShm, localName), HLC_ERR);
    stub.reset(ShmLocalCalloc);

    stub.set(UbrTrxMapLocalShm, UbrTrxMapLocalShmMock);
    ASSERT_EQ(ApplyAndMapLocalShm(&trx, &localTrxShm, localName), HLC_ERR);
    stub.reset(UbrTrxMapLocalShm);

    stub.set(GetHlcDealMsgMaxCnt, GetHlcDealMsgMaxCntMock);
    ASSERT_EQ(ApplyAndMapLocalShm(&trx, &localTrxShm, localName), HLC_ERR);
    stub.reset(GetHlcDealMsgMaxCnt);
}

TEST_F(UbrTest, TEST_UBR_REMOTE_SHM_FAIL) {
    SHM remoteShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, 0};
    pid_t pid = getpid();
    snprintf_s(remoteShm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.2:23");
    ShmLocalCalloc(&remoteShm);

    ASSERT_EQ(ApplyAndMapRemoteShm(nullptr, nullptr), SHM_ERR_INPUT_INVALID);
    ASSERT_EQ(ApplyAndMapRemoteShm(nullptr, &remoteShm), HLC_ERR);
    ShmLocalFree(&remoteShm);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_ACQUIRE_LOCK_FAIL) {
    char listenerName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(listenerName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:23_L");
    int lockfd = -1;
    Stub stub;
    stub.set(mkdir, MkdirMockErr);
    stub.set(stat, StatMockErr);
    ASSERT_EQ(AcquireFileLock(nullptr, &lockfd, LOCK_FILE_MODE), HLC_ERR);
    stub.reset(stat);
    stub.reset(mkdir);

    stub.set(snprintf_s, SnprintfMocks);
    ASSERT_EQ(AcquireFileLock(nullptr, &lockfd, LOCK_FILE_MODE), HLC_ERR);
    stub.reset(snprintf_s);

    stub.set(open, OpenMock);
    ASSERT_EQ(AcquireFileLock(listenerName, &lockfd, LOCK_FILE_MODE), HLC_ERR);
    stub.set(unlink, UnlinkMockOk);
    ASSERT_EQ(AcquireFileLock(listenerName, &lockfd, LOCK_FILE_MODE), HLC_ERR);
    stub.reset(unlink);
    stub.reset(open);

    stub.set(flock, FlockMockErr);
    ASSERT_EQ(AcquireFileLock(listenerName, &lockfd, LOCK_FILE_MODE), HLC_ERR);
    stub.reset(flock);

    stub.set(flock, FlockMockBlock);
    stub.set(HasTimedOut, HasTimedOutMock);
    ASSERT_EQ(AcquireFileLock(listenerName, &lockfd, LOCK_FILE_MODE), HLC_ERR_TIMEOUT);
    stub.reset(HasTimedOut);
    stub.reset(flock);
}

TEST_F(UbrTest, TEST_RELEASE_FILE_LOCK_FAIL) {
    Stub stub;
    stub.set(flock, FlockMockErr);
    stub.set(close, FlockMockErr);  // 此处是借用FlockMockErr的返回值
    ReleaseFileLock(-1);
    ReleaseFileLock(1);
    stub.reset(flock);
    stub.reset(close);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_REQ_FAIL) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    SHM localTrxShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, 0};
    char localName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(localName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:23");
    UbrTrx *trx;
    AcquireUbrTrxFromMgr(&trx);
    ApplyAndMapLocalShm(trx, &localTrxShm, localName);
    Stub stub;
    stub.set(HasTimedOut, HasTimedOutMock);
    stub.set(memset_s, memsetMockErr);
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR_TIMEOUT);
    stub.reset(memset_s);
    stub.reset(HasTimedOut);
    stub.set(memset_s, memsetMockErr);
    ((UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr)->flag = UBR_STATE_CONNECTED;
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR);
    stub.reset(memset_s);
 
    stub.set(UbrMapRemoteShmAddTimer, UbrMapRemoteShmAddTimerMockErr);
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR);
    stub.reset(UbrMapRemoteShmAddTimer);
 
    UbrListenerDestroy(listener);
    ShmLocalFree(&localTrxShm);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_FAIL) {
    EXPECT_EQ(UbrTrxConnect(NULL, NULL, 0, NULL, UBR_TRX), HLC_ERR);
    EXPECT_EQ(UbrTrxConnect("test", NULL, 0, NULL, UBR_TRX), HLC_ERR);

    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    UbrTrx *clientTrx = nullptr;
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", g_clientName);
    Stub stub;
    stub.set(snprintf_s, SnprintfMocks);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX), HLC_ERR);
    stub.reset(snprintf_s);

    stub.set(ShmRemoteMalloc, ShmRemoteMallocStub);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX), HLC_ERR);
    stub.reset(ShmRemoteMalloc);

    stub.set(AcquireUbrTrxFromMgr, AcquireUbrTrxFromMgrStub);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX), HLC_ERR);
    stub.reset(AcquireUbrTrxFromMgr);

    stub.set(ApplyAndMapLocalShm, ApplyAndMapLocalShmStub);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX), HLC_ERR);
    stub.reset(ApplyAndMapLocalShm);

    stub.set(AcquireFileLock, AcquireFileLockStub);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX), HLC_ERR);
    stub.reset(AcquireFileLock);

    UbrListenerDestroy(listener);
}

void DestroyListerner(UbrListener *listener) {
    UbrListenerDestroy(listener);
}

TEST_F(UbrTest, TEST_UBR_SYN_DESTROY_LISTENER_AND_ACCEPT) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    std::thread destoryListerner(DestroyListerner, listener);
    UbrTrx *serverTrx = nullptr;
    RETURN_CODE rc= UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX);
    if (rc == HLC_OK) {
        printf("UbrListenerAccept success\n");
    }
    ASSERT_NE(rc, HLC_OK);
    destoryListerner.join();
}

static void PrepareUbrRxWithBuffer(UbrTrx *trx, uint8_t *buffer, size_t bufferlen)
{
    size_t offset = 64;
    uint32_t capacity = (bufferlen - offset + sizeof(UbrMsgFormat) - 1) / sizeof(UbrMsgFormat);
    trx->localShm.addr = buffer;
    trx->ubrTx.trxState = UBR_STATE_CONNECTED;
    trx->ubrRx.localDataQ.addr = buffer + offset;
    trx->ubrRx.capacity = capacity;
    trx->ubrRx.readPos = 0;
}

TEST_F(UbrTest, UBR_TEST_IS_UBR_READABLE) {
    UbrTrx trx = {0};
    memset(&trx, 0, sizeof(UbrTrx));
    constexpr size_t BUFFER_SIZE = 4 * 1024 * 1024;
    uint8_t buffer[BUFFER_SIZE] = {0};
    memset(buffer, 0, BUFFER_SIZE);
    EXPECT_EQ(IsUbrTrxReadable(NULL, 0), HLC_ERR);
    EXPECT_EQ(IsUbrTrxReadable(&trx, 0), HLC_ERR);
    trx.localShm.addr = buffer;
    EXPECT_EQ(IsUbrTrxReadable(NULL, 0), HLC_ERR);
    // case 1: 异常场景
    PrepareUbrRxWithBuffer(&trx, buffer, BUFFER_SIZE);
    UbrMsgFormat *data = (UbrMsgFormat*)trx.ubrRx.localDataQ.addr;
    data->header[UBR_MSG_FLAG_INDEX] = UBR_MSG_CHUNK_EOF;
    data->header[UBR_MSG_LEN_INDEX] = UBR_MSG_PAYLOAD_LEN;
    data->header[UBR_MSG_CHUNK_NUM_INDEX] = 0;
    EXPECT_EQ(IsUbrTrxReadable(&trx, EPOLLET), MPA_MUXER_NOT_READY);

    PrepareUbrRxWithBuffer(&trx, buffer, BUFFER_SIZE);
    data = (UbrMsgFormat*)trx.ubrRx.localDataQ.addr;
    uint32_t chunkNum = 3;
    uint32_t ioNum = 3;
    for (uint32_t i = 0; i < ioNum; i++) {
        for (uint32_t j = 0; j < chunkNum; j++) {
            data->header[UBR_MSG_FLAG_INDEX] = (j == chunkNum - 1) ? UBR_MSG_CHUNK_EOF : UBR_MSG_CHUNK_EXIST;
            data->header[UBR_MSG_LEN_INDEX] = UBR_MSG_PAYLOAD_LEN;
            data->header[UBR_MSG_CHUNK_NUM_INDEX] = chunkNum - j;
        }
    }
    EXPECT_EQ(IsUbrTrxReadable(&trx, EPOLLET), HLC_OK);
}