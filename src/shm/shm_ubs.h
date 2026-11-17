/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SHM_UBS_H_
#define SHM_UBS_H_

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum TagUbsLogLevel {
    UBSM_LOG_DEBUG_LEVEL = 0,
    UBSM_LOG_INFO_LEVEL = 1,
    UBSM_LOG_WARN_LEVEL = 2,
    UBSM_LOG_ERROR_LEVEL = 3,
    UBSM_LOG_CLOSED_LEVEL = 4
} UbsLogLevel;

RETURN_CODE UbsShmLocalMalloc(SHM *shm);
RETURN_CODE UbsShmMunmap(SHM *shm);
RETURN_CODE UbsShmFree(SHM *shm);
RETURN_CODE UbsShmLocalFree(SHM *shm);
RETURN_CODE UbsShmRemoteMalloc(SHM *shm);
RETURN_CODE UbsShmRemoteFree(SHM *shm);
RETURN_CODE UbsShmInit(void);
RETURN_CODE UbsShmFini(void);
bool UbsShmReadyGuard(void);
RETURN_CODE UbsShmLocalMmap(SHM *shm, int prot);
void UbsMemLoggerPrint(int level, const char *msg);
RETURN_CODE UbsMemForkPrepare(void);
RETURN_CODE UbsMemForkParent(void);
RETURN_CODE UbsMemForkChild(void);
RETURN_CODE UbsMemForkChildKeep(void);
void ShmUbsResetLockAfterFork(void);
RETURN_CODE UbsRemapMulticastInheritedShm(void);

void *UbsShmCallback(void* args);
RETURN_CODE UbsShmAddTimer(ShmList *shmList);
RETURN_CODE InitShmTimer(ShmList **shmList);
void UbsShmReinitAfterFork(void);
RETURN_CODE DestroyShmTimer(ShmList *shmList);
RETURN_CODE AddShmToList(ShmList *shmList, SHM *shm);
RETURN_CODE IsExistInShmList(ShmList *shmList, const SHM *shm);
#ifdef __cplusplus
}
#endif
#endif // SHM_UBS_H_