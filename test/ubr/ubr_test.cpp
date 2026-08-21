/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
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
#include "ubr_listener_util.h"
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

errno_t StrncpyMockErr(char *strDest, size_t destMax, const char *strSrc, size_t count)
{
    UNREFERENCE_PARAM(strDest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(strSrc);
    UNREFERENCE_PARAM(count);
    return -1;
}

errno_t MemsetMockErr(void *dest, size_t destMax, int c, size_t count)
{
    UNREFERENCE_PARAM(dest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(c);
    UNREFERENCE_PARAM(count);
    errno = ENOENT;
    return -1;
}

void* MallocMockErr(size_t size)
{
    UNREFERENCE_PARAM(size);
    return NULL;
}

int PthreadMutexInitMockErr(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr)
{
    UNREFERENCE_PARAM(mutex);
    UNREFERENCE_PARAM(attr);
    return -1;
}

RETURN_CODE UbrMapRemoteShmAddTimerMockErr(SHM *localTrxShm, UbrTrx *trx, const char *localName)
{
    UNREFERENCE_PARAM(localTrxShm);
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(localName);
    return HLC_ERR;
}

RETURN_CODE UbrAddTimerMockErr(UbrTrx *trx)
{
    UNREFERENCE_PARAM(trx);
    return HLC_ERR;
}

RETURN_CODE ApplyAndMapRemoteShmMockOK(UbrTrx *trx, SHM *remoteTrxShm)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(remoteTrxShm);
    return HLC_OK;
}

ssize_t UbrTrxSendmsgMockErr(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(iov);
    UNREFERENCE_PARAM(iovcnt);
    return -1;
}


pthread_mutex_t *GetListenerMutexMockErr(const char *listenerMutexName)
{
    UNREFERENCE_PARAM(listenerMutexName);
    return NULL;
}

pthread_mutex_t g_mockMutex;
pthread_mutex_t *GetListenerMutexMockOk(const char *listenerMutexName)
{
    UNREFERENCE_PARAM(listenerMutexName);
    return &g_mockMutex;
}

RETURN_CODE UbrTrxWriteListenerQMockErr(SHM *listenerQShm, SHM *localTrxShm, UbrTrx *trx,
    uint32_t connectTimeout, const char *localName)
{
    UNREFERENCE_PARAM(listenerQShm);
    UNREFERENCE_PARAM(localTrxShm);
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(connectTimeout);
    UNREFERENCE_PARAM(localName);
    return HLC_ERR;
}

uint32_t g_capturedTimeout = 0;
RETURN_CODE UbrTrxWriteListenerQMockCaptureTimeout(SHM *listenerQShm, SHM *localTrxShm, UbrTrx *trx,
    uint32_t connectTimeout, const char *localName)
{
    UNREFERENCE_PARAM(listenerQShm);
    UNREFERENCE_PARAM(localTrxShm);
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(localName);
    g_capturedTimeout = connectTimeout;
    return HLC_OK;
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
    RETURN_CODE rc = UbrTrxConnect(g_listenName, clientName, 0, &trx, UBR_TRX, 0);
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

void ClientLong(UbrTrx *trx, const char *buf) {
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", g_clientName);
    RETURN_CODE rc = UbrTrxConnect(g_listenName, clientName, 0, &trx, UBR_TRX, 0);
    if (rc != HLC_OK) {
        printf("UbrTrxConnect failed, rc=%d\n", rc);
    }
    ASSERT_EQ(rc, HLC_OK);
    int sendLen = UbrTrxSend(trx, buf, 65536);
    EXPECT_EQ(sendLen, 65536);
    char recvBuf[65536];
    int recvLen = 0;
    while (1) {
        recvLen = UbrTrxRecv(trx, recvBuf, 65536);
        if (recvLen != HLC_RETRY){
            break;
        }
    }
    ASSERT_NE(recvLen, HLC_ERR);
    EXPECT_EQ(recvLen, 65536);
    printf("Client End.\n");
}

void ClientLongWrap(UbrTrx *trx, const char *buf) {
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", g_clientName);
    RETURN_CODE rc = UbrTrxConnect(g_listenName, clientName, 0, &trx, UBR_TRX, 0);
    if (rc != HLC_OK) {
        printf("UbrTrxConnect failed, rc=%d\n", rc);
    }
    ASSERT_EQ(rc, HLC_OK);
    uint32_t totalSendSize = 0;
    while (totalSendSize < 2 * SHM_ALLOC_SIZE) {
        totalSendSize += UbrTrxSend(trx, buf, 65536);
    }
    
    char recvBuf[65536];
    int recvLen = 0;
    uint32_t totalRecvSize = 0;
    while (totalRecvSize < totalSendSize) {
        recvLen = UbrTrxRecv(trx, recvBuf, 65536);
        if (recvLen < 0) {
            if (recvLen == HLC_RETRY) {
                continue;
            }else {
                break;
            }
        }
        totalRecvSize += recvLen;
    }
    ASSERT_NE(recvLen, HLC_ERR);
    EXPECT_EQ(totalRecvSize, totalSendSize);
    printf("Client End.\n");
}

void ClientLongSendShortRecv(UbrTrx *trx, const char *buf) {
    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", g_clientName);
    RETURN_CODE rc = UbrTrxConnect(g_listenName, clientName, 0, &trx, UBR_TRX, 0);
    if (rc != HLC_OK) {
        printf("UbrTrxConnect failed, rc=%d\n", rc);
    }
    ASSERT_EQ(rc, HLC_OK);
    int sendLen = UbrTrxSend(trx, buf, 16384);
    EXPECT_EQ(sendLen, 16384);
    char recvBuf[16384];
    int recvLen = 0;
    while (1) {
        recvLen = UbrTrxRecv(trx, recvBuf, 16384);
        if (recvLen != HLC_RETRY){
            break;
        }
    }
    ASSERT_NE(recvLen, HLC_ERR);
    EXPECT_EQ(recvLen, 16384);
    printf("Client End.\n");
}

void ServerLong(UbrTrx *trx, UbrListener *listener)
{
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &trx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }

    ASSERT_EQ(rc, HLC_OK);
    char recvBuf[65536];
    int recvLen = 0;
    while (1) {
        recvLen = UbrTrxRecv(trx, recvBuf, 65536);
        if (recvLen != HLC_RETRY){
            break;
        }
    }
    ASSERT_NE(recvLen, HLC_ERR);
    int sendLen = UbrTrxSend(trx, recvBuf, 65536);
    EXPECT_EQ(sendLen, recvLen);
    int ret = UbrListenerDestroy(listener);
    printf("UbrListenerDestroy: %d\n", ret);
    UbrTrxClose(trx);
    sleep(1);
    printf("Server End.\n");
}

void ServerLongWrap(UbrTrx *trx, UbrListener *listener)
{
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &trx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }

    ASSERT_EQ(rc, HLC_OK);
    char recvBuf[65536];
    int recvLen = 0;
    int totalRecvLen = 0;
    while (totalRecvLen < 2 * SHM_ALLOC_SIZE) {
        recvLen = UbrTrxRecv(trx, recvBuf, 65536);
        if (recvLen < 0) {
            if (recvLen == HLC_RETRY) {
                continue;
            }else {
                break;
            }
        }
        totalRecvLen += recvLen;
    }
    ASSERT_NE(recvLen, HLC_ERR);
    int totalSendLen = 0;
    while (totalSendLen < totalRecvLen) {
        totalSendLen += UbrTrxSend(trx, recvBuf, 65536);
    }
    EXPECT_EQ(totalSendLen, totalRecvLen);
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

TEST_F(UbrTest, TEST_UBR_CONNECT_LONG_LONG_MSG) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }

    UbrTrx *clientTrx = nullptr;
    char buf[65536] = {0};
    for (uint32_t i = 0; i < sizeof(buf) - 1; ++i) {
        buf[i] = '0' + i % 10;
    }
    std::thread clientT(ClientLong, clientTrx, buf);
    UbrTrx *serverTrx = nullptr;
    char recvBuf[65536];
    std::thread serverT(ServerLong, serverTrx, listener);
    clientT.join();
    serverT.join();
}

TEST_F(UbrTest, TEST_UBR_CONNECT_LONG_LONG_MSG_WRAP) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }

    UbrTrx *clientTrx = nullptr;
    char buf[65536] = {0};
    for (uint32_t i = 0; i < sizeof(buf) - 1; ++i) {
        buf[i] = '0' + i % 10;
    }
    std::thread clientT(ClientLongWrap, clientTrx, buf);
    UbrTrx *serverTrx = nullptr;
    char recvBuf[65536];
    std::thread serverT(ServerLongWrap, serverTrx, listener);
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

void ServerShortBufLong(UbrTrx *trx, UbrListener *listener) {
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &trx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        printf("Listener accept success.\n");
    } else {
        printf("Listener accept failed.\n");
    }
    char recvBuf[1000] = {0};
    int recvLen = 0;
    char totalRecvBuf[16384];
    uint32_t totalRecvLen = 0;
    while (1) {
        if (totalRecvLen == 16384) {
            break;
        }
        memset(recvBuf, 0, 1000);
        recvLen = UbrTrxRecv(trx, recvBuf, 1000);
        if (recvLen >= 0) {
            memcpy(totalRecvBuf + totalRecvLen, recvBuf, recvLen);
            totalRecvLen += recvLen;
            printf("totalRecvLen: %d\n", totalRecvLen);
        }
        sleep(1);
    }
    int sendLen = UbrTrxSend(trx, totalRecvBuf, 16384);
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

TEST_F(UbrTest, TEST_UBR_CONNECT_SHORT_BUF_LONG_MSG) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }

    UbrTrx *clientTrx = nullptr;
    char buf[65536] = {0};
    for (uint32_t i = 0; i < sizeof(buf) - 1; ++i) {
        buf[i] = '0' + i % 10;
    }
    std::thread clientT(ClientLongSendShortRecv, clientTrx, buf);
    UbrTrx *serverTrx = nullptr;
    std::thread serverT(ServerShortBufLong, serverTrx, listener);
    clientT.join();
    serverT.join();
}

void ClientIO(UbrTrx *trx, const char *buf, int ioNum) {
    RETURN_CODE rc = UbrTrxConnect(g_listenName, g_clientName, 0, &trx, UBR_TRX, 0);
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

RETURN_CODE AcquireUbrListenerFromMgrStubOk(UbrListener **listener)
{
    return HLC_OK;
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

    stub.set(AcquireUbrListenerFromMgr, AcquireUbrListenerFromMgrStubOk);
    EXPECT_TRUE(UbrListenerCreate(NULL, 0) == NULL);
    stub.reset(AcquireUbrListenerFromMgr);

    stub.set(snprintf_s, snprintf_s_stub);
    EXPECT_TRUE(UbrListenerCreate(NULL, 0) == NULL);
    stub.reset(snprintf_s);

    stub.set(ShmLocalCalloc, ShmLocalCallocStub);
    EXPECT_TRUE(UbrListenerCreate("NULL", 0) == NULL);
    stub.reset(ShmLocalCalloc);
}

RETURN_CODE CheckListenerAcceptParamMockOk(UbrListener *listener, UbrListenerData *curlistenerData)
{
    return HLC_OK;
}

TEST_F(UbrTest, TEST_UBR_LISTENER_FAIL) {
    ASSERT_EQ(IsUbrListenerNeedProcess(NULL, 0), HLC_ERR);
    UbrListener listener;
    memset(&listener, 0, sizeof(UbrListener));
    listener.listenerShm.addr = NULL;
    ASSERT_EQ(IsUbrListenerNeedProcess(&listener, 0), HLC_ERR);
}


TEST_F(UbrTest, TEST_UBR_CONNECT_REQ_GET_MUTEX_FAIL) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    SHM localTrxShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, 0};
    char localName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(localName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:30");
    UbrTrx *trx;
    AcquireUbrTrxFromMgr(&trx);
    ApplyAndMapLocalShm(trx, &localTrxShm, localName);

    Stub stub;
    stub.set(GetListenerMutex, GetListenerMutexMockErr);
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR);
    stub.reset(GetListenerMutex);

    UbrListenerDestroy(listener);
    ShmLocalFree(&localTrxShm);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_REQ_WRITE_LISTENER_Q_FAIL) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    SHM localTrxShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, 0};
    char localName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(localName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:31");
    UbrTrx *trx;
    AcquireUbrTrxFromMgr(&trx);
    ApplyAndMapLocalShm(trx, &localTrxShm, localName);

    Stub stub;
    stub.set(GetListenerMutex, GetListenerMutexMockOk);
    stub.set(UbrTrxWriteListenerQ, UbrTrxWriteListenerQMockErr);
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR);
    stub.reset(UbrTrxWriteListenerQ);
    stub.reset(GetListenerMutex);

    UbrListenerDestroy(listener);
    ShmLocalFree(&localTrxShm);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_REQ_UDP_QUICK_TRX_TIMEOUT) {
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }
    SHM localTrxShm = {NULL, SHM_ALLOC_SIZE, 0, {0}, 0};
    char localName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(localName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:32");
    UbrTrx *trx;
    AcquireUbrTrxFromMgr(&trx);
    ApplyAndMapLocalShm(trx, &localTrxShm, localName);

    g_capturedTimeout = 0;
    Stub stub;
    stub.set(GetListenerMutex, GetListenerMutexMockOk);
    stub.set(UbrTrxWriteListenerQ, UbrTrxWriteListenerQMockCaptureTimeout);
    stub.set(UbrMapRemoteShmAddTimer, UbrMapRemoteShmAddTimerMockErr);

    trx->type = UDP_QUICK_TRX;
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR);
    ASSERT_EQ(g_capturedTimeout, 1);
    ASSERT_EQ(trx->type, UDP_TRX);

    stub.reset(UbrMapRemoteShmAddTimer);
    stub.reset(UbrTrxWriteListenerQ);
    stub.reset(GetListenerMutex);

    UbrListenerDestroy(listener);
    ShmLocalFree(&localTrxShm);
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

/*
 * Redirects shm_open(name) to open("/home/" + name, ...) to avoid /dev/shm space limit in container.
 */
int shm_open_UserDir(const char *__name, int __oflag, mode_t __mode)
{
    const char *userDir = "/home/";
    char fullPath[SHM_MAX_NAME_BUFF_LEN + sizeof(userDir)] = {0};
    if (strncpy_s(fullPath, sizeof(fullPath), userDir, strlen(userDir)) != 0) {
        return -1;
    }
    size_t offset = strlen(userDir);
    if (strncpy_s(fullPath + offset, sizeof(fullPath) - offset, __name, strlen(__name)) != 0) {
        return -1;
    }
    return open(fullPath, __oflag, __mode);
}

/*
 * Redirects shm_unlink(name) to unlink("/home/" + name) for consistent cleanup.
 */
int shm_unlink_UserDir(const char *__name)
{
    const char *userDir = "/home/";
    char fullPath[SHM_MAX_NAME_BUFF_LEN + sizeof(userDir)] = {0};
    if (strncpy_s(fullPath, sizeof(fullPath), userDir, strlen(userDir)) != 0) {
        return -1;
    }
    size_t offset = strlen(userDir);
    if (strncpy_s(fullPath + offset, sizeof(fullPath) - offset, __name, strlen(__name)) != 0) {
        return -1;
    }
    return unlink(fullPath);
}

uint32_t TimerStartStub(const struct itimerspec *time, void *(*cb)(void *), void *args)
{
    return HLC_ERR;
}



RETURN_CODE ShmRemoteMallocStubOk(SHM *shm)
{
    return HLC_OK;
}

RETURN_CODE ApplyAcceptLocalShmMockErr(UbrListenerData *listenerData, SHM *localTrxShm)
{
    return HLC_ERR;
}

RETURN_CODE ApplyAcceptLocalShmMockOk(UbrListenerData *listenerData, SHM *localTrxShm)
{
    return HLC_OK;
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

    stub.set(CheckListenerAcceptParam, CheckListenerAcceptParamMockOk);
    stub.set(strncpy_s, StrncpyMockErr);
    ASSERT_EQ(UbrListenerAccept(&lst, 0, NULL, UBR_TRX), HLC_ERR);
    stub.reset(strncpy_s);

    stub.set(ShmRemoteMalloc, ShmRemoteMallocStubOk);
    stub.set(ApplyAcceptLocalShm, ApplyAcceptLocalShmMockErr);
    ASSERT_EQ(UbrListenerAccept(&lst, 0, NULL, UBR_TRX), HLC_ERR);
    stub.reset(ApplyAcceptLocalShm);

    stub.set(ApplyAcceptLocalShm, ApplyAcceptLocalShmMockOk);
    stub.set(AcquireUbrTrxFromMgr, AcquireUbrTrxFromMgrStub);
    ASSERT_EQ(UbrListenerAccept(&lst, 0, NULL, UBR_TRX), HLC_ERR);
    stub.reset(AcquireUbrTrxFromMgr);
    stub.reset(ApplyAcceptLocalShm);
    stub.reset(CheckListenerAcceptParam);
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
    RETURN_CODE rc = UbrTrxConnect(g_listenName, clientName, 0, &trx, UBR_TRX, 0);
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
    RETURN_CODE rc = UbrTrxConnect(g_listenName, g_clientName, 0, &trx, UBR_TRX, 0);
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

TEST_F(UbrTest, TEST_UBR_SHUTDOWN_LOGIC) {
    HLC_LOG_ERROR("TEST_UBR_SHUTDOWN_LOGIC start.\n");
    UbrTrx *clientTrx = nullptr;
    UbrTrx *serverTrx = nullptr;
    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    if (listener == NULL) {
        printf("UbrListenerCreate failed\n");
        return;
    }

    char clientName[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:26");
    
    std::thread clientT(CreateLinkClient, std::ref(clientTrx), "SHUTDOWN_LOGIC_TEST", clientName);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    ASSERT_EQ(rc, HLC_OK);
    clientT.join();

    EXPECT_EQ(UbrTrxShutdown(clientTrx, SHUT_RD), HLC_OK);
    EXPECT_EQ(clientTrx->ubrRx.trxState, UBR_STATE_SHUTDOWN);

    EXPECT_EQ(UbrTrxShutdown(serverTrx, SHUT_WR), HLC_OK);
    EXPECT_EQ(serverTrx->ubrTx.trxState, UBR_STATE_SHUTDOWN);

    EXPECT_EQ(UbrTrxShutdown(clientTrx, SHUT_RDWR), HLC_OK);
    EXPECT_EQ(clientTrx->ubrTx.trxState, UBR_STATE_SHUTDOWN);

    EXPECT_EQ(clientTrx->ubrRx.trxState, UBR_STATE_SHUTDOWN);
    EXPECT_EQ(serverTrx->ubrTx.trxState, UBR_STATE_SHUTDOWN);

    UbrTrxClose(clientTrx);
    UbrTrxClose(serverTrx);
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
    stub.set(memset_s, MemsetMockErr);
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR_TIMEOUT);
    stub.reset(memset_s);
    stub.reset(HasTimedOut);
    stub.set(memset_s, MemsetMockErr);
    ((UbrEventQMsg *)trx->ubrTx.localTxEventQ.addr)->flag = UBR_STATE_CONNECTED;
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR);
    stub.reset(memset_s);

    stub.set(UbrMapRemoteShmAddTimer, UbrMapRemoteShmAddTimerMockErr);
    ASSERT_EQ(UbrTrxConnectReq(&listener->listenerShm, &localTrxShm, trx, localName), HLC_ERR);
    stub.reset(UbrMapRemoteShmAddTimer);

    stub.set(strncpy_s, SnprintfMocks);
    ASSERT_EQ(UbrTrxWriteListenerQ(trx, &listener->listenerShm, &localTrxShm, 1, localName), HLC_ERR);
    stub.reset(strncpy_s);

    stub.set(snprintf_s, SnprintfMocks);
    ASSERT_EQ(UbrMapRemoteShmAddTimer(&localTrxShm, trx, localName), HLC_ERR);
    stub.reset(snprintf_s);

    stub.set(UbrAddTimer, UbrAddTimerMockErr);
    stub.set(ApplyAndMapRemoteShm, ApplyAndMapRemoteShmMockOK);
    ASSERT_EQ(UbrMapRemoteShmAddTimer(&localTrxShm, trx, localName), HLC_ERR);
    stub.reset(ApplyAndMapRemoteShm);
    stub.reset(UbrAddTimer);

    stub.set(UbrAddCloseTimer, UbrAddTimerMockErr); //这里用UbrAddTimerMockErr来模拟返回值
    ASSERT_EQ(UbrAddTimer(trx), HLC_ERR);
    stub.reset(UbrAddCloseTimer);

    stub.set(UbrAddHBTimer, UbrAddTimerMockErr); //这里用UbrAddTimerMockErr来模拟返回值
    ASSERT_EQ(UbrAddTimer(trx), HLC_ERR);
    stub.reset(UbrAddHBTimer);

    UbrListenerDestroy(listener);
    ShmLocalFree(&localTrxShm);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_FAIL) {
    EXPECT_EQ(UbrTrxConnect(NULL, NULL, 0, NULL, UBR_TRX, 0), HLC_ERR);
    EXPECT_EQ(UbrTrxConnect("test", NULL, 0, NULL, UBR_TRX, 0), HLC_ERR);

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
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX, 0), HLC_ERR);
    stub.reset(snprintf_s);

    stub.set(ShmRemoteMalloc, ShmRemoteMallocStub);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX, 0), HLC_ERR);
    stub.reset(ShmRemoteMalloc);

    stub.set(AcquireUbrTrxFromMgr, AcquireUbrTrxFromMgrStub);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX, 0), HLC_ERR);
    stub.reset(AcquireUbrTrxFromMgr);

    stub.set(ApplyAndMapLocalShm, ApplyAndMapLocalShmStub);
    stub.set(ApplyAndMapLocalMetaShm, ApplyAndMapLocalShmStub);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX, 0), HLC_ERR);
    stub.reset(ApplyAndMapLocalShm);

    stub.set(AcquireFileLock, AcquireFileLockStub);
    ASSERT_EQ(UbrTrxConnect(g_listenName, clientName, 0, &clientTrx, UBR_TRX, 0), HLC_ERR);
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
    trx->localMetaShm.addr = buffer;
    trx->ubrTx.trxState = UBR_STATE_CONNECTED;
    trx->ubrRx.localMetaQ.addr = buffer + offset;
    trx->ubrRx.localRxEventQ.addr = buffer + offset + sizeof(UbrMsgFormat);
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
    trx.localMetaShm.addr = buffer;
    EXPECT_EQ(IsUbrTrxReadable(NULL, 0), HLC_ERR);
    // case 1: 异常场景
    PrepareUbrRxWithBuffer(&trx, buffer, BUFFER_SIZE);
    UbrMsgFormat *data = (UbrMsgFormat*)trx.ubrRx.localMetaQ.addr;
    data->header[UBR_MSG_FLAG_INDEX] = UBR_MSG_CHUNK_EOF;
    data->header[UBR_MSG_LEN_INDEX] = UBR_MSG_PAYLOAD_LEN;
    data->header[UBR_MSG_CHUNK_NUM_INDEX] = 0;
    EXPECT_EQ(IsUbrTrxReadable(&trx, EPOLLET), MPA_MUXER_NOT_READY);

    PrepareUbrRxWithBuffer(&trx, buffer, BUFFER_SIZE);
    data = (UbrMsgFormat*)trx.ubrRx.localMetaQ.addr;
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

TEST_F(UbrTest, TEST_GET_LISTENER_MUTEX_FAIL) {
    Stub stub;
    stub.set(malloc, MallocMockErr);
    pthread_mutex_t *mutex1 = GetListenerMutex("listener1");
    ASSERT_EQ(mutex1, nullptr);
    stub.reset(malloc);
    stub.set(memset_s, MemsetMockErr);
    pthread_mutex_t *mutex2 = GetListenerMutex("listener2");
    ASSERT_EQ(mutex2, nullptr);
    stub.reset(memset_s);
    stub.set(strncpy_s, StrncpyMockErr);
    pthread_mutex_t *mutex3 = GetListenerMutex("listener3");
    ASSERT_EQ(mutex3, nullptr);
    stub.reset(strncpy_s);
    stub.set(pthread_mutex_init, PthreadMutexInitMockErr);
    pthread_mutex_t *mutex4 = GetListenerMutex("listener4");
    ASSERT_EQ(mutex4, nullptr);
    stub.reset(pthread_mutex_init);
}

TEST_F(UbrTest, TEST_GET_LISTENER_MUTEX_DIFFERENT) {
    pthread_mutex_t *mutex1 = GetListenerMutex("listener1");
    pthread_mutex_t *mutex2 = GetListenerMutex("listener2");
    pthread_mutex_t *mutex1Again = GetListenerMutex("listener1");
    ASSERT_NE(mutex1, nullptr);
    ASSERT_NE(mutex2, nullptr);
    ASSERT_NE(mutex1, mutex2);
    ASSERT_EQ(mutex1, mutex1Again);
    ListenerMutexListFree();
}

void CreateLinkClientWithListener(const char *listenerName, UbrTrx *&trx, const char *msg, const char *clientName)
{
    RETURN_CODE rc = UbrTrxConnect(listenerName, clientName, 0, &trx, UBR_TRX, 0);
    if (rc != HLC_OK) {
        printf("CreateLinkClientWithListener failed, rc=%d\n", rc);
        return;
    }
    ASSERT_EQ(rc, HLC_OK);
    int sendLen = UbrTrxSend(trx, msg, strlen(msg) + 1);
    EXPECT_EQ(sendLen, strlen(msg) + 1);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_DIFFERENT_LISTENER_CONCURRENT) {
    HLC_LOG_ERROR("TEST_UBR_CONNECT_DIFFERENT_LISTENER_CONCURRENT start.\n");
    Stub stub;
    stub.set(shm_open, shm_open_UserDir);
    stub.set(shm_unlink, shm_unlink_UserDir);

    char listenName1[SHM_MAX_NAME_BUFF_LEN] = {0};
    char listenName2[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(listenName1, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s_1", pid, "test");
    snprintf_s(listenName2, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s_2", pid, "test");

    UbrListener *listener1 = UbrListenerCreate(listenName1, 0);
    UbrListener *listener2 = UbrListenerCreate(listenName2, 0);
    ASSERT_NE(listener1, nullptr);
    ASSERT_NE(listener2, nullptr);

    UbrTrx *clientTrx1 = nullptr;
    UbrTrx *clientTrx2 = nullptr;
    UbrTrx *serverTrx1 = nullptr;
    UbrTrx *serverTrx2 = nullptr;

    char clientName1[SHM_MAX_NAME_BUFF_LEN] = {0};
    char clientName2[SHM_MAX_NAME_BUFF_LEN] = {0};
    snprintf_s(clientName1, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:22");
    snprintf_s(clientName2, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:23");

    std::thread clientT1(CreateLinkClientWithListener, listenName1, std::ref(clientTrx1), "TEST_DIFF_LISTENER_1", clientName1);
    std::thread clientT2(CreateLinkClientWithListener, listenName2, std::ref(clientTrx2), "TEST_DIFF_LISTENER_2", clientName2);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener1, 0, &serverTrx1, UBR_TRX)) == HLC_RETRY) {};
    EXPECT_EQ(rc, HLC_OK);

    rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener2, 0, &serverTrx2, UBR_TRX)) == HLC_RETRY) {};
    EXPECT_EQ(rc, HLC_OK);

    clientT1.join();
    clientT2.join();

    char recvBuf1[1024] = {0};
    char recvBuf2[1024] = {0};
    int recvLen1 = 0;
    int recvLen2 = 0;
    while (1) {
        recvLen1 = UbrTrxRecv(serverTrx1, recvBuf1, 1024);
        if (recvLen1 != HLC_RETRY) break;
    }
    while (1) {
        recvLen2 = UbrTrxRecv(serverTrx2, recvBuf2, 1024);
        if (recvLen2 != HLC_RETRY) break;
    }
    EXPECT_EQ(recvLen1, strlen("TEST_DIFF_LISTENER_1") + 1);
    EXPECT_EQ(recvLen2, strlen("TEST_DIFF_LISTENER_2") + 1);
    EXPECT_STREQ(recvBuf1, "TEST_DIFF_LISTENER_1");
    EXPECT_STREQ(recvBuf2, "TEST_DIFF_LISTENER_2");

    UbrTrxClose(clientTrx1);
    UbrTrxClose(clientTrx2);
    UbrTrxClose(serverTrx1);
    UbrTrxClose(serverTrx2);
    UbrListenerDestroy(listener1);
    UbrListenerDestroy(listener2);
}

TEST_F(UbrTest, TEST_UBR_CONNECT_SAME_LISTENER_CONCURRENT) {
    HLC_LOG_ERROR("TEST_UBR_CONNECT_SAME_LISTENER_CONCURRENT start.\n");
    Stub stub;
    stub.set(shm_open, shm_open_UserDir);
    stub.set(shm_unlink, shm_unlink_UserDir);
    UbrTrx *clientTrx1 = nullptr;
    UbrTrx *clientTrx2 = nullptr;
    UbrTrx *serverTrx1 = nullptr;
    UbrTrx *serverTrx2 = nullptr;

    UbrListener *listener = UbrListenerCreate(g_listenName, 0);
    ASSERT_NE(listener, nullptr);

    char clientName1[SHM_MAX_NAME_BUFF_LEN] = {0};
    char clientName2[SHM_MAX_NAME_BUFF_LEN] = {0};
    pid_t pid = getpid();
    snprintf_s(clientName1, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:24");
    snprintf_s(clientName2, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%d_%s", pid, "127.0.0.1:25");

    std::thread clientT1(CreateLinkClientWithListener, g_listenName, std::ref(clientTrx1), "TEST_SAME_LISTENER_1", clientName1);
    std::thread clientT2(CreateLinkClientWithListener, g_listenName, std::ref(clientTrx2), "TEST_SAME_LISTENER_2", clientName2);

    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx1, UBR_TRX)) == HLC_RETRY) {};
    EXPECT_EQ(rc, HLC_OK);

    rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx2, UBR_TRX)) == HLC_RETRY) {};
    EXPECT_EQ(rc, HLC_OK);

    clientT1.join();
    clientT2.join();

    char recvBuf1[1024] = {0};
    char recvBuf2[1024] = {0};
    int recvLen1 = 0;
    int recvLen2 = 0;
    while (1) {
        recvLen1 = UbrTrxRecv(serverTrx1, recvBuf1, 1024);
        if (recvLen1 != HLC_RETRY) break;
    }
    while (1) {
        recvLen2 = UbrTrxRecv(serverTrx2, recvBuf2, 1024);
        if (recvLen2 != HLC_RETRY) break;
    }
    EXPECT_EQ(recvLen1, (int)strlen("TEST_SAME_LISTENER_1") + 1);
    EXPECT_EQ(recvLen2, (int)strlen("TEST_SAME_LISTENER_2") + 1);
    bool match1 = (strcmp(recvBuf1, "TEST_SAME_LISTENER_1") == 0);
    bool match2 = (strcmp(recvBuf2, "TEST_SAME_LISTENER_2") == 0);
    bool match3 = (strcmp(recvBuf1, "TEST_SAME_LISTENER_2") == 0);
    bool match4 = (strcmp(recvBuf2, "TEST_SAME_LISTENER_1") == 0);
    EXPECT_TRUE(match1 || match3);
    EXPECT_TRUE(match2 || match4);
    EXPECT_NE(recvBuf1, recvBuf2);

    UbrTrxClose(clientTrx1);
    UbrTrxClose(clientTrx2);
    UbrTrxClose(serverTrx1);
    UbrTrxClose(serverTrx2);
    UbrListenerDestroy(listener);
}

TEST_F(UbrTest, TEST_UBR_TRX_SENDMSG) {
    PrewriteUbrTx(NULL);
    PrewriteUbrRx(NULL);
    struct iovec iov[1];
    ssize_t ret = UbrTrxSendmsg(NULL, iov, 1);
    ASSERT_EQ(ret, HLC_ERR);
}

TEST_F(UbrTest, TEST_UBR_TRX_RECVMSG) {
    UbrTrx trx = {0};
    memset(&trx, 0, sizeof(UbrTrx));
    constexpr size_t BUFFER_SIZE = 4 * 1024 * 1024;
    uint8_t buffer[BUFFER_SIZE] = {0};
    memset(buffer, 0, BUFFER_SIZE);

    PrepareUbrRxWithBuffer(&trx, buffer, BUFFER_SIZE);
    trx.ubrRx.trxState = UBR_STATE_CONNECTED;
    UbrMsgFormat *data = (UbrMsgFormat*)trx.ubrRx.localMetaQ.addr;
    data->header[UBR_MSG_FLAG_INDEX] = UBR_MSG_CHUNK_NONE;

    struct iovec iov[1];
    iov[0].iov_base = buffer;
    iov[0].iov_len = 256;

    ssize_t ret = UbrTrxRecvmsg(&trx, iov, 1);
    ASSERT_EQ(ret, HLC_RETRY);

    trx.ubrRx.trxState = UBR_STATE_CLOSED;
    ret = UbrTrxRecvmsg(&trx, iov, 1);
    ASSERT_EQ(ret, HLC_ERR);
}
