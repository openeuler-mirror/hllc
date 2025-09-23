/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/


#ifndef SHM_IPC_H_
#define SHM_IPC_H_

#include "shm_def.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SHM_IPC_NAME_PREFIX "HLC_"
#define SHM_IPC_NAME_PREFIX_LEN 4
#define SHM_IPC_BUFF_LEN (SHM_IPC_NAME_PREFIX_LEN + SHM_MAX_NAME_BUFF_LEN)
#define SHM_IPC_MODE 0666

RETURN_CODE IpcShmLocalMalloc(SHM *shm);
RETURN_CODE IpcShmLocalFree(SHM *shm);
RETURN_CODE IpcShmRemoteMalloc(SHM *shm);
RETURN_CODE IpcShmRemoteFree(SHM *shm);
RETURN_CODE IpcShmLocalMmap(SHM *shm, int prot);
#ifdef __cplusplus
}
#endif
#endif // SHM_IPC_H_