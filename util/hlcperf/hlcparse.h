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

#ifndef HLC_PARSE_H_
#define HLC_PARSE_H_

#include <stdint.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <hlc_config.h>
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name;
    void (*func)(int, char *[]);
    const char *help;
} Command;

typedef enum {
    SEND,
    RECV,
    RTTC,
    RTTS,
    WRITEV,
    READV,
    RTTCV,
    RTTSV,
    RTTCS,
    RTTSS,
    READ,
    WRITE,
    DUP,
} DATA_OPERATION;

typedef enum {
    MUXER_NONE = 0,
    MUXER_SELECT = 1,
    MUXER_EPOLL = 2,
    MUXER_EPOLL1 = 3,
    MUXER_EPOLL_PWAIT = 4,
} MUXER_MODE;

typedef enum {
    MUXER_TGR_LT = 0,
    MUXER_TGR_ET = 1,
} MUXER_TGR_MODE;

typedef enum {
    DATA_CHECK_OFF = 0,
    DATA_CHECK_ON = 1,
} DataCheckSwitch;

#define MAIN_READ 0
#define MUXER_READ 1

#define MIN_IP_PORT_LENGTH 32
#define MAX_IP_LENGTH 16
#define MAX_PORT_LENGTH 6
#define SEC_TO_MICROSEC 1000000
#define SEC_TO_NANOSEC 1000000000
#define ARGS_NUM_2 2
#define ARGS_NUM_3 3
#define ARGS_NUM_4 4
#define ARGS_NUM_5 5
#define ARGS_NUM_6 6

#define MAX_ARGS 10
#define MAX_FD 1024
#define PARAM_MAX_LENGTH 32

/**
 * @brief 严格解析整数字符串,替代atoi,规避溢出UB与静默转换错误
 */
static inline RETURN_CODE StrToInt(const char *str, int *out)
{
    if (str == NULL) {
        return HLC_ERR;
    }
    char *endptr = NULL;
    long value = strtol(str, &endptr, 10);
    if (endptr == str || *endptr != '\0' || value < INT32_MIN || value > INT32_MAX) {
        return HLC_ERR;
    }
    *out = (int)value;
    return HLC_OK;
}

void PrintHelp(void);
int CheckIpport(const char *name, char *ip, uint16_t *port, int isCheckUbr, SOCKET_TYPE type);
int CheckArgc(int argc, int expect);
void AttachUbrCommand(Command **out);
void AttachTcpCommand(Command **out);
void AttachUdpCommand(Command **out);
int ParseArgument(int argc, char *argv[]);
int ParseInput(char *input);
void TcpCommFdProcess(char *input);
void UdpCommFdProcess(char *input);
int CheckSelectParams(int argc, char *argv[]);
int CheckEpollParams(int argc, char *argv[]);
int CheckEpoll1Params(int argc, char *argv[]);
int CheckEpollPwaitParams(int argc, char *argv[]);
void ExcuteGetShmAddr(int argc, char *argv[]);
RETURN_CODE DataCheckWithFd(int fd, uint8_t *sntf, ssize_t sntlen, uint8_t *rcvf, ssize_t rcvlen);

extern DataCheckSwitch g_dataCheckSwitch;
extern Command *g_commands;
extern atomic_int g_readlineType;
extern MUXER_MODE g_muxerMode;
extern int g_muxerTimeout;
extern MUXER_TGR_MODE g_muxerTrgMode;
extern int g_epfd;

typedef struct {
    AtomicInt tokens;
    int capacity;
    pthread_attr_t attr;
    pthread_t tid;
    uint64_t fillInterval;
    int intervalAddN;
    volatile bool isRunning;
} TokenBucket;
#define TOKEN_BUCKET_FILL_INTERVAL_THRESHOLD 10000UL // 10ms
#define TOKEN_BUCKET_CAPACITY_MAX 100000000           // IOPS/capacity 上限，防止乘法回绕与忙等

/**
 * @brief 令牌桶初始化
 *
 * @param tb 令牌桶数据结构
 * @param capacity 表示令牌上限，即IOPS(capacity>=0), capacity为0时生产、消费令牌动作均停止
 * @param cores 线程绑定的核心，coreArrayConfig->arrayList为空时不设置,coreArrayConfig.arraySize，为0时不设置
 * @return RETURN_CODE 返回值HLC_OK成功，HLC_ERROR失败
 */
RETURN_CODE TokenBucketInit(TokenBucket *tb, int capacity, ArrayConfig *coreArrayConfig);
/**
 * @brief 销毁令牌桶内部资源，仅用于TokenBucketInit初始化成功后的tb指针
 *
 * @param tb 令牌桶数据结构指针
 */
void TokenBucketDestroy(TokenBucket *tb);
/**
 * @brief 令牌桶获取令牌
 *
 * @param tb 令牌桶数据结构指针
 */
void TokenBucketGetToken(TokenBucket *tb);

#ifdef __cplusplus
}
#endif
#endif
