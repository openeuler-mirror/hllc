/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/


#ifndef SHM_IPC_H_
#define SHM_IPC_H_

#include "shm_def.h"


RETURN_CODE IpcShmLocalMalloc(SHM* shm);
RETURN_CODE IpcShmLocalFree(const char* name);
RETURN_CODE IpcShmRemoteMalloc(SHM* shm);
RETURN_CODE IpcShmRemoteFree(const char* name);
#endif // SHM_IPC_H_