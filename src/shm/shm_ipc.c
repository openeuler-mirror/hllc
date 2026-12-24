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

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <errno.h>
#include "securec.h"
#include "common.h"
#include "log.h"
#include "shm_def.h"
#include "shm_ipc.h"

RETURN_CODE IpcShmLocalMalloc(SHM *shm)
{
    int fd = shm_open(shm->name, O_CREAT | O_EXCL | O_RDWR, SHM_IPC_MODE);
    if (fd < 0) {
        if (errno == EEXIST) {
            HLC_LOG_ERROR("IPC Create shm=\"%s\" failed, shm exists.", shm->name);
            return SHM_ERR_EXIST;
        }

        HLC_LOG_ERROR("IPC Open shm=\"%s\" failed, ret(%d).", shm->name, errno);
        return SHM_ERR;
    }

    int ret = ftruncate(fd, (off_t)shm->len); // 确保 shm->len 不超过 __off_t 的范围
    if (ret < 0) {
        HLC_LOG_ERROR("IPC Set shm=\"%s\" length=%ld failed, ret(%d).", shm->name, shm->len, errno);
        (void)syscall(SYS_close, fd);
        (void)shm_unlink(shm->name);
        return SHM_ERR;
    }

    shm->addr = (uint8_t*)mmap(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (shm->addr == (uint8_t*)MAP_FAILED) {
        HLC_LOG_ERROR("IPC map shm=\"%s\" length=%ld failed, ret(%d).", shm->name, shm->len, errno);
        (void)syscall(SYS_close, fd);
        (void)shm_unlink(shm->name);
        return SHM_ERR;
    }

    (void)syscall(SYS_close, fd);
    HLC_LOG_INFO("IPC Create shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE IpcShmMunmap(SHM *shm)
{
    // unmap
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = munmap(shm->addr, shm->len);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("IPC unmap shm=\"%s\" failed, errno=%d.", shm->name, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("IPC unmap shm=\"%s\" length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE IpcShmFree(SHM *shm)
{
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    // free
    int ret = shm_unlink(shm->name);
    if (ret != HLC_OK) {
        if (errno == EBUSY) {
            HLC_LOG_ERROR_LIMIT("IPC free shm=\"%s\" failed, errno=%d.", shm->name, errno);
            return SHM_ERR_RESOURCE_ATTACHED;
        }
        HLC_LOG_ERROR("IPC free shm=\"%s\" failed, errno=%d.", shm->name, errno);
        return SHM_ERR;
    }
    shm->addr = NULL;
    HLC_LOG_INFO("IPC free shm=\"%s\" success.", shm->name);
    return HLC_OK;
}

RETURN_CODE IpcShmLocalFree(SHM *shm)
{
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = munmap(shm->addr, shm->len);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("IPC unmap shm=\"%s\" failed, ret=%d.", shm->name, ret); // 不返回
    }

    ret = shm_unlink(shm->name);
    if (ret != HLC_OK) {
        if (errno == EBUSY) {
            HLC_LOG_ERROR_LIMIT("IPC delete shm=\"%s\" failed, ret=%d.", shm->name, errno);
            return SHM_ERR_RESOURCE_ATTACHED;
        }
        HLC_LOG_ERROR("IPC delete shm=\"%s\" failed, ret=%d.", shm->name, errno);
        return SHM_ERR;
    }
    shm->addr = NULL;
    HLC_LOG_INFO("IPC free local shm=\"%s\" success.", shm->name);
    return HLC_OK;
}

RETURN_CODE IpcShmRemoteMalloc(SHM *shm)
{
    int fd = shm_open(shm->name, O_RDWR, SHM_IPC_MODE);
    if (fd < 0) {
        HLC_LOG_ERROR("IPC open shm=\"%s\" failed, ret=%d.", shm->name, errno);
        return SHM_ERR;
    }

    shm->addr = (uint8_t*)mmap(NULL, shm->len, PROT_WRITE, MAP_SHARED, fd, 0);
    if (shm->addr == (uint8_t*)MAP_FAILED) {
        HLC_LOG_ERROR("IPC map shm=\"%s\" failed, ret=%d.", shm->name, errno);
        (void)syscall(SYS_close, fd);
        return SHM_ERR;
    }

    (void)syscall(SYS_close, fd);
    HLC_LOG_INFO("IPC malloc remote shm=\"%s\", length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE IpcShmLocalMmap(SHM *shm, int prot)
{
    int fd = shm_open(shm->name, O_RDWR, SHM_IPC_MODE);
    if (fd < 0) {
        HLC_LOG_ERROR("IPC open shm=\"%s\" failed, ret=%d.", shm->name, errno);
        return SHM_ERR;
    }

    shm->addr = (uint8_t*)mmap(NULL, shm->len, prot, MAP_SHARED, fd, 0);
    if (shm->addr == (uint8_t*)MAP_FAILED) {
        HLC_LOG_ERROR("IPC map shm=\"%s\" failed, ret=%d.", shm->name, errno);
        (void)syscall(SYS_close, fd);
        return SHM_ERR;
    }

    (void)syscall(SYS_close, fd);
    HLC_LOG_INFO("IPC mmap remote shm=\"%s\", length=%ld success.", shm->name, shm->len);
    return HLC_OK;
}

RETURN_CODE IpcShmRemoteFree(SHM *shm)
{
    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = munmap(shm->addr, shm->len);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("IPC unmap shm=\"%s\" failed, ret=%d.", shm->name, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("IPC free remote shm=\"%s\" success.", shm->name);
    return HLC_OK;
}