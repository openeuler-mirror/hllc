/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdint.h>
#include <string.h>
#include <string>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "gtest/gtest.h"
#include "securec.h"
#include "log.h"
#include "hlc.h"
#include "common.h"
#include "stub.h"
#include "hlc.h"
#include "hlc_config.h"
#include "latency_mgr.h"
#include "shm_ipc.h"
#include "shm_mgr.h"

class ShmTestIpc : public ::testing::Test {
public:
    ShmTestIpc() {}

    virtual ~ShmTestIpc() {}

    static void SetUpTestCase()
    {
        HlcInit();
        InitFdStats(0);
        InitFdStats(1);
    }
    static void TearDownTestCase()
    {
        HlcFini();
        SetShmType(SHM_TYPE_UB);
    }
};

// 不添加param以及unsupport参数校验

static inline void DeleteIpcShm(const char *name)
{
    // 清理共享内存
    std::string shmName = SHM_IPC_NAME_PREFIX;
    shmName += name;
    shm_unlink(shmName.c_str());
}

errno_t strcpy_s_Stub(char *strDest, size_t destMax, const char *strSrc)
{
    return -1;
}

int shm_open_Stub(const char *__name, int __oflag, mode_t __mode)
{
    return -1;
}

void *mmap_Stub(void *__addr, size_t __len, int __prot, int __flags, int __fd,
    __off_t __offset)
{
    return MAP_FAILED;
}

int ftruncate_Stub(int __fd, __off_t __length)
{
    return -1;
}

int munmap_Stub(void *__addr, size_t __len)
{
    return -1;
}

int shm_unlink_Stub(const char *__name)
{
    return -1;
}

int shm_unlink_succ_Stub(const char *__name)
{
    return 0;
}

TEST_F(ShmTestIpc, SHM_TEST_IPC_UNSUPPORT) {
    SetShmType(SHM_TYPE_UNSUPPORT);
    SHM shm;
    strcpy(shm.name, "test_case_shm_name");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR);
    EXPECT_EQ(ShmRemoteMalloc(&shm), SHM_ERR);
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR);
    SetShmType(SHM_TYPE_UB);
}

TEST_F(ShmTestIpc, SHM_TEST_IPC_GET_IPC_NAME) {
    SetShmType(SHM_TYPE_IPC);
    Stub stub;
    stub.set(strcpy_s, strcpy_s_Stub);
    SHM shm;
    strcpy(shm.name, "test_case_shm_name_local_alloc");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;

    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR);
    EXPECT_EQ(ShmRemoteMalloc(&shm), SHM_ERR);
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR);

    stub.reset(strcpy_s);
    SetShmType(SHM_TYPE_UB);
}

TEST_F(ShmTestIpc, SHM_TEST_IPC_LOCAL_MALLOC) {
    SetShmType(SHM_TYPE_IPC);

    SHM shm;
    strcpy(shm.name, "test_case_shm_name_local_alloc");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    DeleteIpcShm(shm.name);

    Stub stub;
    stub.set(shm_open, shm_open_Stub);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(shm_open);

    stub.set(ftruncate, ftruncate_Stub);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ftruncate);

    stub.set(mmap, mmap_Stub);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(mmap);

    // success
    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    EXPECT_NE(shm.addr, nullptr);
    // shm exist
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR_EXIST);

    // 清理共享内存
    DeleteIpcShm(shm.name);
    SetShmType(SHM_TYPE_UB);
}


TEST_F(ShmTestIpc, SHM_TEST_IPC_LOCAL_FREE) {
    SetShmType(SHM_TYPE_IPC);

    SHM shm;
    strcpy(shm.name, "test_case_shm_name_local_free");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    DeleteIpcShm(shm.name);
    shm.addr = NULL;
    shm.fd = 0;
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR_INPUT_INVALID);

    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    EXPECT_NE(shm.addr, nullptr);

    Stub stub;
    stub.set(munmap, munmap_Stub);
    stub.set(shm_unlink, shm_unlink_succ_Stub);
    EXPECT_EQ(ShmLocalFree(&shm), HLC_OK); // unmap失败, unlink成功
    stub.reset(shm_unlink);
    stub.reset(munmap);

    EXPECT_EQ(ShmLocalFree(&shm), HLC_OK); // unmap成功, unlink成功

    DeleteIpcShm(shm.name);
    SetShmType(SHM_TYPE_UB);
}

TEST_F(ShmTestIpc, SHM_TEST_IPC_LOCAL_FREE_BY_SHM_UNLINK_FAIL) {
    SetShmType(SHM_TYPE_IPC);

    SHM shm;
    strcpy(shm.name, "test_case_shm_name_local_free");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    DeleteIpcShm(shm.name);

    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    EXPECT_NE(shm.addr, nullptr);

    Stub stub;
    stub.set(shm_unlink, shm_unlink_Stub);
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR);
    stub.reset(shm_unlink);

    DeleteIpcShm(shm.name);
    SetShmType(SHM_TYPE_UB);
}

TEST_F(ShmTestIpc, SHM_TEST_IPC_MMAP) {
    SetShmType(SHM_TYPE_IPC);
    SHM shm;
    strcpy(shm.name, "test_case_shm_name_mmap");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    DeleteIpcShm(shm.name);

    ASSERT_EQ(IpcShmLocalMalloc(&shm), HLC_OK);
    EXPECT_EQ(ShmLocalMmap(&shm, 0), HLC_OK);
    EXPECT_NE(shm.addr, nullptr);

    SHM shmr;
    strcpy(shmr.name, shm.name);
    shmr.len = SHM_ALLOC_UNIT_SIZE;
    shmr.fd = 1;

    Stub stub;
    stub.set(shm_open, shm_open_Stub);
    EXPECT_EQ(ShmLocalMmap(&shmr, 0), SHM_ERR);
    stub.reset(shm_open);

    stub.set(mmap, mmap_Stub);
    EXPECT_EQ(ShmLocalMmap(&shmr, 0), SHM_ERR);
    stub.reset(mmap);

    DeleteIpcShm(shm.name);
    SetShmType(SHM_TYPE_UB);
}

TEST_F(ShmTestIpc, SHM_TEST_IPC_REMOTE_MALLOC) {
    SetShmType(SHM_TYPE_IPC);
    SHM shm;
    strcpy(shm.name, "test_case_shm_name_remote_alloc");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    DeleteIpcShm(shm.name);

    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    EXPECT_NE(shm.addr, nullptr);

    SHM shmr;
    strcpy(shmr.name, shm.name);
    shmr.len = SHM_ALLOC_UNIT_SIZE;
    shmr.fd = 1;

    Stub stub;
    stub.set(shm_open, shm_open_Stub);
    EXPECT_EQ(ShmRemoteMalloc(&shmr), SHM_ERR);
    stub.reset(shm_open);

    stub.set(mmap, mmap_Stub);
    EXPECT_EQ(ShmRemoteMalloc(&shmr), SHM_ERR);
    stub.reset(mmap);

    EXPECT_EQ(ShmRemoteMalloc(&shmr), HLC_OK);

    DeleteIpcShm(shm.name);
    SetShmType(SHM_TYPE_UB);
}

TEST_F(ShmTestIpc, SHM_TEST_IPC_REMOTE_FREE) {
    SetShmType(SHM_TYPE_IPC);

    SHM shm;
    strcpy(shm.name, "test_case_shm_name_remote_free");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    DeleteIpcShm(shm.name);
    shm.addr = NULL;
    shm.fd = 0;
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR_INPUT_INVALID);

    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    EXPECT_NE(shm.addr, nullptr);

    SHM shmr;
    strcpy(shmr.name, shm.name);
    shmr.len = SHM_ALLOC_UNIT_SIZE;
    shmr.addr = shm.addr;
    shmr.fd = 0;

    Stub stub;
    stub.set(munmap, munmap_Stub);
    EXPECT_EQ(ShmRemoteFree(&shmr), SHM_ERR);
    stub.reset(munmap);

    EXPECT_EQ(ShmRemoteFree(&shmr), HLC_OK);

    DeleteIpcShm(shm.name);
}

