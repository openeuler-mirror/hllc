/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#ifndef COMMON_H_
#define COMMON_H_
#include <unistd.h>
#include <stdlib.h>
#include <pthread.h>
#include "log.h"

#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

#ifndef UNREFERENCE_PARAM
#define UNREFERENCE_PARAM(x) ((void)(x))
#endif

#define MAX_FD 1024

#define FREE_PTR(ptr) \
    do {              \
        if ((ptr) != NULL) { \
            free(ptr);    \
            (ptr) = NULL; \
        }             \
    } while (0)

static inline void UnlockMutex(pthread_mutex_t **mtx)
{
    if (LIKELY(mtx != NULL && *mtx != NULL)) {
        pthread_mutex_unlock(*mtx);
    } else {
        HLC_LOG_ERROR("Invalid input for mtx.");
    }
}

#define LOCK_GUARD(mtxPtr)                                              \
    pthread_mutex_t *__attribute__((cleanup(UnlockMutex))) _mtxPtr = ({ \
        pthread_mutex_lock(&(mtxPtr));                                  \
        &(mtxPtr);                                                      \
    })

typedef enum {
    HLC_OK = 0,
    HLC_ERR = -1,
    HLC_RETRY = -2,

    // SHM模块
    SHM_ERR = -100,
    SHM_ERR_INPUT_INVALID = -101,
    SHM_ERR_EXIST = -102,  // 从-100开始
} RETURN_CODE;

#endif  // COMMON_H_