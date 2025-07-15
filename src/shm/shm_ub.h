/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SHM_UB_H_
#define SHM_UB_H_

#include "shm_def.h"


RETURN_CODE UbShmLocalMalloc(SHM* shm);
RETURN_CODE UbShmLocalFree(const char* name);
RETURN_CODE UbShmRemoteMalloc(SHM* shm);
RETURN_CODE UbShmRemoteFree(const char* name);
#endif // SHM_UB_H_