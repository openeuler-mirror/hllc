/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SHM_UB_H_
#define SHM_UB_H_

#include "shm_def.h"

#ifdef __cplusplus
extern "C" {
#endif

RETURN_CODE UbShmLocalMalloc(SHM *shm);
RETURN_CODE UbShmLocalFree(SHM *shm);
RETURN_CODE UbShmRemoteMalloc(SHM *shm);
RETURN_CODE UbShmRemoteFree(SHM *shm);
#ifdef __cplusplus
}
#endif
#endif // SHM_UB_H_