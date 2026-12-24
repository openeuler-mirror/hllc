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
#ifndef THREAD_LOCK_H_
#define THREAD_LOCK_H_

#include <unistd.h>
#include <stdlib.h>
#include <fcntl.h>
#include <semaphore.h>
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

static inline void UnlockSpinLock(pthread_spinlock_t **spinLock)
{
    if (LIKELY(spinLock != NULL && *spinLock != NULL)) {
        pthread_spin_unlock(*spinLock);
    } else {
        HLC_LOG_ERROR("Invalid input for spinLock.");
    }
}

#define SPIN_LOCK_GUARD(spinLockPtr)                                               \
    pthread_spinlock_t *__attribute__((cleanup(UnlockSpinLock))) _spinLockPtr = ({ \
        pthread_spin_lock(&(spinLockPtr));                                         \
        &(spinLockPtr);                                                            \
    })

#ifdef __cplusplus
}
#endif
#endif  // THREAD_LOCK_H_