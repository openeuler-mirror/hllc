/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Timer Manager实现
* Created: 2025/07/10
 */
#include <pthread.h>
#include <sched.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include "common.h"
#include "hlc_config.h"
#include "log.h"
#include "sock_unix.h"
#include "timer_utils.h"
#include "sock_dispatcher.h"
#include "udp_mcast.h"
#include "timer_mgr.h"

int32_t g_epollFd = -1;
atomic_uint g_totalTimerNum;
TimerFdCtx *g_timerFdCtxMap = NULL;
static pthread_t g_epollExecuteThread;
/* 记录 g_epollExecuteThread 的创建进程，用于 fork 后识别“继承自父进程的线程 ID” */
static pid_t g_epollExecuteThreadOwnerPid;
static int32_t g_timerModuleInitialized;
/* fork 后由 HlcForkChildHandler 设置，通知子进程在首次使用 timer 前重建 timer 模块
   （子进程只保留调用线程，HLC-TimerEpoll 线程已丢失，必须重新创建） */
static atomic_bool g_timerForkRebuild = ATOMIC_VAR_INIT(false);

char *GetTimerFdCtxStatFilePath(int timerFd)
{
    return g_timerFdCtxMap[timerFd].statFilePath;
}

static RETURN_CODE DeleteTimerInner(uint32_t fd)
{
    if (UNLIKELY(g_hlcConfig == NULL || fd >= g_hlcConfig->maxSystemFd)) {
        HLC_LOG_ERROR("Invalid param, fd = %u, which exceeds the limit of fd in global config.", fd);
        return HLC_ERR;
    }

    if (g_timerFdCtxMap == NULL) {
        HLC_LOG_WARN("The timer is not initialized.");
        return HLC_OK;
    }

    if (g_timerFdCtxMap[fd].status == TIMER_CONTEXT_NOT_USING) {
        HLC_LOG_WARN("The timer is not using, timerFd=%d", fd);
        return HLC_OK;
    }

    if (sys_epoll_ctl(g_epollFd, EPOLL_CTL_DEL, (int)fd, NULL) != 0) {
        HLC_LOG_ERROR("Failed to delete the timer fd=%d with errno=%d.", fd, errno);
    }

    CloseTimerFd(fd);
    atomic_fetch_sub(&g_totalTimerNum, 1);
    return HLC_OK;
}

static void InitTimerCpuSet(cpu_set_t *cpuset)
{
    if(cpuset == NULL) {
        return;
    }
    CPU_ZERO(cpuset);
    for (uint32_t i = 0; i < g_hlcConfig->timerCpuCores.arraySize; i++) {
        uint32_t core = g_hlcConfig->timerCpuCores.arrayList.intArray[i];
        if (core >= CPU_SETSIZE) {
            HLC_LOG_ERROR("Invalid timer cpu core %u, out of range [0, %d), ignored.",
                          core, CPU_SETSIZE);
            continue;
        }
        CPU_SET(core, cpuset);
    }
}

STATIC RETURN_CODE StartTimeEpoll(void)
{
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("Config Module is not initialized.");
        return HLC_ERR;
    }

    g_epollFd = sys_epoll_create1(0);
    if (UNLIKELY(g_epollFd == -1)) {
        HLC_LOG_ERROR("Failed to create epoll. errno=%d", errno);
        return HLC_ERR;
    }

    pthread_attr_t attr;
    int attrInitRet = pthread_attr_init(&attr);
    if (UNLIKELY(attrInitRet != 0)) {
        HLC_LOG_ERROR("Failed to init pthread attr, errno=%d.", attrInitRet);
        sys_close(g_epollFd);
        g_epollFd = -1;
        return HLC_ERR;
    }

    cpu_set_t cpuset;
    InitTimerCpuSet(&cpuset);

    int ret = pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Failed to set thread affinity when init. errno=%d", errno);
        goto ERR;
    }

    ret = pthread_create(&g_epollExecuteThread, &attr, TimerEpoll, NULL);
    if (UNLIKELY(ret != 0)) {
        HLC_LOG_ERROR("Failed to create thread err=%d", ret);
        if (ret == EINVAL) {
            HLC_LOG_ERROR("Wrong Attribute when create thread. Please check CPU affinity setting.");
        }
        goto ERR;
    }

    g_epollExecuteThreadOwnerPid = getpid();
    pthread_attr_destroy(&attr);
    return HLC_OK;

ERR:
    pthread_attr_destroy(&attr);
    sys_close(g_epollFd);
    g_epollFd = -1;
    return HLC_ERR;
}

static RETURN_CODE TimerSpinLocksInit(void)
{
    if (g_timerFdCtxMap == NULL) {
        HLC_LOG_ERROR("Timer module is not fully initialized.");
        return HLC_ERR;
    }
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("Config module is not initialized.");
        return HLC_ERR;
    }

    for (uint32_t fd = 0; fd < g_hlcConfig->maxSystemFd; fd++) {
        int ret = pthread_spin_init(&g_timerFdCtxMap[fd].spinLock, PTHREAD_PROCESS_PRIVATE);
        if (ret != EOK) {
            HLC_LOG_ERROR("Failed to initialize spin lock for fd(%d).", fd);
            for (uint32_t cleanupFd = 0; cleanupFd < fd; cleanupFd++) {
                (void)pthread_spin_destroy(&g_timerFdCtxMap[cleanupFd].spinLock);
            }
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

void PrintHeartbeatInfo(const char *fileName, const char *fmt, ...)
{
    if (UNLIKELY(fileName == NULL || fmt == NULL)) {
        HLC_LOG_ERROR("Hlc print heartbeat info failed, fileName=%s, fmt=%s.",
            fileName ? fileName : "(null)", fmt ? fmt : "(null)");
        return;
    }

    struct stat st;
    /* 使用 lstat 判断，避免目录被替换为符号链接后跟随到任意路径 */
    if (lstat(HLC_STATISTICS_PATH, &st) != 0 || !S_ISDIR(st.st_mode)) {
        if (mkdir(HLC_STATISTICS_PATH, HLC_STATISTICS_MODE) == -1) {
            if (errno != EEXIST) {
                HLC_LOG_ERROR("Failed to create directory path=%s, errno= %d", HLC_STATISTICS_PATH, errno);
                return;
            }
            /* EEXIST 后复核：必须是真实目录，软链接/普通文件一律拒绝 */
            if (lstat(HLC_STATISTICS_PATH, &st) != 0 || S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
                HLC_LOG_ERROR("Statistics path is not a real directory. path=%s, errno= %d",
                    HLC_STATISTICS_PATH, errno);
                return;
            }
        }
    }

    va_list args;
    va_start(args, fmt);
    char buf[LOG_MAX_LENGTH] = {0};
    int ret = vsnprintf_s(buf, LOG_MAX_LENGTH, (LOG_MAX_LENGTH - 1), fmt, args);
    va_end(args);
    if (UNLIKELY(ret < 0)) {
        HLC_LOG_ERROR("Hlc print heartbeat info failed, ret=%d.", ret);
        return;
    }

    // 获取一个时间戳
    char timeStr[MAX_TIME_STRING_SIZE] = {0};
    if (HlcGetTimeStr(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S") == NULL) {
        HLC_LOG_ERROR("Failed to get time string.");
        return;
    }

    FILE* fp = fopen(fileName, "a+");
    if (fp == NULL) {
        HLC_LOG_ERROR("Failed to open file %s.", fileName);
        return;
    }

    if (fprintf(fp, "[%s]%s\n", timeStr, buf) < 0) {
        HLC_LOG_ERROR("Failed to write to heartbeat statistic filed.");
    }
    (void)fclose(fp);
}

STATIC RETURN_CODE ExecuteCallback(int32_t timerFd)
{
    pthread_attr_t attr;
    int attrInitRet = pthread_attr_init(&attr);
    if (UNLIKELY(attrInitRet != 0)) {
        HLC_LOG_ERROR("Failed to init pthread attr while executing callback. errno=%d", attrInitRet);
        return HLC_ERR;
    }
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
        /* 将配置文件中的timer核心赋值到set中 */
    for (uint32_t i = 0; i < g_hlcConfig->timerCpuCores.arraySize; i++) {
        uint32_t core = g_hlcConfig->timerCpuCores.arrayList.intArray[i];
        if (core >= CPU_SETSIZE) {
            HLC_LOG_ERROR("Invalid timer cpu core %u, out of range [0, %d), ignored.", core, CPU_SETSIZE);
            continue;
        }
        CPU_SET(core, &cpuset);
    }

    error_t err = pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset);
    if (err != 0) {
        HLC_LOG_ERROR("Failed to set thread affinity when executing callback. errno=%d", err);
    }
    err = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (err != 0) {
        HLC_LOG_ERROR("Failed to set thread detach status when executing callback");
    }

    if (g_timerFdCtxMap[timerFd].type == HLC_HEARTBEAT_TIMER) {
        PrintHeartbeatInfo(g_timerFdCtxMap[timerFd].statFilePath,
            "Hlc heartbeat, timer is ready. timerFd=%d", timerFd);
    }

    pthread_t cbThread;
    err = pthread_create(&cbThread, &attr, UnifiedCallback, (void *)(&g_timerFdCtxMap[timerFd]));
    if (err != 0) {
        pthread_attr_destroy(&attr);
        HLC_LOG_ERROR("Failed to create thread while executing callback due to errno=%d.", err);
        if (err == EINVAL) {
            HLC_LOG_ERROR("Wrong Attribute when create thread. Please check CPU affinity setting.");
        }
        return HLC_ERR;
    }
    if (g_timerFdCtxMap[timerFd].type == HLC_HEARTBEAT_TIMER) {
        PrintHeartbeatInfo(g_timerFdCtxMap[timerFd].statFilePath,
            "[tid=%lu] Hlc heartbeat, create timer pthread sucess, timerFd=%d", cbThread, timerFd);
    }
    pthread_attr_destroy(&attr);
    return HLC_OK;
}

static RETURN_CODE TimerCtxMapCompletion(void)
{
    errno_t err = memset_s(g_timerFdCtxMap, sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd, 0,
        sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd);
    if (UNLIKELY(err != EOK)) {
        HLC_LOG_ERROR("Failed to memset status map. errno=%d", err);
        return HLC_ERR;
    }

    RETURN_CODE ret = TimerSpinLocksInit();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to init spin locks for timer module.");
        return HLC_ERR;
    }
    return HLC_OK;
}

RETURN_CODE TimerInit(void)
{
    if (g_timerModuleInitialized > 0) {
        return HLC_OK;
    }

    atomic_init(&g_totalTimerNum, 0);

    if (g_timerFdCtxMap == NULL) {
        g_timerFdCtxMap = (TimerFdCtx *)malloc(sizeof(TimerFdCtx) * g_hlcConfig->maxSystemFd);
        if (UNLIKELY(!g_timerFdCtxMap)) {
            HLC_LOG_ERROR("Fail to malloc space for timer modules. errno=%d", errno);
            return HLC_ERR;
        }

        RETURN_CODE ret = TimerCtxMapCompletion();
        if (ret != HLC_OK) {
            HLC_LOG_ERROR("Failed to init main data structure of Time Module. ret=%d.", ret);
            /* 因为初始值有问题，所以需要free此变量，使下次TimerInit可以正常运行 */
            free(g_timerFdCtxMap);
            g_timerFdCtxMap = NULL;
            return HLC_ERR;
        }
    }

    RETURN_CODE ret = StartTimeEpoll();
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to start Timer Epoll. ret=%d", ret);
        if (LIKELY(g_timerFdCtxMap != NULL)) {
            FREE_PTR(g_timerFdCtxMap);
        }
        return HLC_ERR;
    }
    g_timerModuleInitialized = 1;

    HLC_LOG_INFO("Init timer module success.");
    return HLC_OK;
}

/* atfork child handler 中调用：仅置标志，实际重建推迟到安全上下文（TimerStart 入口）执行 */
void TimerNotifyForkChild(void)
{
    atomic_store_explicit(&g_timerForkRebuild, true, memory_order_release);
}

static void TimerSpinLocksResetAfterFork(void)
{
    if (g_timerFdCtxMap == NULL || g_hlcConfig == NULL) {
        return;
    }
    /* 子进程单线程，不存在并发持有者；直接重新初始化即可丢弃父进程遗留的锁状态。 */
    for (uint32_t fd = 0; fd < g_hlcConfig->maxSystemFd; fd++) {
        (void)pthread_spin_init(&g_timerFdCtxMap[fd].spinLock, PTHREAD_PROCESS_PRIVATE);
    }
}

/* 在子进程中重建 timer 模块（懒执行，首次 TimerStart 触发）：
   1. 回收继承自父进程的 timer fd 并释放其回调参数，避免子进程 fd/内存泄漏；
   2. 重新初始化全部 timer 上下文与 spin lock（fork 时其他线程可能正持有 spin lock，
      而子进程只保留调用线程，必须重置否则后续会永久死锁）；
   3. 关闭继承自父进程的旧 epoll 实例，创建全新的 epoll 与 HLC-TimerEpoll 线程；
   4. 清理依赖 timer 的模块状态（如 UDP 组播 map 定时器），便于其后续按需重建。
   父进程不受影响（fork 后 fd 各自持有独立引用）。 */
RETURN_CODE TimerReinitAfterFork(void)
{
    if (UNLIKELY(g_hlcConfig == NULL)) {
        HLC_LOG_ERROR("Failed to reinit timer after fork, config module is not initialized.");
        return HLC_ERR;
    }

    if (g_timerFdCtxMap != NULL) {
        /* 子进程只剩当前线程：父进程其它线程在 fork 瞬间可能持有 spinLock，
         * 先统一重置，避免 CloseTimerFd/freeFn 复用 timer API 时永久阻塞。 */
        TimerSpinLocksResetAfterFork();
        for (uint32_t fd = 0; fd < g_hlcConfig->maxSystemFd; fd++) {
            if (g_timerFdCtxMap[fd].status != TIMER_CONTEXT_NOT_USING) {
                CloseTimerFd(fd);
            }
        }
        RETURN_CODE ret = TimerCtxMapCompletion();
        if (UNLIKELY(ret != HLC_OK)) {
            HLC_LOG_ERROR("Failed to reset timer ctx map after fork. ret=%d.", ret);
            return HLC_ERR;
        }
    }

    if (UNLIKELY(g_epollFd != -1)) {
        /* 仅关闭子进程持有的引用，不影响父进程继续使用该 epoll 实例 */
        (void)sys_close(g_epollFd);
        g_epollFd = -1;
    }
    g_totalTimerNum = 0;
    g_timerModuleInitialized = 0;

    RETURN_CODE ret = StartTimeEpoll();
    if (UNLIKELY(ret != HLC_OK)) {
        HLC_LOG_ERROR("Failed to start timer epoll after fork. ret=%d.", ret);
        return HLC_ERR;
    }
    g_timerModuleInitialized = 1;
    ResetMulticastMapTimerState();
    HLC_LOG_INFO("Reinit timer module after fork success.");
    return HLC_OK;
}

void *UnifiedCallback(void *args)
{
    pthread_setname_np(pthread_self(), "HLC-UnifiedCallback");
    TimerFdCtx *ctx = (TimerFdCtx *)args;
    if (pthread_spin_trylock(&ctx->spinLock) == 0) {
        if (ctx->status == TIMER_CONTEXT_NOT_USING) {
            pthread_spin_unlock(&ctx->spinLock);
            return NULL;
        }
        ctx->status = TIMER_CONTEXT_CALLBACK_ONGOING;
        ctx->cb(ctx->args);
        if (ctx->periodical != 1) {
            DeleteTimerInner((uint32_t)ctx->fd);
        }
        pthread_spin_unlock(&ctx->spinLock);
    } else {
        HLC_LOG_WARN_LIMIT("The context status is %d.", ctx->status);
        return NULL;
    }
    return NULL;
}

void *TimerEpoll(void *args)
{
    UNREFERENCE_PARAM(args);
    pthread_setname_np(pthread_self(), "HLC-TimerEpoll");
    struct epoll_event readyEvents[MAX_TIMER];
    while (1) {
        if (g_timerModuleInitialized <= 0) {
            HLC_LOG_ERROR("The Timer module is not initialized.");
            break;
        }
        
        int32_t readyNum = sys_epoll_wait(g_epollFd, readyEvents, MAX_TIMER, TIMER_EPOLL_WAIT_TIMEOUT);
        if (UNLIKELY(readyNum == -1)) {
            error_t err = errno;
            if (err == EINTR) {
                HLC_LOG_WARN_LIMIT("Epoll wait was interrupted. errno=%d.", err);
                continue;
            } else if (err == EBADF) {
                /* 防止timer module 被destroyed 后（g_epollFd = -1), 该方法无法正确回收退出 */
                HLC_LOG_WARN("The Timer module is destroyed.");
                break;
            }
            HLC_LOG_ERROR("Epoll wait internal error. errno=%d.", err);
            break;
        }

        for (int32_t i = 0; i < readyNum; i++) {
            struct epoll_event *event = &readyEvents[i];
            int32_t timerFd = event->data.fd;
            uint64_t exp = 0;
            if (sys_read(timerFd, &exp, sizeof(exp)) < 0) {
                HLC_LOG_ERROR("Failed to read timerfd=%d. errno=%d", timerFd, errno);
                continue;
            }
            if (TimerFdCtxValidate((uint32_t)timerFd) != HLC_OK) {
                HLC_LOG_ERROR("Timer ctx is not valid=%d", timerFd);
                continue;
            }

            RETURN_CODE ret = ExecuteCallback(timerFd);
            if (ret != HLC_OK) {
                HLC_LOG_ERROR("Failed execute callback ret=%d.", ret);
                DeleteTimerSafe((uint32_t)timerFd);
                continue;
            }
        }
    }
    return NULL;
}

void DeleteTimerSafe(uint32_t fd)
{
    if (g_timerFdCtxMap == NULL) {
        HLC_LOG_WARN("The timer is not initialized.");
        return;
    }

    if (g_hlcConfig == NULL || fd >= g_hlcConfig->maxSystemFd) {
        HLC_LOG_ERROR("Delete Timer fd failed. Invalid fd=%d exceeds the maximum range.", fd);
        return;
    }

    if (pthread_spin_lock(&g_timerFdCtxMap[fd].spinLock) != 0) {
        HLC_LOG_ERROR("Failed to lock while deleting timer(%d). errno=%d", fd, errno);
        return;
    }

    if (g_timerFdCtxMap[fd].status == TIMER_CONTEXT_NOT_USING) {
        HLC_LOG_WARN("The timer is not using, timerFd=%d", fd);
        pthread_spin_unlock(&g_timerFdCtxMap[fd].spinLock);
        return;
    }

    if (sys_epoll_ctl(g_epollFd, EPOLL_CTL_DEL, (int)fd, NULL) != 0) {
        HLC_LOG_ERROR("Failed to delete the timer fd=%d with errno=%d.", fd, errno);
    }

    CloseTimerFd(fd);
    atomic_fetch_sub(&g_totalTimerNum, 1);

    pthread_spin_unlock(&g_timerFdCtxMap[fd].spinLock);
}

void DeleteTimer(uint32_t fd)
{
    if (fd >= g_hlcConfig->maxSystemFd) {
        HLC_LOG_WARN("The timer fd=%d is invalid.", fd);
        return;
    }

    if (g_timerFdCtxMap == NULL) {
        HLC_LOG_WARN("The timer is not initialized.");
        return;
    }

    g_timerFdCtxMap[fd].periodical = 0;
}

void *UbrTrxHBCallback(void *args);

static int CreateTimerFd(void)
{
    int timerFd = timerfd_create(CLOCK_MONOTONIC, 0);
    if (UNLIKELY(timerFd >= (int)g_hlcConfig->maxSystemFd || timerFd == -1)) {
        if (timerFd == -1) {
            HLC_LOG_ERROR("Failed to create timerfd. errno=%d", errno);
        } else {
            HLC_LOG_ERROR("Reject timerfd=%d, exceeds maxSystemFd=%d.",
                          timerFd, (int)g_hlcConfig->maxSystemFd);
        }
        if (timerFd != -1) {
            (void)sys_close(timerFd);
        }
        return -1;
    }
    return timerFd;
}

static void InitTimerFdContext(int timerFd, void *(*cb)(void *), void *args,
                               void (*freeFn)(void *), const struct itimerspec *time)
{
    g_timerFdCtxMap[timerFd].status = TIMER_CONTEXT_EPOLL_WAITING;
    g_timerFdCtxMap[timerFd].cb = cb;
    g_timerFdCtxMap[timerFd].args = args;
    g_timerFdCtxMap[timerFd].fd = (uint32_t)timerFd;
    g_timerFdCtxMap[timerFd].freeFn = freeFn;
    if (cb == UbrTrxHBCallback) {
        g_timerFdCtxMap[timerFd].type = HLC_HEARTBEAT_TIMER;
    } else {
        g_timerFdCtxMap[timerFd].type = HLC_DEFAULT_TIMER;
    }
    if (LIKELY(time->it_interval.tv_sec > 0 || time->it_interval.tv_nsec > 0)) {
        g_timerFdCtxMap[timerFd].periodical = 1;
    }
}

int32_t TimerStart(const struct itimerspec *time, void *(*cb)(void *), void *args,
                   void (*freeFn)(void *))
{
    /* 失败时一律不释放 args：调用方（如 udp_mcast）在失败分支自己负责释放，
     * 这里再 free 会与调用方构成 double free。freeFn 只在定时器成功注册、
     * 后续 DeleteTimerSafe/CloseTimerFd 时由本模块调用。 */
    /* 子进程首次注册 timer 前，先重建 timer 模块（fork 后 HLC-TimerEpoll 线程已丢失） */
    if (UNLIKELY(atomic_exchange_explicit(&g_timerForkRebuild, false, memory_order_acq_rel))) {
        RETURN_CODE reinitRet = TimerReinitAfterFork();
        if (UNLIKELY(reinitRet != HLC_OK)) {
            atomic_store_explicit(&g_timerForkRebuild, true, memory_order_release);
            HLC_LOG_ERROR("Failed to reinit timer after fork. ret=%d", reinitRet);
            return -1;
        }
    }

    if (g_epollFd == -1) {
        HLC_LOG_ERROR("Timer epoll encountered internal error.");
        return -1;
    }

    int timerFd = CreateTimerFd();
    if (timerFd == -1) {
        return -1;
    }

    InitTimerFdContext(timerFd, cb, args, freeFn, time);

    struct epoll_event event = {
        .events = EPOLLIN,
        .data = {.fd = timerFd}
    };

    if (UNLIKELY(sys_epoll_ctl(g_epollFd, EPOLL_CTL_ADD, timerFd, &event) != 0)) {
        /* 注册失败，args 归调用方负责，先摘掉 freeFn 避免 CloseTimerFd 代为释放 */
        g_timerFdCtxMap[timerFd].freeFn = NULL;
        CloseTimerFd((uint32_t)timerFd);
        HLC_LOG_ERROR("Failed to add event to epoll. errno=%d", errno);
        return -1;
    }

    atomic_fetch_add(&g_totalTimerNum, 1);

    if (UNLIKELY(timerfd_settime(timerFd, 0, time, NULL) != 0)) {
        if (sys_epoll_ctl(g_epollFd, EPOLL_CTL_DEL, timerFd, NULL) != 0) {
            HLC_LOG_ERROR("Failed to delete the timer fd=%d with errno=%d.", timerFd, errno);
        }
        g_timerFdCtxMap[timerFd].freeFn = NULL;
        CloseTimerFd((uint32_t)timerFd);
        atomic_fetch_sub(&g_totalTimerNum, 1);
        HLC_LOG_ERROR("Failed to set timer");
        return -1;
    }

    return timerFd;
}

uint32_t GetActiveTimerNum(void)
{
    return atomic_load(&g_totalTimerNum);
}

void CloseTimerFd(uint32_t fd)
{
    if (UNLIKELY(g_hlcConfig == NULL || fd >= g_hlcConfig->maxSystemFd)) {
        HLC_LOG_ERROR("Invalid param, fd = %u, which exceeds the limit of fd in global config.", fd);
        return;
    }

    if (g_timerFdCtxMap[fd].freeFn != NULL) {
        g_timerFdCtxMap[fd].freeFn(g_timerFdCtxMap[fd].args);
    }
    g_timerFdCtxMap[fd].cb = NULL;
    g_timerFdCtxMap[fd].args = NULL;
    g_timerFdCtxMap[fd].status = TIMER_CONTEXT_NOT_USING;
    g_timerFdCtxMap[fd].fd = 0;
    g_timerFdCtxMap[fd].periodical = 0;
    if (sys_close((int)fd) != 0) {
        HLC_LOG_ERROR("Failed to close timer fd=%d, errno=%d.", fd, errno);
        return;
    }
}

void TimerModuleDestroy(void)
{
    uint32_t maxFd = g_hlcConfig->maxSystemFd;
    /* 先置停止标志，使 epoll 线程在处理完当前事件后退出，销毁期间不再派发新的回调 */
    g_timerModuleInitialized = 0;

    if (g_timerFdCtxMap) {
        for (uint32_t fd = 0; fd < maxFd; fd++) {
            if (g_timerFdCtxMap[fd].status != TIMER_CONTEXT_NOT_USING) {
                DeleteTimerSafe(fd);
            }
        }
    }

    /* 关闭 epoll fd 唤醒阻塞在 epoll_wait 上的线程(返回 EBADF 后退出)，避免 join 悬挂 */
    if (g_epollFd != -1) {
        (void)sys_close(g_epollFd);
        g_epollFd = -1;
    }
    g_totalTimerNum = 0;

    /* fork 后子进程只保留调用线程，g_epollExecuteThread 仍是父进程的线程 ID，子进程内没有
     * 对应线程会退出并清零，join 会永久等待。仅当线程由当前进程创建时才 join；否则直接丢弃
     * 继承的线程 ID（其 epoll fd 已在上面关闭，不影响父进程）。 */
    if (g_epollExecuteThreadOwnerPid != getpid()) {
        HLC_LOG_INFO("Skip joining timer thread inherited from parent pid=%d, current pid=%d.",
            (int)g_epollExecuteThreadOwnerPid, (int)getpid());
        g_epollExecuteThread = 0;
        g_epollExecuteThreadOwnerPid = 0;
        return;
    }

    int32_t ret = pthread_join(g_epollExecuteThread, NULL);
    if (ret != EOK) {
        HLC_LOG_ERROR("Failed to join pthread, during destroying timer module. ret=%d.", ret);
        return;
    }
    g_epollExecuteThreadOwnerPid = 0;
}

RETURN_CODE TimerFdCtxValidate(uint32_t fd)
{
    if (fd >= g_hlcConfig->maxSystemFd) {
        HLC_LOG_ERROR("TimerFd=%d is out of range=%d.", fd, g_hlcConfig->maxSystemFd);
        return HLC_ERR;
    }
    if (g_timerFdCtxMap[fd].status == TIMER_CONTEXT_NOT_USING) {
        HLC_LOG_ERROR("TimerFd=%d has wrong status=%d.", fd, g_timerFdCtxMap[fd].status);
        return HLC_ERR;
    }
    if (g_timerFdCtxMap[fd].cb == NULL) {
        HLC_LOG_ERROR("The callback is not set.");
        return HLC_ERR;
    }

    return HLC_OK;
}
