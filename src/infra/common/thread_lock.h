/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#ifndef THREAD_LOCK_H_
#define THREAD_LOCK_H_

#include <unistd.h>
#include <stdlib.h>
#include <pthread.h>
#include "common.h"
#include "log.h"

#ifdef __cplusplus
extern "C" {
#endif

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

#ifdef __cplusplus
}
#endif
#endif  // THREAD_LOCK_H_