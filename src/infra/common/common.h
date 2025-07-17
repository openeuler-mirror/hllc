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

typedef enum {
    HLC_OK = 0,
    HLC_ERR = 1,
} RETURN_CODE;

#endif  // COMMON_H_