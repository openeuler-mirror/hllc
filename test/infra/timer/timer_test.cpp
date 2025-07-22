/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Timer UT
* Created: 2025/07/10
 */
#include <ctime>
#include <string>
#include <sys/epoll.h>
#include <pthread.h>
#include <sys/timerfd.h>
#include <errno.h>
#include "gtest/gtest.h"
#include "timer_mgr.h"
#include "hlc_config.h"
#include "common.h"
#include "hlc.h"
#include "stub.h"
#include "timer_test.h"

#define TIMER_SEC_VALUE 1

void *TimerCallBack(void * args)
{
    printf("received msg : %s\n", (char *)args);
    return nullptr;
}

int EpollCreateErrMock(int flag)
{
    UNREFERENCE_PARAM(flag);
    return -1;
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

int PThreadCreateMock(pthread_t * thread, const pthread_attr_t attr, typeof(void *(void *)) *start_routine, void *arg)
{
    UNREFERENCE_PARAM(thread);
    UNREFERENCE_PARAM(attr);
    UNREFERENCE_PARAM(start_routine);
    UNREFERENCE_PARAM(arg);
    return EAGAIN;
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

TEST(TimerTest, TEST_TIMER_INIT_FAIL) {
    HlcConfigInit(HLC_CONFIG_PATH);
    Stub stub;
    stub.set(epoll_create1, EpollCreateErrMock);
    TimerInit();
    EXPECT_EQ(GetActiveTimerNum(), 0);
    stub.reset(epoll_create1);
}

TEST(TimerTest, TEST_TIMER_INIT_THREAD_CREATE_FAIL) {
    Stub stub;
    stub.set(pthread_create, PThreadCreateMock);
    EXPECT_EQ(GetActiveTimerNum(), 0);
    stub.reset(pthread_create);
}

TEST(TimerTest, TEST_TIMER_CTX_VALIDATION_TEST) {
    EXPECT_EQ(TimerFdCtxValidate(MAX_FD + 1), HLC_ERR);
    EXPECT_EQ(TimerFdCtxValidate(0), HLC_ERR);
}

TEST(TimerTest, TEST_TIMER_INIT) {
    TimerInit();
    EXPECT_EQ(GetActiveTimerNum(), 0);
}

TEST(TimerTest, TEST_TIMER_CALLBACK_TEST_EPOLL_CTL_FAIL) {
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };

    std::string args = "This is a callback args";
    Stub stub;
    stub.set(epoll_ctl, EpollCtlErrMock);
    TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str());
    stub.reset(epoll_ctl);
    EXPECT_EQ(GetActiveTimerNum(), 0);
}

TEST(TimerTest, TEST_TIMER_CALLBACK_TEST_SET_TIME_FAIL) {
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };

    std::string args = "This is a callback args";
    Stub stub;
    stub.set(timerfd_settime, SetTimeMock);
    TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str());
    stub.reset(timerfd_settime);
    EXPECT_EQ(GetActiveTimerNum(), 0);
}

TEST(TimerTest, TEST_TIMER_FD_CREATE_FAIL) {
    std::string args = "Timer create failed test case args";
    Stub stub;
    stub.set(timerfd_create, TimerFdCreateMock);
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 0},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };
    TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str());
    stub.reset(timerfd_settime);
    EXPECT_EQ(GetActiveTimerNum(), 0);
}

TEST(TimerTest, TEST_TIMER_CALLBACK_TEST) {
    struct itimerspec timeSpec = {
        .it_interval = {.tv_sec = 0, .tv_nsec = 500 * 1000 * 1000},
        .it_value = {.tv_sec = TIMER_SEC_VALUE, .tv_nsec = 0}
    };

    std::string args = "This is a callback args";
    int32_t fd =TimerStart(&timeSpec, TimerCallBack, (void *)args.c_str());
    EXPECT_EQ(GetActiveTimerNum(), 1);
    sleep(TIMER_SEC_VALUE + 1);
    EXPECT_EQ(GetActiveTimerNum(), 1);
    DeleteTimer(fd);
    EXPECT_EQ(GetActiveTimerNum(), 0);
}