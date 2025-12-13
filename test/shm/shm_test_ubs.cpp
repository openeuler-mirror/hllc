/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdint.h>
#include <string.h>
#include <errno.h>
#include "gtest/gtest.h"
#include "securec.h"
#include "log.h"
#include "common.h"
#include "hlc.h"
#include "stub.h"
#include "hlc.h"
#include "hlc_config.h"
#include "latency_mgr.h"
#include "rack_mem_shm.h"
#include "ubs_mem.h"
#include "shm_ubs.h"
#include "shm_mgr.h"

class ShmTestUbs : public ::testing::Test {
public:
    ShmTestUbs() {}

    virtual ~ShmTestUbs() {}

    static void SetUpTestCase()
    {
        HlcInit();
        InitFdStats(0);
        InitFdStats(1);
    }
    static void TearDownTestCase()
    {
        SetShmType(SHM_TYPE_IPC);
        HlcFini();
    }
};

int ubsmem_init_attributes_fail(const ubsmem_options_t *ubsm_shmem_opts)
{
    return -1;
}

int ubsmem_init_attributes_success(const ubsmem_options_t *ubsm_shmem_opts)
{
    return UBSM_OK;
}

int ubsmem_initialize_fail(const ubsmem_options_t *ubsm_shmem_opts)
{
    return -1;
}

int ubsmem_initialize_success(const ubsmem_options_t *ubsm_shmem_opts)
{
    return UBSM_OK;
}

int ubsmem_lookup_regions_fail(ubsmem_regions_t* regions)
{
    return -1;
}

int ubsmem_lookup_regions_success(ubsmem_regions_t* regions)
{
    regions->num = 1;
    regions->region[0].host_num = 2;
    regions->region[0].hosts[0].host_name[0] = 'h';
    regions->region[0].hosts[0].host_name[1] = '1';
    regions->region[0].hosts[0].host_name[2] = '\0';
    regions->region[0].hosts[1].host_name[0] = 'h';
    regions->region[0].hosts[1].host_name[1] = '2';
    regions->region[0].hosts[1].host_name[2] = '\0';
    return UBSM_OK;
}

int ubsmem_create_region_fail(const char *region_name, size_t size, const ubsmem_region_attributes_t *reg_attr)
{
    return -1;
}

int ubsmem_create_region_success(const char *region_name, size_t size, const ubsmem_region_attributes_t *reg_attr)
{
    return UBSM_OK;
}

int ubsmem_create_region_exist(const char *region_name, size_t size, const ubsmem_region_attributes_t *reg_attr)
{
    return UBSM_ERR_ALREADY_EXIST;
}

int ubsmem_finalize_fail(void)
{
    return -1;
}

int ubsmem_finalize_success(void)
{
    return UBSM_OK;
}

int ubsmem_shmem_allocate_exist(const char *region_name, const char *name, size_t size, mode_t mode, uint64_t flags)
{
    return UBSM_ERR_ALREADY_EXIST;
}

int ubsmem_shmem_allocate_fail(const char *region_name, const char *name, size_t size, mode_t mode, uint64_t flags)
{
    return -1;
}

int ubsmem_shmem_allocate_success(const char *region_name, const char *name, size_t size, mode_t mode, uint64_t flags)
{
    return UBSM_OK;
}

int ubsmem_shmem_map_fail(void *addr, size_t length, int prot, int flags, const char *name, off_t offset,
    void **local_ptr)
{
    return -1;
}

int ubsmem_shmem_map_success(void *addr, size_t length, int prot, int flags, const char *name, off_t offset,
    void **local_ptr)
{
    *local_ptr = (void*)1;
    return UBSM_OK;
}

int ubsmem_shmem_unmap_fail(void *local_ptr, size_t length)
{
    return -1;
}

int ubsmem_shmem_unmap_success(void *local_ptr, size_t length)
{
    return UBSM_OK;
}

int ubsmem_shmem_deallocate_fail(const char *name)
{
    return -1;
}

int ubsmem_shmem_deallocate_success(const char *name)
{
    return UBSM_OK;
}

errno_t strcpy_s_fail(char *strDest, size_t destMax, const char *strSrc)
{
    return EINVAL;
}

int snprintf_s_fail(char *strDest, size_t destMax, size_t count, const char *format, ...)
{
    return -1;
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_SHM_LOCAL_MALLOC) {
    SetShmType(SHM_TYPE_UBS);
    SHM shm;
    strcpy(shm.name, "test_ubs_shm_name");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    Stub stub;
    stub.set(ubsmem_shmem_allocate, ubsmem_shmem_allocate_exist);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_shmem_allocate);
    stub.set(ubsmem_shmem_allocate, ubsmem_shmem_allocate_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_shmem_allocate);
    stub.set(ubsmem_shmem_allocate, ubsmem_shmem_allocate_success);
    stub.set(ubsmem_shmem_map, ubsmem_shmem_map_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_shmem_map);
    stub.set(ubsmem_shmem_map, ubsmem_shmem_map_success);
    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    stub.reset(ubsmem_shmem_map);
    stub.reset(ubsmem_shmem_allocate);
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_SHM_LOCAL_FREE) {
    SetShmType(SHM_TYPE_UBS);
    SHM shm;
    strcpy(shm.name, "test_ubs_shm_name");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    shm.addr = NULL;
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR_INPUT_INVALID);
    shm.addr = (uint8_t*)1;
    Stub stub;
    stub.set(ubsmem_shmem_unmap, ubsmem_shmem_unmap_fail);
    stub.set(ubsmem_shmem_deallocate, ubsmem_shmem_deallocate_success);
    EXPECT_EQ(ShmLocalFree(&shm), HLC_OK); // unmap失败，deallocate成功
    stub.reset(ubsmem_shmem_deallocate);
    stub.reset(ubsmem_shmem_unmap);
    shm.addr = (uint8_t*)1;
    stub.set(ubsmem_shmem_unmap, ubsmem_shmem_unmap_success);
    stub.set(ubsmem_shmem_deallocate, ubsmem_shmem_deallocate_fail);
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR); // unmap成功，deallocate失败
    stub.reset(ubsmem_shmem_deallocate);
    stub.set(ubsmem_shmem_deallocate, ubsmem_shmem_deallocate_success);
    EXPECT_EQ(ShmLocalFree(&shm), HLC_OK); // unmap成功，deallocate成功
    stub.reset(ubsmem_shmem_deallocate);
    stub.reset(ubsmem_shmem_unmap);
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_REMOTE_MALLOC) {
    SetShmType(SHM_TYPE_UBS);
    SHM shm;
    strcpy(shm.name, "test_ubs_shm_name");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    Stub stub;
    stub.set(ubsmem_shmem_map, ubsmem_shmem_map_fail);
    EXPECT_EQ(ShmRemoteMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_shmem_map);
    stub.set(ubsmem_shmem_map, ubsmem_shmem_map_success);
    EXPECT_EQ(ShmRemoteMalloc(&shm), HLC_OK);
    stub.reset(ubsmem_shmem_map);
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_REMOTE_FREE) {
    SetShmType(SHM_TYPE_UBS);
    SHM shm;
    strcpy(shm.name, "test_ubs_shm_name");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    shm.addr = NULL;
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR_INPUT_INVALID);
    Stub stub;
    shm.addr = (uint8_t*)1;
    stub.set(ubsmem_shmem_unmap, ubsmem_shmem_unmap_fail);
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR);
    stub.reset(ubsmem_shmem_unmap);
    stub.set(ubsmem_shmem_unmap, ubsmem_shmem_unmap_success);
    EXPECT_EQ(ShmRemoteFree(&shm), HLC_OK);
    stub.reset(ubsmem_shmem_unmap);
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_INIT) {
    uint32_t type = g_hlcConfig->shmType;
    g_hlcConfig->shmType = (uint32_t)SHM_TYPE_UBS;
    Stub stub;
    stub.set(ubsmem_init_attributes, ubsmem_init_attributes_fail);
    EXPECT_EQ(ShmMgrInit(), HLC_ERR);
    stub.reset(ubsmem_init_attributes);
    stub.set(ubsmem_init_attributes, ubsmem_init_attributes_success);
    stub.set(ubsmem_initialize, ubsmem_initialize_fail);
    EXPECT_EQ(ShmMgrInit(), HLC_ERR);
    stub.reset(ubsmem_initialize);
    stub.set(ubsmem_initialize, ubsmem_initialize_success);
    stub.set(snprintf_s, snprintf_s_fail);
    EXPECT_EQ(ShmMgrInit(), HLC_ERR);
    stub.reset(snprintf_s);
    stub.set(ubsmem_lookup_regions, ubsmem_lookup_regions_fail);
    EXPECT_EQ(ShmMgrInit(), HLC_ERR);
    stub.reset(ubsmem_lookup_regions);
    stub.set(ubsmem_lookup_regions, ubsmem_lookup_regions_success);
    stub.set(strcpy_s, strcpy_s_fail);
    EXPECT_EQ(ShmMgrInit(), HLC_ERR);
    stub.reset(strcpy_s);
    stub.set(ubsmem_create_region, ubsmem_create_region_fail);
    EXPECT_EQ(ShmMgrInit(), HLC_ERR);
    stub.reset(ubsmem_create_region);
    stub.set(ubsmem_create_region, ubsmem_create_region_exist);
    EXPECT_EQ(ShmMgrInit(), HLC_OK); // region存在返回成功
    stub.reset(ubsmem_create_region);
    stub.set(ubsmem_create_region, ubsmem_create_region_success);
    EXPECT_EQ(ShmMgrInit(), HLC_OK);
    stub.reset(ubsmem_create_region);
    stub.reset(ubsmem_lookup_regions);
    stub.reset(ubsmem_initialize);
    stub.reset(ubsmem_init_attributes);
    g_hlcConfig->shmType = type;
}
TEST_F(ShmTestUbs, SHM_TEST_UBS_LOCAL_MMAP) {
    uint32_t type = g_hlcConfig->shmType;
    g_hlcConfig->shmType = (uint32_t)SHM_TYPE_UBS;
    Stub stub;
    SHM shm = {0};
    strcpy(shm.name, "test_ubs_shm_name");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    shm.addr = NULL;
    stub.set(ubsmem_shmem_map, ubsmem_shmem_map_fail);
    EXPECT_EQ(ShmLocalMmap(&shm, 0), SHM_ERR);
    stub.reset(ubsmem_shmem_map);
    stub.set(ubsmem_shmem_map, ubsmem_shmem_map_success);
    EXPECT_EQ(ShmLocalMmap(&shm, 0), HLC_OK);
    stub.reset(ubsmem_shmem_map);
    g_hlcConfig->shmType = type;
}
TEST_F(ShmTestUbs, SHM_TEST_UBS_FINI) {
    uint32_t type = g_hlcConfig->shmType;
    g_hlcConfig->shmType = (uint32_t)SHM_TYPE_UBS;
    Stub stub;
    stub.set(ubsmem_finalize, ubsmem_finalize_fail);
    EXPECT_EQ(UbsShmFini(), HLC_ERR);
    ShmMgrFini();
    stub.reset(ubsmem_finalize);
    stub.set(ubsmem_finalize, ubsmem_finalize_success);
    EXPECT_EQ(UbsShmFini(), HLC_OK);
    ShmMgrFini();
    stub.reset(ubsmem_finalize);
    g_hlcConfig->shmType = type;
}