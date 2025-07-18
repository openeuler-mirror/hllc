/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#ifndef COMMON_H_
#define COMMON_H_
#include <unistd.h>
#include <pthread.h>

#define LIKELY(x)       __builtin_expect(!!(x), 1)
#define UNLIKELY(x)     __builtin_expect(!!(x), 0)

#ifndef UNREFERENCE_PARAM
#define UNREFERENCE_PARAM(x) ((void)(x))
#endif

#define MAX_FD 1024

typedef enum {
    HLC_OK = 0,
    HLC_ERR = 1,

    // SHM模块
    SHM_ERR = 100,
    SHM_ERR_INPUT_INVALID = 101,
    SHM_ERR_EXIST = 102, // 从100开始
} RETURN_CODE;

#endif  // COMMON_H_