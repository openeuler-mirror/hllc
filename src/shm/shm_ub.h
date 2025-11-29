/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SHM_UB_H_
#define SHM_UB_H_

#include "shm_def.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MEM_FLAG_NONCACHE  0x2UL // NC模式
#define MEM_FLAG_WR_DELAY_COMP 0x4UL // 接力模式
#define MEM_FLAG_ONLY_IMPORT_NONCACHE 0x8UL // 证券场景的NC模式

RETURN_CODE UbShmLocalMalloc(SHM *shm);
RETURN_CODE UbShmMunmap(SHM *shm);
RETURN_CODE UbShmFree(SHM *shm);
RETURN_CODE UbShmLocalFree(SHM *shm);
RETURN_CODE UbShmRemoteMalloc(SHM *shm);
RETURN_CODE UbShmRemoteFree(SHM *shm);
RETURN_CODE UbShmLocalMmap(SHM *shm, int prot);
RETURN_CODE UbShmInterfacesLoad(void);
#ifdef __cplusplus
}
#endif
#endif // SHM_UB_H_