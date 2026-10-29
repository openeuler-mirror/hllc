/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include "statistics_test.h"
#include "hlc.h"
#include "ub_event_cb.h"
#include <unistd.h>
#include "common.h"

int StatMock(const char *__restrict __file, struct stat *__restrict __buf)
{
    UNREFERENCE_PARAM(__file);
    UNREFERENCE_PARAM(__buf);
    errno = ENOENT;
    return -1;
}

int MkdirMock(const char *__path, __mode_t __mode)
{
    UNREFERENCE_PARAM(__path);
    UNREFERENCE_PARAM(__mode);
    errno = ENOENT;
    return -1;
}

int SnprintfMock(char *strDest, size_t destMax, size_t count, const char *format, ...)
{
    UNREFERENCE_PARAM(strDest);
    UNREFERENCE_PARAM(destMax);
    UNREFERENCE_PARAM(count);
    UNREFERENCE_PARAM(format);
    errno = ENOENT;
    return -1;
}

int FprintfMock(FILE *__restrict __stream, const char *__restrict __format, ...)
{
    UNREFERENCE_PARAM(__stream);
    UNREFERENCE_PARAM(__format);
    errno = ENOENT;
    return -1;
}

RETURN_CODE PrintfDelayStatInfoMock(FILE *delayFile)
{
    UNREFERENCE_PARAM(delayFile);
    return HLC_ERR;
}

RETURN_CODE HlcPrintfLinkInfoMock(FILE *delayFile)
{
    UNREFERENCE_PARAM(delayFile);
    return HLC_ERR;
}

STATIC RETURN_CODE OpenAndLockFileMock(const char *fileBaseName, FILE **filePtr, uint32_t isLock)
{
    UNREFERENCE_PARAM(fileBaseName);
    UNREFERENCE_PARAM(filePtr);
    UNREFERENCE_PARAM(isLock);
    return HLC_ERR;
}

STATIC RETURN_CODE UnlockAndCloseFileMock(FILE **filePtr, uint32_t isLock)
{
    UNREFERENCE_PARAM(filePtr);
    UNREFERENCE_PARAM(isLock);
    return HLC_ERR;
}

int PthreadMutexLockMock(pthread_mutex_t *mutex)
{
    UNREFERENCE_PARAM(mutex);
    return -1;
}

FILE *FOpenMock(const char *__restrict __filename, const char *__restrict __modes)
{
    UNREFERENCE_PARAM(__filename);
    UNREFERENCE_PARAM(__modes);
    return NULL;
}

int StatOpenMock(const char *__path, int __flags, ...)
{
    UNREFERENCE_PARAM(__path);
    UNREFERENCE_PARAM(__flags);
    errno = EACCES;
    return -1;
}

STATIC RETURN_CODE BackupStatFileMock(char* fileBaseName, const char* fileExtension)
{
    UNREFERENCE_PARAM(fileBaseName);
    UNREFERENCE_PARAM(fileExtension);
    return HLC_ERR;
}

int32_t TimerStartMock(const struct itimerspec *time, void *(*cb)(void *), void *args)
{
    UNREFERENCE_PARAM(time);
    UNREFERENCE_PARAM(cb);
    UNREFERENCE_PARAM(args);
    return -1;
}

RETURN_CODE HlcStatTimerCreateMock(char* fileBaseName)
{
    UNREFERENCE_PARAM(fileBaseName);
    return HLC_ERR;
}

TEST_F(StatisticsTest, STAT_INIT_SUCCESS) {
    InitFdStats(1);
    for (uint32_t i = 0; i < 10000; i++) {
        uint64_t start = LatencyStart();
        LatencyEnd(1, TCP_RTT_LATENCY, start);
    }
    g_hlcConfig->statPrintfCycle = 2;
    uint32_t timerNum = GetActiveTimerNum();
    ASSERT_EQ(HlcStatInit(), HLC_OK);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 3);
    printf("g_delayFd=%d,g_linkFd=%d,g_ubeventFd=%d\n", g_delayFd, g_linkFd,g_ubeventFd);
    sleep(g_hlcConfig->statPrintfCycle + 1);
    DeleteTimerSafe(g_delayFd);
    DeleteTimerSafe(g_linkFd);
    DeleteTimerSafe(g_ubeventFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
    DestroyFdStats(1);
}

TEST_F(StatisticsTest, LINK_STAT_SUCCESS) {
    InitFdStats(2);
    uint64_t start = LatencyStart();
    LatencyEnd(2, UBR_CONNECT_LATENCY, start);
    int ret = HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, UBR_CONNECT_LATENCY, 2);
    EXPECT_EQ(ret, 0);

    start = LatencyStart();
    LatencyEnd(2, UBR_CLOSE_LATENCY, start);
    ret = HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, UBR_CLOSE_LATENCY, 2);
    EXPECT_EQ(ret, 0);
    DestroyFdStats(2);
}

TEST_F(StatisticsTest, MKDIR_MOCK) {
    Stub stub;
    stub.set(stat, StatMock);
    stub.set(lstat, StatMock);
    stub.set(mkdir, MkdirMock);
    EXPECT_EQ(HlcStatPathCreate(HLC_STATISTICS_PATH), HLC_ERR);
    stub.reset(mkdir);
    stub.reset(stat);
    stub.reset(lstat);
}

TEST_F(StatisticsTest, PRINTF_LINK_DELAY_INFO_FAIL) {
    const char *delayBaseName = HLC_DELAY_FILE_BASE_NAME;
    InitFdStats(1);
    uint64_t start = LatencyStart();
    usleep(1);
    LatencyEnd(1, UBR_CONNECT_LATENCY, start);
    g_hlcConfig->statPrintfSwitch = STAT_OFF;
    EXPECT_EQ(HlcPrintfLinkDelayInfo(delayBaseName, UBR_CONNECT_LATENCY, 1), HLC_OK);
    g_hlcConfig->statPrintfSwitch = STAT_UP;
    EXPECT_EQ(HlcPrintfLinkDelayInfo(delayBaseName, TCP_RTT_LATENCY, 1), HLC_ERR);
    Stub stub;
    stub.set(OpenAndLockFile, OpenAndLockFileMock);
    start = LatencyStart();
    usleep(1);
    LatencyEnd(1, UBR_CONNECT_LATENCY, start);
    EXPECT_EQ(HlcPrintfLinkDelayInfo(delayBaseName, UBR_CONNECT_LATENCY, 1), HLC_ERR);
    stub.reset(OpenAndLockFile);

    stub.set(fprintf, FprintfMock);
    start = LatencyStart();
    usleep(1);
    LatencyEnd(1, UBR_CONNECT_LATENCY, start);
    EXPECT_EQ(HlcPrintfLinkDelayInfo(delayBaseName, UBR_CONNECT_LATENCY, 1), HLC_ERR);
    stub.reset(fprintf);

    stub.set(UnlockAndCloseFile, UnlockAndCloseFileMock);
    start = LatencyStart();
    usleep(1);
    LatencyEnd(1, UBR_CONNECT_LATENCY, start);
    EXPECT_EQ(HlcPrintfLinkDelayInfo(delayBaseName, UBR_CONNECT_LATENCY, 1), HLC_ERR);
    stub.reset(UnlockAndCloseFile);
    FILE* filePtr = NULL;
    OpenAndLockFile(delayBaseName, &filePtr, UNLOCK);
    UnlockAndCloseFile(&filePtr, LOCK);
}

TEST_F(StatisticsTest, PRINTF_FAIL) {
    InitFdStats(1);
    uint64_t start = LatencyStart();
    usleep(1);
    LatencyEnd(1, TCP_RTT_LATENCY, start);
    const char *fileBaseName = HLC_DELAY_FILE_BASE_NAME;
    FILE* filePtr = NULL;
    EXPECT_EQ(HlcPrintfDelayStatInfo(filePtr), HLC_ERR);
    OpenAndLockFile(fileBaseName, &filePtr, UNLOCK);
    Stub stub;
    stub.set(snprintf_s, SnprintfMock);
    EXPECT_EQ(OpenAndLockFile(fileBaseName, &filePtr, LOCK), HLC_ERR);
    stub.reset(snprintf_s);

    stub.set(fprintf, FprintfMock);
    start = LatencyStart();
    usleep(1);
    LatencyEnd(1, TCP_RTT_LATENCY, start);
    EXPECT_EQ(HlcPrintfDelayStatInfo(filePtr), HLC_ERR);
    g_linkInfoMgr.linkNum = 1;
    EXPECT_EQ(HlcPrintfLinkInfo(filePtr), HLC_ERR);
    g_linkInfoMgr.linkNum = 0;
    stub.reset(fprintf);
    DestroyFdStats(1);
}

RETURN_CODE ReturnOk();
RETURN_CODE ReturnError();
TEST_F(StatisticsTest, UB_EVENT_FAIL) {
    g_hlcConfig->statPrintfSwitch = STAT_OFF;
    HLCPrintfUbEventCallBack(NULL);

    Stub stub;
    g_hlcConfig->statPrintfSwitch = STAT_UP;
    stub.set(OpenAndLockFile, ReturnError);
    HLCPrintfUbEventCallBack(NULL);

    g_hlcConfig->statPrintfSwitch = STAT_UP;
    stub.set(OpenAndLockFile, ReturnOk);
    stub.set(HlcPrintfUbEventInfo, ReturnError);
    stub.set(UnlockAndCloseFile, ReturnError);
    HLCPrintfUbEventCallBack(NULL);

    g_hlcConfig->statPrintfSwitch = STAT_UP;
    stub.set(HlcPrintfUbEventInfo, ReturnOk);
    stub.set(UnlockAndCloseFile, ReturnError);
    HLCPrintfUbEventCallBack(NULL);

    g_hlcConfig->statPrintfSwitch = STAT_UP;
    stub.set(UnlockAndCloseFile, ReturnOk);
    HLCPrintfUbEventCallBack(NULL);
    stub.reset(HlcPrintfUbEventInfo);
    stub.reset(UnlockAndCloseFile);
    stub.reset(OpenAndLockFile);
}

void* ReturnNullptr();
TEST_F(StatisticsTest, PRINTF_UB_EVENT_FAIL) {
    Stub stub;
    stub.set(HlcGetTimeStr, ReturnNullptr);
    HlcPrintfUbEventInfo(NULL);
    stub.reset(HlcGetTimeStr);

    HlcPrintfUbEventInfo(NULL);
    g_ubEventCnt = 1;
    stub.set(fprintf, ReturnError);
    HlcPrintfUbEventInfo(NULL);

    stub.set(fprintf, ReturnOk);
    HlcPrintfUbEventInfo(NULL);
}

/* ****************************************************************************
测试用例描述:测试OpenAndLockFile是否符合预期
预期结果:
1. 模拟snprintf_s失败，返回HLC_ERR；
2. 模拟open失败，返回HLC_ERR；
3. 模拟pthread_mutex_lock失败，返回HLC_ERR；
**************************************************************************** */
TEST_F(StatisticsTest, FOPEN_FAIL) {
    const char *fileBaseName = HLC_DELAY_FILE_BASE_NAME;
    FILE* filePtr;
    Stub stub;
    stub.set(open, StatOpenMock);
    EXPECT_EQ(OpenAndLockFile(fileBaseName, &filePtr, LOCK), HLC_ERR);
    stub.reset(open);
}

TEST_F(StatisticsTest, PTHREAD_MUTEX_LOCK_FAIL) {
    const char *fileBaseName = HLC_DELAY_FILE_BASE_NAME;
    FILE* filePtr;

    Stub stub;
    stub.set(pthread_mutex_lock, PthreadMutexLockMock);
    EXPECT_EQ(OpenAndLockFile(fileBaseName, &filePtr, LOCK), HLC_ERR);
    stub.reset(pthread_mutex_lock);
}

/* ****************************************************************************
测试用例描述:测试打印数据到文件里面时失败，定时器是否删除
预期结果:
1. 打印到delay_info.txt文件失败，定时器删除
2. 打印到link_info.txt文件失败，定时器删除
**************************************************************************** */
TEST_F(StatisticsTest, OPEN_FILE_OR_LOCK_FAIL) {
    uint32_t timerNum = GetActiveTimerNum();
    StatTimerCreate();
    Stub stub;
    stub.set(OpenAndLockFile, OpenAndLockFileMock);
    HlcPrintfDelayStatInfoCallBack(NULL);
    stub.reset(OpenAndLockFile);
    DeleteTimerSafe(g_delayFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 2);

    stub.set(OpenAndLockFile, OpenAndLockFileMock);
    HlcPrintfLinkInfoCallBack(NULL);
    stub.reset(OpenAndLockFile);
    DeleteTimerSafe(g_linkFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 1);

    stub.set(OpenAndLockFile, OpenAndLockFileMock);
    HLCPrintfUbEventCallBack(NULL);
    stub.reset(OpenAndLockFile);
    DeleteTimerSafe(g_ubeventFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
}

TEST_F(StatisticsTest, PRINT_FILE_FAIL) {
    uint32_t timerNum = GetActiveTimerNum();
    StatTimerCreate();
    Stub stub;
    stub.set(HlcPrintfDelayStatInfo, PrintfDelayStatInfoMock);
    HlcPrintfDelayStatInfoCallBack(NULL);
    DeleteTimerSafe(g_delayFd);
    stub.reset(HlcPrintfDelayStatInfo);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 2);
    EXPECT_EQ(g_hlcConfig->statPrintfSwitch, STAT_OFF);
    g_hlcConfig->statPrintfSwitch = STAT_UP;
    stub.set(HlcPrintfLinkInfo, HlcPrintfLinkInfoMock);
    HlcPrintfLinkInfoCallBack(NULL);
    stub.reset(HlcPrintfLinkInfo);
    DeleteTimerSafe(g_linkFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 1);
    stub.set(HlcPrintfUbEventInfo, HlcPrintfLinkInfoMock);
    HLCPrintfUbEventCallBack(NULL);
    stub.reset(HlcPrintfUbEventInfo);
    DeleteTimerSafe(g_ubeventFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
}

TEST_F(StatisticsTest, CLOSE_FILE_OR_UNLOCK_FAIL) {
    uint32_t timerNum = GetActiveTimerNum();
    StatTimerCreate();
    Stub stub;
    stub.set(UnlockAndCloseFile, UnlockAndCloseFileMock);
    HlcPrintfLinkInfoCallBack(NULL);
    DeleteTimerSafe(g_linkFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum + 2);
    EXPECT_EQ(g_hlcConfig->statPrintfSwitch, STAT_OFF);
    g_hlcConfig->statPrintfSwitch = STAT_UP;

    HlcPrintfDelayStatInfoCallBack(NULL);
    HLCPrintfUbEventCallBack(NULL);
    DeleteTimerSafe(g_delayFd);
    DeleteTimerSafe(g_ubeventFd);
    EXPECT_EQ(GetActiveTimerNum(), timerNum);
    stub.reset(UnlockAndCloseFile);
    const char *fileBaseName = HLC_DELAY_FILE_BASE_NAME;
    FILE* filePtr = NULL;
    EXPECT_EQ(HlcPrintfDelayStatInfo(filePtr), HLC_ERR);
    OpenAndLockFile(fileBaseName, &filePtr, UNLOCK);
    UnlockAndCloseFile(&filePtr, LOCK);
}

/* ****************************************************************************
测试用例描述:验证HlcStatTimerCreate
预期结果:
1. 备份文件失败，返回错误
2. 定时器创建失败，返回错误
**************************************************************************** */
TEST_F(StatisticsTest, BACKUP_FILE_FAIL) {
    const char *fileBaseName = HLC_DELAY_FILE_BASE_NAME;
    Stub stub;
    stub.set(BackupStatFile, BackupStatFileMock);
    EXPECT_EQ(HlcStatTimerCreate(fileBaseName, HLC_STAT_FILE_EXTENSION), HLC_ERR);
    stub.reset(BackupStatFile);
}

TEST_F(StatisticsTest, TIMER_START_FAIL) {
    const char *delayBaseName = HLC_DELAY_FILE_BASE_NAME;
    const char *linkBaseName = HLC_LINK_FILE_BASE_NAME;
    const char *ubevnetBaseName = HLC_UB_EVENT_FILE_BASE_NAME;
    Stub stub;
    stub.set(TimerStart, TimerStartMock);
    EXPECT_EQ(HlcStatTimerCreate(delayBaseName, HLC_STAT_FILE_EXTENSION), HLC_ERR);
    EXPECT_EQ(HlcStatTimerCreate(linkBaseName, HLC_STAT_FILE_EXTENSION), HLC_ERR);
    EXPECT_EQ(HlcStatTimerCreate(ubevnetBaseName, HLC_STAT_FILE_EXTENSION), HLC_ERR);
    stub.reset(TimerStart);
}

TEST_F(StatisticsTest, HLC_FULL_DATA_PRINTF) {
    InitFdStats(0);
    for (uint32_t i = 0; i < 10000; i++) {
        uint64_t start = LatencyStart();
        LatencyEnd(0, TCP_RTT_LATENCY, start);
    }
    HlcPrintfLatencyFullData(TCP_RTT_LATENCY, 0, HLC_STATISTICS_PATH);
    DestroyFdStats(0);
}

int StatNotDirMock(const char *__restrict __file, struct stat *__restrict __buf)
{
    UNREFERENCE_PARAM(__file);
    UNREFERENCE_PARAM(__buf);
    errno = ENOENT;
    return -1;
}

TEST_F(StatisticsTest, BACKUP_STAT_FILE_EXIST) {
    Stub stub;
    stub.set(stat, StatNotDirMock);
    const char *fileBaseName = HLC_DELAY_FILE_BASE_NAME;
    RETURN_CODE ret = BackupStatFile(fileBaseName, HLC_STAT_FILE_EXTENSION);
    EXPECT_EQ(ret, HLC_OK);
    stub.reset(stat);
}

TEST_F(StatisticsTest, HLC_PRINTF_FULL_DATA_SNPRINTF_FAIL) {
    InitFdStats(0);
    for (uint32_t i = 0; i < 10000; i++) {
        uint64_t start = LatencyStart();
        LatencyEnd(0, TCP_RTT_LATENCY, start);
    }
    Stub stub;
    stub.set(snprintf_s, SnprintfMock);
    FILE *filePtr = NULL;
    OpenAndLockFile(HLC_DELAY_FILE_BASE_NAME, &filePtr, UNLOCK);
    EXPECT_EQ(HlcPrintfDelayStatInfo(filePtr), HLC_ERR);
    stub.reset(snprintf_s);
    DestroyFdStats(0);
}

TEST_F(StatisticsTest, UNLOCK_AND_CLOSE_FILE_NULLPTR) {
    FILE *filePtr = NULL;
    EXPECT_EQ(UnlockAndCloseFile(&filePtr, LOCK), HLC_OK);
}