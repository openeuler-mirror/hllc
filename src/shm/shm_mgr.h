/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef SHM_MGR_H_
#define SHM_MGR_H_

#include <stdint.h>
#include "common.h"
#include "shm_def.h"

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
RETURN_CODE ShmMgrInit();

/**
 * @brief 创建并映射由本端提供物理内存的共享内存，创建粒度为2MB
 *
 * @param shm [IN/OUT] 共享内存指针，需要提供name与len字段，返回addr与memid
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ShmLocalMalloc(SHM* shm);

/**
 * @brief 解映射并释放本端创建的共享内存
 *
 * @param name [IN] 共享内存名称
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ShmLocalFree(const char* name);

/**
 * @brief 映射对端创建的共享内存
 *
 * @param shm [IN/OUT] 共享内存指针，需要提供name与len字段，返回addr
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ShmRemoteMalloc(SHM* shm);

/**
 * @brief 解映射对端的共享内存
 *
 * @param name [IN] 共享内存名称
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ShmRemoteFree(const char* name);

#endif // SHM_MGR_H_