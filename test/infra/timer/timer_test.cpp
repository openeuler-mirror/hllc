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
#include <ctime>
#include <string>
#include <sys/epoll.h>
#include <pthread.h>
#include <sys/timerfd.h>
#include <sys/stat.h>
#include <errno.h>
#include "gtest/gtest.h"
#include "timer_utils.h"
#include "timer_mgr.h"
#include "hlc_config.h"
#include "common.h"
#include "hlc.h"
#include "stub.h"
#include "common_stub.h"
#include "sock_unix.h"
#include "timer_test.h"

#define TIMER_SEC_VALUE 1
#define REPEATE_INIT_TIMES 5
static int g_timerFd = 0;
void *TimerCallBack(void * args)
{
    printf("received msg : %s\n", (char *)args);
    return nullptr;
}

void *DeleteTimerCallBack(void * args)
{
    printf("delete %d\n", g_timerFd);
    if (g_timerFd > 0) {
        DeleteTimer(g_timerFd);
    }
    return nullptr;
}

int EpollCtlErrMock(int epfd, int op, int fd, struct epoll_event * event)
{
    UNREFERENCE_PARAM(epfd);
    UNREFERENCE_PARAM(op);
    UNREFERENCE_PARAM(fd);
    UNREFERENCE_PARAM(event);
    errno = ENOENT;
    return -1;
}

int SetTimeMock(int tfd, int flags, const struct itimerspec newVal, struct itimerspec old)
{
    UNREFERENCE_PARAM(tfd);
    UNREFERENCE_PARAM(flags);
    UNREFERENCE_PARAM(newVal);
    UNREFERENCE_PARAM(old);
    return -1;
}
int EpollWaitMock(int efd, struct epoll_event *events, int maxevents, int timeout)
{
    UNREFERENCE_PARAM(efd);
    UNREFERENCE_PARAM(events);
    UNREFERENCE_PARAM(maxevents);
    UNREFERENCE_PARAM(timeout);
    return -1;
}
int TimerFdCreateMock(int clockId, int flag)
{
    UNREFERENCE_PARAM(clockId);
    UNREFERENCE_PARAM(flag);
    return -1;
}


TEST_F(TimerTest, TEST_REPEATE_INIT_DESTROY) {
    HlcFini();
    for (uint32_t i = 0; i < REPEATE_INIT_TIMES; i++) {
        int ret = HlcInit();
        ASSERT_EQ(ret, HLC_OK);
        HlcFini();
    }
    int ret = HlcInit();
    sleep(1);
    ASSERT_EQ(ret, HLC_OK);
}

TEST_F(TimerTest, TEST_TIMER_CTX_VALIDATION_TEST) {
    EXPECT_EQ(TimerFdCtxValidate(g_hlcConfig->maxSystemFd + 1), HLC_ERR);
    EXPECT_EQ(TimerFdCtxValidate(0), HLC_ERR);
}

TEST_F(TimerTest, TEST_TIMER_INIT) {
    uint32_t timerNum = GetActiveTimerNum();
    TimerInit();
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
}

TEST_F(TimerTest, TEST_TIMER_CALLBACK_TEST_EPOLL_CTL_FAIL) {
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };
    uint32_t timerNum = GetActiveTimerNum();
    std::string args = "This is a callback args";
    Stub stub;
    stub.set(sys_epoll_ctl, EpollCtlErrMock);
    TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str(), NULL);
    stub.reset(sys_epoll_ctl);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
}

TEST_F(TimerTest, TEST_TIMER_CALLBACK_TEST_SET_TIME_FAIL) {
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };

    uint32_t timerNum = GetActiveTimerNum();
    std::string args = "This is a callback args";
    Stub stub;
    stub.set(timerfd_settime, SetTimeMock);
    TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str(), NULL);
    stub.reset(timerfd_settime);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
}

TEST_F(TimerTest, TEST_TIMER_FD_CREATE_FAIL) {
    std::string args = "Timer create failed test case args";
    Stub stub;
    stub.set(timerfd_create, TimerFdCreateMock);
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };
    uint32_t timerNum = GetActiveTimerNum();
    TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str(), NULL);
    stub.reset(timerfd_settime);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
}
TEST_F(TimerTest, TEST_TIMER_SINGLE_CALLBACK_TEST) {
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };
    uint32_t timerNum = GetActiveTimerNum();
    std::string args = "This is a single callback args";
    int32_t fd = TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str(), NULL);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 1);
    sleep(TIMER_SEC_VALUE + 1);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
    DeleteTimerSafe(fd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
}

TEST_F(TimerTest, TEST_TIMER_PERIODICAL_CALLBACK_TEST) {
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 500 * 1000 * 1000},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };
    uint32_t timerNum = GetActiveTimerNum();
    std::string args = "This is a periodical callback args";
    int32_t fd = TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str(), NULL);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 1);
    sleep(TIMER_SEC_VALUE + 1);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 1);
    DeleteTimerSafe(fd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
}

TEST_F(TimerTest, TEST_TIMER_DELETE_IN_CALLBACK_TEST) {
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 500},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };

    g_timerFd = TimerStart(&timeSpec, DeleteTimerCallBack, NULL, NULL);
    printf("g_timerFd = %d\n", g_timerFd);
    sleep(TIMER_SEC_VALUE + 1);
    uint32_t timerNum = GetActiveTimerNum();
    DeleteTimerSafe(g_timerFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
    g_timerFd = 0;
}

TEST_F(TimerTest, TEST_TIMER_START_EPOLL_FAILED) {
    Stub stub;
    stub.set(epoll_create1, ReturnOsFail);
    RETURN_CODE ret = StartTimeEpoll();
    EXPECT_EQ(ret, HLC_OK);
    stub.reset(epoll_create1);

    stub.set(pthread_attr_setaffinity_np, ReturnOsFail);
    ret = StartTimeEpoll();
    EXPECT_EQ(ret, HLC_ERR);
    stub.reset(pthread_attr_setaffinity_np);

    stub.set(pthread_create, ReturnOsFail);
    ret = StartTimeEpoll();
    EXPECT_EQ(ret, HLC_ERR);
    stub.reset(pthread_create);
}

TEST_F(TimerTest, TEST_TIMER_EXE_CB_TEST) {
    Stub stub;
    stub.set(pthread_attr_setaffinity_np, ReturnOsFail);
    stub.set(pthread_attr_setdetachstate, ReturnOsFail);
    stub.set(pthread_create, ReturnOsFail);
    RETURN_CODE ret = ExecuteCallback(0);
    stub.reset(pthread_attr_setaffinity_np);
    stub.reset(pthread_attr_setdetachstate);
    stub.reset(pthread_create);

    EXPECT_EQ(ret, HLC_ERR);
}

TEST_F(TimerTest, TEST_PRINT_HEARTBEAT_INFO_NULL_PARAM) {
    PrintHeartbeatInfo(NULL, "test format %d", 1);
    PrintHeartbeatInfo("/tmp/test_heartbeat.txt", NULL);
}

int VsnprintfFailMock(char *strDest, size_t destMax, size_t count, const char *format, va_list args)
{
    UNREFERENCE_PARAM(strDest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(count);
    UNREFERENCE_PARAM(format);
    UNREFERENCE_PARAM(args);
    return -1;
}

TEST_F(TimerTest, TEST_PRINT_HEARTBEAT_INFO_VSNPRINTF_FAIL) {
    Stub stub;
    stub.set(vsnprintf_s, VsnprintfFailMock);
    PrintHeartbeatInfo("/tmp/test_heartbeat.txt", "test format %d", 1);
    stub.reset(vsnprintf_s);
}

char* GetTimeStrFailMock(char *strDest, size_t destMax, const char *format)
{
    UNREFERENCE_PARAM(strDest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(format);
    return NULL;
}

TEST_F(TimerTest, TEST_PRINT_HEARTBEAT_INFO_GET_TIME_STR_FAIL) {
    Stub stub;
    stub.set(HlcGetTimeStr, GetTimeStrFailMock);
    PrintHeartbeatInfo("/tmp/test_heartbeat.txt", "test format %d", 1);
    stub.reset(HlcGetTimeStr);
}

FILE* FOpenFailMock(const char *__restrict __filename, const char *__restrict __modes)
{
    UNREFERENCE_PARAM(__filename);
    UNREFERENCE_PARAM(__modes);
    return NULL;
}

TEST_F(TimerTest, TEST_PRINT_HEARTBEAT_INFO_FOPEN_FAIL) {
    Stub stub;
    stub.set(fopen, FOpenFailMock);
    PrintHeartbeatInfo("/tmp/test_heartbeat.txt", "test format %d", 1);
    stub.reset(fopen);
}

int StatFailMock(const char *path, struct stat *buf)
{
    UNREFERENCE_PARAM(path);
    UNREFERENCE_PARAM(buf);
    errno = ENOENT;
    return -1;
}

int MkdirEexistMock(const char *path, mode_t mode)
{
    UNREFERENCE_PARAM(path);
    UNREFERENCE_PARAM(mode);
    errno = EEXIST;
    return -1;
}

int MkdirEaccesMock(const char *path, mode_t mode)
{
    UNREFERENCE_PARAM(path);
    UNREFERENCE_PARAM(mode);
    errno = EACCES;
    return -1;
}

static int g_fopenMockCnt = 0;

FILE* FOpenCountMock(const char *__restrict __filename, const char *__restrict __modes)
{
    UNREFERENCE_PARAM(__filename);
    UNREFERENCE_PARAM(__modes);
    g_fopenMockCnt++;
    return NULL;
}

TEST_F(TimerTest, TEST_PRINT_HEARTBEAT_INFO_MKDIR_EEXIST_CONTINUE) {
    Stub stub;
    g_fopenMockCnt = 0;
    stub.set(stat, StatFailMock);
    stub.set(mkdir, MkdirEexistMock);
    stub.set(fopen, FOpenCountMock);
    PrintHeartbeatInfo("/tmp/test_heartbeat.txt", "test format %d", 1);
    stub.reset(stat);
    stub.reset(mkdir);
    stub.reset(fopen);

    EXPECT_EQ(g_fopenMockCnt, 1);
}

TEST_F(TimerTest, TEST_PRINT_HEARTBEAT_INFO_MKDIR_REAL_FAIL_ABORT) {
    Stub stub;
    g_fopenMockCnt = 0;
    stub.set(stat, StatFailMock);
    stub.set(mkdir, MkdirEaccesMock);
    stub.set(fopen, FOpenCountMock);
    PrintHeartbeatInfo("/tmp/test_heartbeat.txt", "test format %d", 1);
    stub.reset(stat);
    stub.reset(mkdir);
    stub.reset(fopen);

    EXPECT_EQ(g_fopenMockCnt, 0);
}
TEST_F(TimerTest, TEST_TIMER_INVALID_FD_BRANCHES) {
    const uint32_t badFd = g_hlcConfig->maxSystemFd + 1;
    EXPECT_NO_FATAL_FAILURE(DeleteTimerSafe(badFd));
    EXPECT_NO_FATAL_FAILURE(DeleteTimer(badFd));
    EXPECT_NO_FATAL_FAILURE(CloseTimerFd(badFd));
}
