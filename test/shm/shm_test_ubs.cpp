/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdint.h>
#include <string.h>
#include <thread>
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

int ubsmem_lookup_region_stub(const char *region_name, ubsmem_region_desc_t *region_desc)
{
    strcpy(region_desc->region_name, region_name);
    region_desc->size = strlen(region_desc->region_name) + 1;
    region_desc->region_attr.host_num = 2;
    region_desc->region_attr.hosts[0].affinity = false;
    region_desc->region_attr.hosts[0].host_name[0] = 'h';
    region_desc->region_attr.hosts[0].host_name[1] = '1';
    region_desc->region_attr.hosts[0].host_name[2] = '\0';
    region_desc->region_attr.hosts[1].affinity = false;
    region_desc->region_attr.hosts[1].host_name[0] = 'h';
    region_desc->region_attr.hosts[1].host_name[1] = '1';
    region_desc->region_attr.hosts[1].host_name[2] = '\0';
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

int ubsmem_shmem_allocate_with_provider_exist(const char *region_name, const char *name,
    size_t size, mode_t mode, uint64_t flags)
{
    return UBSM_ERR_ALREADY_EXIST;
}

int ubsmem_shmem_allocate_with_provider_fail(const char *region_name, const char *name,
    size_t size, mode_t mode, uint64_t flags)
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

RETURN_CODE UbsShmAddTimerSuccess(void)
{
    return HLC_OK;
}

RETURN_CODE UbsShmAddTimerFail(void)
{
    return HLC_ERR;
}

RETURN_CODE DestroyShmTimerSuccess(ShmList *shmList)
{
    return HLC_OK;
}

RETURN_CODE DestroyShmTimerFail(ShmList *shmList)
{
    return HLC_ERR;
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_INIT) {
    uint32_t type = g_hlcConfig->shmType;
    g_hlcConfig->shmType = (uint32_t)SHM_TYPE_UBS;
    SetShmType(SHM_TYPE_UBS);
    UbsShmFini();   // 复位 g_ubsShmReady=false（未 ready 时直接跳过，安全）
    SHM shm;
    strcpy(shm.name, "test_ubs_shm_name");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    Stub stub;
    // 接口加载成功，lazy init待首次使用触发
    EXPECT_EQ(ShmMgrInit(), HLC_OK);
    stub.set(ubsmem_init_attributes, ubsmem_init_attributes_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_init_attributes);
    stub.set(ubsmem_init_attributes, ubsmem_init_attributes_success);
    stub.set(ubsmem_initialize, ubsmem_initialize_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_initialize);
    stub.set(ubsmem_initialize, ubsmem_initialize_success);
    stub.set(snprintf_s, snprintf_s_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(snprintf_s);
    stub.set(ubsmem_lookup_regions, ubsmem_lookup_regions_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_lookup_regions);
    stub.set(ubsmem_lookup_regions, ubsmem_lookup_regions_success);
    stub.set(strcpy_s, strcpy_s_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(strcpy_s);
    stub.set(ubsmem_create_region, ubsmem_create_region_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_create_region);
    stub.set(ubsmem_create_region, ubsmem_create_region_exist);
    stub.set(ubsmem_lookup_region, ubsmem_lookup_region_stub);
    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK); // region存在返回成功
    stub.reset(ubsmem_lookup_region);
    stub.reset(ubsmem_create_region);
    stub.set(ubsmem_create_region, ubsmem_create_region_success);
    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    stub.reset(ubsmem_create_region);
    stub.reset(ubsmem_lookup_regions);
    stub.reset(ubsmem_initialize);
    stub.reset(ubsmem_init_attributes);
    g_hlcConfig->shmType = type;
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_SHM_LOCAL_MALLOC) {
    SetShmType(SHM_TYPE_UBS);
    SHM shm;
    strcpy(shm.name, "test_ubs_shm_name");
    shm.len = SHM_ALLOC_UNIT_SIZE;
    shm.fd = 0;
    Stub stub;
    stub.set(ubsmem_shmem_allocate_with_provider, ubsmem_shmem_allocate_with_provider_fail);
    stub.set(ubsmem_shmem_allocate, ubsmem_shmem_allocate_success);
    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    stub.reset(ubsmem_shmem_allocate);
    stub.reset(ubsmem_shmem_allocate_with_provider);
    stub.set(ubsmem_shmem_allocate, ubsmem_shmem_allocate_exist);
    stub.set(ubsmem_shmem_allocate_with_provider, ubsmem_shmem_allocate_with_provider_exist);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_shmem_allocate_with_provider);
    stub.reset(ubsmem_shmem_allocate);
    stub.set(ubsmem_shmem_allocate, ubsmem_shmem_allocate_fail);
    stub.set(ubsmem_shmem_allocate_with_provider, ubsmem_shmem_allocate_with_provider_fail);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(ubsmem_shmem_allocate_with_provider);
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
    Stub stub;
    stub.set(ubsmem_finalize, ubsmem_finalize_success);
    stub.set(DestroyShmTimer, DestroyShmTimerFail);
    EXPECT_EQ(UbsShmFini(), HLC_ERR);
    stub.reset(DestroyShmTimer);
    stub.set(DestroyShmTimer, DestroyShmTimerSuccess);
    EXPECT_EQ(UbsShmFini(), HLC_OK);
    ShmMgrFini();
    stub.reset(DestroyShmTimer);
    stub.reset(ubsmem_finalize);
}

static void TraverseShmList(ShmList* shmList)
{
    if (shmList == NULL) {
        // printf("ShmList is NULL.\n");
        return;
    }
    if (shmList->head == NULL) {
        // printf("ShmList is empty.\n");
        return;
    }
    pthread_mutex_lock(&shmList->shmLock);
    ShmListNode *currentNode = shmList->head;
    int n = 0;
    while (currentNode != NULL) {
        SHM shm = currentNode->shm;
        printf("SHM Name: %s, Address: %p, Length: %ld, n=%d\n", shm.name, shm.addr, shm.len, n++);
        currentNode = currentNode->next;
    }
    pthread_mutex_unlock(&shmList->shmLock);
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_LIST_ADD_SHM) {
    ShmList* shmList = NULL;
    Stub stub;
    stub.set(UbsShmAddTimer, UbsShmAddTimerSuccess);
    EXPECT_EQ(InitShmTimer(&shmList), HLC_OK);
    stub.reset(UbsShmAddTimer);
    SHM shm = {NULL, SHM_ALLOC_UNIT_SIZE, 0, "127.0.0.1:50000_C", 0};
    shm.addr = (uint8_t*)1;
    EXPECT_EQ(AddShmToList(shmList, &shm), HLC_OK);
    EXPECT_EQ(AddShmToList(shmList, &shm), HLC_ERR);
    stub.set(ubsmem_shmem_unmap, ubsmem_shmem_unmap_success);
    stub.set(ubsmem_shmem_deallocate, ubsmem_shmem_deallocate_success);
    UbsShmCallback((void*)shmList);
    TraverseShmList(shmList);
    EXPECT_NE(IsExistInShmList(shmList, &shm), HLC_OK);
    stub.reset(ubsmem_shmem_deallocate);
    stub.reset(ubsmem_shmem_unmap);
    FREE_PTR(shmList);
}

void AddShmT(ShmList* shmList, SHM shm, int count) {
    char name[SHM_MAX_NAME_BUFF_LEN] = {0};
    snprintf_s(name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s", shm.name);
    for (int i = 0; i < count; i++){
        snprintf_s(shm.name, SHM_MAX_NAME_BUFF_LEN, SHM_MAX_NAME_BUFF_LEN - 1, "%s_%d", name, i);
        EXPECT_EQ(AddShmToList(shmList, &shm), HLC_OK);
    }
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_LIST_ADD_SHM_SYN) {
    ShmList* shmList = NULL;
    Stub stub;
    stub.set(UbsShmAddTimer, UbsShmAddTimerSuccess);
    EXPECT_EQ(InitShmTimer(&shmList), HLC_OK);
    stub.reset(UbsShmAddTimer);
    SHM shm = {NULL, SHM_ALLOC_UNIT_SIZE, 0, "127.0.0.1:50000_C", 0};
    shm.addr = (uint8_t*)1;
    std::thread addShmT(AddShmT, shmList, shm, 5);
    SHM shm1 = {NULL, SHM_ALLOC_UNIT_SIZE, 0, "127.0.0.1:50000_S", 0};
    shm1.addr = (uint8_t*)1;
    AddShmT(shmList, shm1, 5);
    addShmT.join();
    TraverseShmList(shmList);
    UbsShmCallback((void*)shmList);
    TraverseShmList(shmList);
    EXPECT_NE(IsExistInShmList(shmList, &shm), HLC_OK);
    stub.reset(ubsmem_shmem_deallocate);
    stub.reset(ubsmem_shmem_unmap);
    FREE_PTR(shmList);
}

TEST_F(ShmTestUbs, SHM_TEST_UBS_LIST_MUL_ADD_DEL) {
    ShmList* shmList = NULL;
    Stub stub;
    stub.set(UbsShmAddTimer, UbsShmAddTimerSuccess);
    EXPECT_EQ(InitShmTimer(&shmList), HLC_OK);
    stub.reset(UbsShmAddTimer);
    SHM shm = {NULL, SHM_ALLOC_UNIT_SIZE, 0, "127.0.0.1:50000_C", 0};
    shm.addr = (uint8_t*)1;
    SHM shm1 = {NULL, SHM_ALLOC_UNIT_SIZE, 0, "127.0.0.1:50000_S", 0};
    shm1.addr = (uint8_t*)1;
    for (int i = 0; i < 5; i++) {
        EXPECT_EQ(AddShmToList(shmList, &shm), HLC_OK);
        EXPECT_EQ(AddShmToList(shmList, &shm1), HLC_OK);
        TraverseShmList(shmList);
        UbsShmCallback((void*)shmList);
        EXPECT_NE(IsExistInShmList(shmList, &shm), HLC_OK);
    }
    TraverseShmList(shmList);
    stub.reset(ubsmem_shmem_deallocate);
    stub.reset(ubsmem_shmem_unmap);
    FREE_PTR(shmList);
}