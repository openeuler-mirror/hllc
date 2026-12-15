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

// shm 存活状态（基于 ubs_mem_shm_get 的 mem_stage 字段判定）
typedef enum {
    UBS_SHM_LIVE = 0,        // mem_stage==3(EXIST) 或 mem_size!=0
    UBS_SHM_DEAD = 1,        // mem_stage==0(NOT_EXIST) 且 mem_size==0
    UBS_SHM_UNKNOWN = 2      // 查询失败 / 接口不可用，调用方不应据此做清理
} UbsShmLiveness;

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
UbsShmLiveness UbsShmLivenessProbe(const char *shmName);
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