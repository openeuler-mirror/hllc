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

static inline void UnlockRWLock(pthread_rwlock_t **rwLock)
{
    if (LIKELY(rwLock != NULL && *rwLock != NULL)) {
        pthread_rwlock_unlock(*rwLock);
    } else {
        HLC_LOG_ERROR("Invalid input for rwLock.");
    }
}

#define R_LOCK_GUARD(readLockPtr)                                               \
    pthread_rwlock_t *__attribute__((cleanup(UnlockRWLock))) _readLockPtr = ({ \
        pthread_rwlock_rdlock(&(readLockPtr));                                         \
        &(readLockPtr);                                                            \
    })

#define W_LOCK_GUARD(writeLockPtr)                                               \
    pthread_rwlock_t *__attribute__((cleanup(UnlockRWLock))) _writeLockPtr = ({ \
        pthread_rwlock_wrlock(&(writeLockPtr));                                         \
        &(writeLockPtr);                                                            \
    })

#ifdef __cplusplus
}
#endif
#endif  // THREAD_LOCK_H_