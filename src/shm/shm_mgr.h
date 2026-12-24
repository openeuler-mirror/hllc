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

#ifndef SHM_MGR_H_
#define SHM_MGR_H_

#include <stdint.h>
#include "common.h"
#include "shm_def.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 修改shm类型，仅初始化时被调用
 *
 * @param type [IN] 支持UB/IPC
 */
void SetShmType(SHM_TYPE type);

/**
 * @brief 初始化Shm模块
 *
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ShmMgrInit(void);

/**
 * @brief 去初始化Shm模块
 *
 */
void ShmMgrFini(void);

/**
 * @brief 创建并映射由本端提供物理内存的共享内存，创建粒度为2MB
 *
 * @param shm [IN/OUT] 共享内存指针，需要提供name与len字段，返回addr与memid
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ShmLocalMalloc(SHM *shm);

/**
 * @brief 创建并映射由本端提供物理内存的共享内存，并对共享内存进行置0，创建粒度为2MB
 *
 * @param shm [IN/OUT] 共享内存指针，需要提供name与len字段，返回addr与memid
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ShmLocalCalloc(SHM *shm);

/**
 * @brief 解映射并释放本端创建的共享内存
 *
 * @param shm [IN/OUT] 共享内存指针，需要提供name、addr、len字段
 * @return RETURN_CODE 成功返回0并将addr置空，失败返回对应错误码
 */
RETURN_CODE ShmLocalFree(SHM *shm);

/**
 * @brief 映射对端创建的共享内存
 *
 * @param shm [IN/OUT] 共享内存指针，需要提供name与len字段，返回addr
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ShmRemoteMalloc(SHM *shm);

/**
 * @brief 解映射对端的共享内存
 *
 * @param [IN/OUT] 共享内存指针，需要提供name、addr、len字段
 * @return RETURN_CODE 成功返回0并将addr置空，失败返回对应错误码
 */
RETURN_CODE ShmRemoteFree(SHM *shm);

RETURN_CODE ShmLocalMmap(SHM *shm, int prot);

/**
 * @brief 解映射指定的共享内存
 *
 * @param [IN/OUT] 共享内存指针，需要提供name、addr、len字段
 * @return RETURN_CODE 成功返回0并将addr置空，失败返回对应错误码
 */
RETURN_CODE ShmMunmap(SHM *shm);
 
/**
 * @brief 释放指定创建的共享内存
 *
 * @param shm [IN/OUT] 共享内存指针，需要提供name、addr、len字段
 * @return RETURN_CODE 成功返回0并将addr置空，失败返回对应错误码
 */
RETURN_CODE ShmFree(SHM *shm);

#ifdef __cplusplus
}
#endif
#endif // SHM_MGR_H_