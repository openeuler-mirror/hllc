/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdint.h>
#include <string.h>
#include <errno.h>
#include "gtest/gtest.h"
#include "log.h"
#include "common.h"
#include "hlc.h"
#include "stub.h"
#include "hlc.h"
#include "hlc_config.h"
#include "latency_mgr.h"
#include "rack_mem_shm.h"
#include "shm_mgr.h"

static uint8_t g_stubShm[SHM_ALLOC_UNIT_SIZE];

class ShmTest : public ::testing::Test {
public:
    ShmTest() {}

    virtual ~ShmTest() {}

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

int RackMemShmLookupShareRegionsStub(const char *baseNid, ShmRegionType type, SHMRegions *regions)
{
    regions->region[0].num = 2;
    return 0;
}

int RackMemShmLookupShareRegionsStubErrByNoRegion(const char *baseNid, ShmRegionType type, SHMRegions *regions)
{
    regions->region[0].num = 0;
    return 0;
}

int RackMemShmLookupShareRegionsStubErr(const char *baseNid, ShmRegionType type, SHMRegions *regions)
{
    return E_CODE_INVALID_PAR;
}

#ifdef NEW_RACK_SHM
int RackMemShmCreateStub(const char *name, uint64_t size, const char *baseNid, const SHMRegionDesc *shmRegion,
    int affinity[MEM_TOPOLOGY_MAX_HOSTS])
#else
int RackMemShmCreateStub(const char *name, uint64_t size, const char *baseNid, const SHMRegionDesc *shmRegion)
#endif
{
    return 0;
}

#ifdef NEW_RACK_SHM
int RackMemShmCreateStubExist(const char *name, uint64_t size, const char *baseNid, const SHMRegionDesc *shmRegion,
    int affinity[MEM_TOPOLOGY_MAX_HOSTS])
#else
int RackMemShmCreateStubExist(const char *name, uint64_t size, const char *baseNid, const SHMRegionDesc *shmRegion)
#endif
{
    return E_CODE_RESOURCE_EXIST;
}

#ifdef NEW_RACK_SHM
int RackMemShmCreateStubErr(const char *name, uint64_t size, const char *baseNid, const SHMRegionDesc *shmRegion,
    int affinity[MEM_TOPOLOGY_MAX_HOSTS])
#else
int RackMemShmCreateStubErr(const char *name, uint64_t size, const char *baseNid, const SHMRegionDesc *shmRegion)
#endif
{
    return E_CODE_INVALID_PAR;
}

#ifdef NEW_RACK_SHM
void* RackMemShmMmapStub(void* start, size_t length, int prot, int flags, int open_flag, const char* name, off_t offset)
#else
void* RackMemShmMmapStub(void *start, size_t length, int prot, int flags, const char *name, off_t offset)
#endif
{
    return g_stubShm;
}

#ifdef NEW_RACK_SHM
void* RackMemShmMmapStubErr(void* start, size_t length, int prot, int flags, int open_flag, const char* name,
    off_t offset)
#else
void* RackMemShmMmapStubErr(void *start, size_t length, int prot, int flags, const char *name, off_t offset)
#endif
{
    errno = E_CODE_INVALID_PAR;
    return NULL;
}

int RackMemShmUnmmapStub(void *start, size_t length)
{
    return 0;
}

int RackMemShmUnmmapStubErr(void *start, size_t length)
{
    return E_CODE_INVALID_PAR;
}

int RackMemShmDeleteStub(const char *name)
{
    printf("this is stub\n");
    return 0;
}

int RackMemShmDeleteStubErr(const char *name)
{
    return E_CODE_INVALID_PAR;
}

int RackMemShmDeleteStubAttached(const char *name)
{
    return E_CODE_RESOURCE_ATTACHED;
}

TEST_F(ShmTest, SHM_TEST_PARAM_ERR) {
    SetShmType(SHM_TYPE_UB);
    EXPECT_EQ(ShmLocalMalloc(NULL), SHM_ERR_INPUT_INVALID);
    SHM shm;
    shm.fd = 0;
    memset(shm.name, 0, SHM_MAX_NAME_BUFF_LEN);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR_INPUT_INVALID); // name len == 0
    memset(shm.name, 1, SHM_MAX_NAME_BUFF_LEN);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR_INPUT_INVALID); // name len > SHM_MAX_NAME_LEN
    strcpy(shm.name, "test_shm_name");
    shm.len = 0;
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR_INPUT_INVALID); // len <= 0
    shm.len = SHM_ALLOC_UNIT_SIZE - 1;
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR_INPUT_INVALID); // len is not 1...n * 2MB
    shm.len = SHM_ALLOC_UNIT_SIZE + 1;
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR_INPUT_INVALID); // len is not 1...n * 2MB
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR_INPUT_INVALID);
    EXPECT_EQ(ShmRemoteMalloc(&shm), SHM_ERR_INPUT_INVALID);
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR_INPUT_INVALID);
    shm.addr = NULL;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR_INPUT_INVALID);
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR_INPUT_INVALID);
}

TEST_F(ShmTest, TEST_SHM_SHM_UNSUPPORT) {
    SetShmType(SHM_TYPE_UNSUPPORT); // unsupport
    SHM shm;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    strcpy(shm.name, "test_shm_name");
    shm.fd = 0;
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR);
    EXPECT_EQ(ShmRemoteMalloc(&shm), SHM_ERR);
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR);
    SetShmType(SHM_TYPE_UB);
}

TEST_F(ShmTest, SHM_TEST_UB_SHM_LOCAL_MALLOC) {
    SetShmType(SHM_TYPE_UB);

    SHM shm;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    strcpy(shm.name, "test_shm_name");
    shm.fd = 0;
    Stub stub;
    // no region
    stub.set(RackMemShmLookupShareRegions, RackMemShmLookupShareRegionsStubErrByNoRegion);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(RackMemShmLookupShareRegions);

    // lookup region fail
    stub.set(RackMemShmLookupShareRegions, RackMemShmLookupShareRegionsStubErr);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(RackMemShmLookupShareRegions);

    // shm exist
    stub.set(RackMemShmLookupShareRegions, RackMemShmLookupShareRegionsStub); // toreset
    stub.set(RackMemShmCreate, RackMemShmCreateStubExist);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(RackMemShmCreate);

    // shm create fail
    stub.set(RackMemShmCreate, RackMemShmCreateStubErr);
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR_INPUT_INVALID);
    stub.reset(RackMemShmCreate);

    // map fail
    stub.set(RackMemShmCreate, RackMemShmCreateStub); // toreset
    stub.set(RackMemShmMmap, RackMemShmMmapStubErr); // map失败
    stub.set(RackMemShmUnmmap, RackMemShmUnmmapStub); // toreset
    stub.set(RackMemShmDelete, RackMemShmDeleteStub); // toreset
    EXPECT_EQ(ShmLocalMalloc(&shm), SHM_ERR);
    stub.reset(RackMemShmMmap);

    // success
    stub.set(RackMemShmMmap, RackMemShmMmapStub); // toreset
    EXPECT_EQ(ShmLocalMalloc(&shm), HLC_OK);
    stub.reset(RackMemShmMmap);
    stub.reset(RackMemShmDelete);
    stub.reset(RackMemShmUnmmap);
    stub.reset(RackMemShmCreate);
    stub.reset(RackMemShmLookupShareRegions);

    // 打印时延统计
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(SHM_LOCAL_MALLOC_LATENCY, shm.fd, &size);
    uint64_t avg = LatencyFetchAvg(slots, size);
    LatencyPercentileData data = {0};
    LatencyFetchByPercentile(slots, size, &data);
    printf("Latency(shm_local_malloc): avg=%lu, p90=%lu.\n", avg, data.p90);
}

TEST_F(ShmTest, SHM_TEST_UB_SHM_LOCAL_FREE) {
    SetShmType(SHM_TYPE_UB);
    SHM shm;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    strcpy(shm.name, "test_shm_name");
    shm.addr = g_stubShm;
    shm.fd = 0;

    Stub stub;
    // unmap fail
    stub.set(RackMemShmUnmmap, RackMemShmUnmmapStubErr);
    stub.set(RackMemShmDelete, RackMemShmDeleteStub);
    EXPECT_EQ(ShmLocalFree(&shm), HLC_OK); // unmap失败，delete成功
    stub.reset(RackMemShmDelete);
    stub.reset(RackMemShmUnmmap);
    shm.addr = g_stubShm;
    // delete fail
    stub.set(RackMemShmUnmmap, RackMemShmUnmmapStub); // toreset
    stub.set(RackMemShmDelete, RackMemShmDeleteStubErr);
    EXPECT_EQ(ShmLocalFree(&shm), SHM_ERR); // unmap成功, delete失败
    stub.reset(RackMemShmDelete);

    // success
    stub.set(RackMemShmDelete, RackMemShmDeleteStub); // toreset
    EXPECT_EQ(ShmLocalFree(&shm), HLC_OK); // unmap成功, delete成功
    stub.reset(RackMemShmDelete);
    stub.reset(RackMemShmUnmmap);

    // 打印时延统计
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(SHM_LOCAL_FREE_LATENCY, shm.fd, &size);
    uint64_t avg = LatencyFetchAvg(slots, size);
    LatencyPercentileData data = {0};
    LatencyFetchByPercentile(slots, size, &data);
    printf("Latency(shm_local_free): avg=%lu, p90=%lu.\n", avg, data.p90);
}

TEST_F(ShmTest, SHM_TEST_UB_SHM_REMOTE_MALLOC) {
    SetShmType(SHM_TYPE_UB);
    SHM shm;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    strcpy(shm.name, "test_shm_name");
    shm.fd = 0;

    Stub stub;
    // map fail
    stub.set(RackMemShmMmap, RackMemShmMmapStubErr);
    EXPECT_EQ(ShmRemoteMalloc(&shm), SHM_ERR);
    stub.reset(RackMemShmMmap);

    // success
    stub.set(RackMemShmMmap, RackMemShmMmapStub);
    EXPECT_EQ(ShmRemoteMalloc(&shm), HLC_OK);
    stub.reset(RackMemShmMmap);

    // 打印时延统计
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(SHM_REMOTE_MALLOC_LATENCY, shm.fd, &size);
    uint64_t avg = LatencyFetchAvg(slots, size);
    LatencyPercentileData data = {0};
    LatencyFetchByPercentile(slots, size, &data);
    printf("Latency(shm_remote_malloc): avg=%lu, p90=%lu.\n", avg, data.p90);
}

TEST_F(ShmTest, SHM_TEST_UB_SHM_MMAP) {
    SetShmType(SHM_TYPE_UB);
    SHM shm;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    strcpy(shm.name, "test_shm_name");
    shm.addr = g_stubShm;
    shm.fd = 0;

    Stub stub;
    // map fail
    stub.set(RackMemShmMmap, RackMemShmMmapStubErr);
    EXPECT_EQ(ShmLocalMmap(&shm, 0), SHM_ERR);
    stub.reset(RackMemShmMmap);

    // success
    stub.set(RackMemShmMmap, RackMemShmMmapStub);
    EXPECT_EQ(ShmLocalMmap(&shm, 0), HLC_OK);
    stub.reset(RackMemShmUnmmap);

    // 打印时延统计
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(SHM_MMAP_LATENCY, shm.fd, &size);
    uint64_t avg = LatencyFetchAvg(slots, size);
    LatencyPercentileData data = {0};
    LatencyFetchByPercentile(slots, size, &data);
    printf("Latency(shm_remote_free): avg=%lu, p90=%lu.\n", avg, data.p90);
}

TEST_F(ShmTest, SHM_TEST_UB_SHM_REMOTE_FREE) {
    SetShmType(SHM_TYPE_UB);
    SHM shm;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    strcpy(shm.name, "test_shm_name");
    shm.addr = g_stubShm;
    shm.fd = 0;

    Stub stub;
    // map fail
    stub.set(RackMemShmUnmmap, RackMemShmUnmmapStubErr);
    EXPECT_EQ(ShmRemoteFree(&shm), SHM_ERR);
    stub.reset(RackMemShmUnmmap);

    // success
    stub.set(RackMemShmUnmmap, RackMemShmUnmmapStub);
    EXPECT_EQ(ShmRemoteFree(&shm), HLC_OK);
    stub.reset(RackMemShmUnmmap);

    // 打印时延统计
    uint32_t size = 0;
    LatencyStatSlot *slots = LatencyPopFullData(SHM_REMOTE_FREE_LATENCY, shm.fd, &size);
    uint64_t avg = LatencyFetchAvg(slots, size);
    LatencyPercentileData data = {0};
    LatencyFetchByPercentile(slots, size, &data);
    printf("Latency(shm_remote_free): avg=%lu, p90=%lu.\n", avg, data.p90);
}

/* 用例：ShmMunmap 经 ShmMgr 分发到 UbShmMunmap，覆盖 addr 为空、unmap 失败与成功 */
TEST_F(ShmTest, SHM_TEST_UB_SHM_MUNMAP) {
    SetShmType(SHM_TYPE_UB);
    SHM shm;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    strcpy(shm.name, "test_shm_munmap");
    shm.fd = 0;
    shm.addr = NULL;
    EXPECT_EQ(ShmMunmap(&shm), SHM_ERR_INPUT_INVALID);

    Stub stub;
    shm.addr = g_stubShm;
    stub.set(RackMemShmUnmmap, RackMemShmUnmmapStubErr);
    EXPECT_EQ(ShmMunmap(&shm), SHM_ERR);
    stub.reset(RackMemShmUnmmap);

    stub.set(RackMemShmUnmmap, RackMemShmUnmmapStub);
    EXPECT_EQ(ShmMunmap(&shm), HLC_OK);
    stub.reset(RackMemShmUnmmap);
}

/* 用例：ShmFree 经 ShmMgr 分发到 UbShmFree，覆盖 addr 为空、资源占用、失败与成功 */
TEST_F(ShmTest, SHM_TEST_UB_SHM_FREE) {
    SetShmType(SHM_TYPE_UB);
    SHM shm;
    shm.len = SHM_ALLOC_UNIT_SIZE;
    strcpy(shm.name, "test_shm_free");
    shm.fd = 0;
    shm.addr = NULL;
    EXPECT_EQ(ShmFree(&shm), SHM_ERR_INPUT_INVALID);

    Stub stub;
    shm.addr = g_stubShm;
    stub.set(RackMemShmDelete, RackMemShmDeleteStubAttached);
    EXPECT_EQ(ShmFree(&shm), SHM_ERR_RESOURCE_ATTACHED);
    stub.reset(RackMemShmDelete);

    stub.set(RackMemShmDelete, RackMemShmDeleteStubErr);
    EXPECT_EQ(ShmFree(&shm), SHM_ERR);
    stub.reset(RackMemShmDelete);

    stub.set(RackMemShmDelete, RackMemShmDeleteStub);
    EXPECT_EQ(ShmFree(&shm), HLC_OK);
    EXPECT_EQ(shm.addr, (uint8_t *)NULL);
    stub.reset(RackMemShmDelete);
}