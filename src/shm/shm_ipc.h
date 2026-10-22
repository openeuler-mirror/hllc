/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/


#ifndef SHM_IPC_H_
#define SHM_IPC_H_

#include "shm_def.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SHM_IPC_MODE 0600 /* 收紧共享内存权限，仅创建者（同 uid 对端）可读写，防第三方进程打开伪造/接管 */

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