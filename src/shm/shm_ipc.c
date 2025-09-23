/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include "securec.h"
#include "common.h"
#include "log.h"
#include "shm_def.h"
#include "shm_ipc.h"

// 内部使用，确保输出的name字符串有效，不做判断
static RETURN_CODE GetIpcShmName(char *out, size_t outlen, const char *name)
{
    int ret = strcpy_s(out, outlen, SHM_IPC_NAME_PREFIX);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Build IPC shm name failed, shm=\"%s\", ret=%d.", name, ret);
        return SHM_ERR;
    }

    ret = strcpy_s(out + SHM_IPC_NAME_PREFIX_LEN, outlen, name);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Build IPC shm name failed, shm=\"%s\", ret=%d.", name, ret);
        return SHM_ERR;
    }

    return HLC_OK;
}

RETURN_CODE IpcShmLocalMalloc(SHM *shm)
{
    // 添加前缀
    char name[SHM_IPC_BUFF_LEN];
    if (GetIpcShmName(name, SHM_IPC_BUFF_LEN - 1, shm->name) != HLC_OK) {
        HLC_LOG_ERROR("Build IPC shm name failed, shm=\"%s\".", shm->name);
        return SHM_ERR;
    }

    int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, SHM_IPC_MODE);
    if (fd < 0) {
        if (errno == EEXIST) {
            HLC_LOG_ERROR("IPC Create shm=\"%s\" failed, ipc_shm_name=\"%s\", shm exists.", shm->name, name);
            return SHM_ERR_EXIST;
        }

        HLC_LOG_ERROR("IPC Open shm=\"%s\" failed, ipc_shm_name=\"%s\", ret(%d).", shm->name, name, errno);
        return SHM_ERR;
    }

    int ret = ftruncate(fd, (off_t)shm->len); // 确保 shm->len 不超过 __off_t 的范围
    if (ret < 0) {
        HLC_LOG_ERROR("IPC Set shm=\"%s\" length=%ld ipc_shm_name=\"%s\" failed, ret(%d).",
            shm->name, shm->len, name, errno);
        close(fd);
        shm_unlink(name);
        return SHM_ERR;
    }

    shm->addr = (uint8_t*)mmap(NULL, shm->len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (shm->addr == (uint8_t*)MAP_FAILED) {
        HLC_LOG_ERROR("IPC map shm=\"%s\" length=%ld ipc_shm_name=\"%s\" failed, ret(%d).",
            shm->name, shm->len, name, errno);
        close(fd);
        shm_unlink(name);
        return SHM_ERR;
    }

    close(fd);
    HLC_LOG_INFO("IPC Create shm=\"%s\" length=%ld, ipc_shm_name=\"%s\" success.", shm->name, shm->len, name);
    return HLC_OK;
}

RETURN_CODE IpcShmLocalFree(SHM *shm)
{
    // 添加前缀
    char name[SHM_IPC_BUFF_LEN];
    if (GetIpcShmName(name, SHM_IPC_BUFF_LEN - 1, shm->name) != HLC_OK) {
        HLC_LOG_ERROR("Build IPC shm name failed, shm=\"%s\".", shm->name);
        return SHM_ERR;
    }

    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = munmap(shm->addr, shm->len);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("IPC unmap shm=\"%s\" ipc_shm_name=\"%s\" failed, ret=%d.", shm->name, name, ret); // 不返回
    }

    ret = shm_unlink(name);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("IPC delete shm=\"%s\" ipc_shm_name=\"%s\" failed, ret=%d.", shm->name, name, errno);
        if (errno == EBUSY) {
            return SHM_ERR_RESOURCE_ATTACHED;
        }
        return SHM_ERR;
    }

    HLC_LOG_INFO("IPC free local shm=\"%s\" ipc_shm_name=\"%s\" success.", shm->name, name);
    return HLC_OK;
}

RETURN_CODE IpcShmRemoteMalloc(SHM *shm)
{
    // 添加前缀
    char name[SHM_IPC_BUFF_LEN];
    if (GetIpcShmName(name, SHM_IPC_BUFF_LEN - 1, shm->name) != HLC_OK) {
        HLC_LOG_ERROR("Build IPC shm name failed, shm=\"%s\".", shm->name);
        return SHM_ERR;
    }

    int fd = shm_open(name, O_RDWR, SHM_IPC_MODE);
    if (fd < 0) {
        HLC_LOG_ERROR("IPC open shm=\"%s\" failed, ipc_shm_name=\"%s\", ret=%d.", shm->name, name, errno);
        return SHM_ERR;
    }

    shm->addr = (uint8_t*)mmap(NULL, shm->len, PROT_WRITE, MAP_SHARED, fd, 0);
    if (shm->addr == (uint8_t*)MAP_FAILED) {
        HLC_LOG_ERROR("IPC map shm=\"%s\" failed, ipc_shm_name=\"%s\", ret=%d.", shm->name, name, errno);
        close(fd);
        return SHM_ERR;
    }

    close(fd);
    HLC_LOG_INFO("IPC malloc remote shm=\"%s\", length=%ld, ipc_shm_name=\"%s\" success.", shm->name, shm->len, name);
    return HLC_OK;
}

RETURN_CODE IpcShmLocalMmap(SHM *shm, int prot)
{
    // 添加前缀
    char name[SHM_IPC_BUFF_LEN];
    if (GetIpcShmName(name, SHM_IPC_BUFF_LEN - 1, shm->name) != HLC_OK) {
        HLC_LOG_ERROR("Build IPC shm name failed, shm=\"%s\".", shm->name);
        return SHM_ERR;
    }

    int fd = shm_open(name, O_RDWR, SHM_IPC_MODE);
    if (fd < 0) {
        HLC_LOG_ERROR("IPC open shm=\"%s\" failed, ipc_shm_name=\"%s\", ret=%d.", shm->name, name, errno);
        return SHM_ERR;
    }

    shm->addr = (uint8_t*)mmap(NULL, shm->len, prot, MAP_SHARED, fd, 0);
    if (shm->addr == (uint8_t*)MAP_FAILED) {
        HLC_LOG_ERROR("IPC map shm=\"%s\" failed, ipc_shm_name=\"%s\", ret=%d.", shm->name, name, errno);
        close(fd);
        return SHM_ERR;
    }

    close(fd);
    HLC_LOG_INFO("IPC mmap remote shm=\"%s\", length=%ld, ipc_shm_name=\"%s\" success.", shm->name, shm->len, name);
    return HLC_OK;
}

RETURN_CODE IpcShmRemoteFree(SHM *shm)
{
    // 添加前缀
    char name[SHM_IPC_BUFF_LEN];
    if (GetIpcShmName(name, SHM_IPC_BUFF_LEN - 1, shm->name) != HLC_OK) {
        HLC_LOG_ERROR("Build IPC shm name failed, shm=\"%s\".", shm->name);
        return SHM_ERR;
    }

    if (shm->addr == NULL) {
        HLC_LOG_ERROR("Input shm param is invalid, addr is NULL.");
        return SHM_ERR_INPUT_INVALID;
    }

    int ret = munmap(shm->addr, shm->len);
    if (ret != HLC_OK) {
        HLC_LOG_ERROR("IPC unmap shm=\"%s\" ipc_shm_name=\"%s\" failed, ret=%d.", shm->name, name, ret);
        return SHM_ERR;
    }

    HLC_LOG_INFO("IPC free remote shm=\"%s\", ipc_shm_name=\"%s\" success.", shm->name, name);
    return HLC_OK;
}