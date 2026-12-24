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


#ifndef SHM_IPC_H_
#define SHM_IPC_H_

#include "shm_def.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SHM_IPC_MODE 0660  // 仅属主可读写，同组只读，收紧权限避免全局可写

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