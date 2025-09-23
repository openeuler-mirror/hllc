/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SHM_UBS_H_
#define SHM_UBS_H_

#ifdef __cplusplus
extern "C" {
#endif
RETURN_CODE UbsShmLocalMalloc(SHM *shm);
RETURN_CODE UbsShmLocalFree(SHM *shm);
RETURN_CODE UbsShmRemoteMalloc(SHM *shm);
RETURN_CODE UbsShmRemoteFree(SHM *shm);
RETURN_CODE UbsShmInit(void);
RETURN_CODE UbsShmFini(void);
RETURN_CODE UbsShmLocalMmap(SHM *shm, int prot);
#ifdef __cplusplus
}
#endif
#endif // SHM_UBS_H_