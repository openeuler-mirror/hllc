/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/


#ifndef SHM_IPC_H_
#define SHM_IPC_H_

#include "shm_def.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SHM_IPC_MODE 0640  // 仅属主可读写，同组只读，收紧权限避免全局可写

RETURN_CODE IpcShmLocalMalloc(SHM *shm);
RETURN_CODE IpcShmMunmap(SHM *shm);
RETURN_CODE IpcShmFree(SHM *shm);
RETURN_CODE IpcShmLocalFree(SHM *shm);
RETURN_CODE IpcShmRemoteMalloc(SHM *shm);
RETURN_CODE IpcShmRemoteFree(SHM *shm);
RETURN_CODE IpcShmLocalMmap(SHM *shm, int prot);
#ifdef __cplusplus
}
#endif
#endif // SHM_IPC_H_