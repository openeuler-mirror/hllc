/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdint.h>
#include <stdio.h>
#include "rack_mem_shm.h"

#ifdef __cplusplus
extern "C" {
#endif

int RackMemShmLookupShareRegions(const char *baseNid, ShmRegionType type, SHMRegions *regions)
{
    return 0;
}

int RackMemShmLookupRegionInfo(const SHMRegionDesc *region, SHMRegionInfo *info)
{
    return 0;
}

#ifdef NEW_RACK_SHM
int RackMemShmCreate(const char* name, uint64_t size, const char* baseNid, const SHMRegionDesc* shmRegion,
    int affinity[MEM_TOPOLOGY_MAX_HOSTS])
#else
int RackMemShmCreate(const char* name, uint64_t size, const char* baseNid, const SHMRegionDesc* shmRegion)
#endif
{
    return 0;
}

#ifdef NEW_RACK_SHM
void* RackMemShmMmap(void* start, size_t length, int prot, int flags, int open_flag, const char* name, off_t offset)
#else
void* RackMemShmMmap(void* start, size_t length, int prot, int flags, const char* name, off_t offset)
#endif
{
    return 0;
}

int RackMemShmUnmmap(void *start, size_t length)
{
    return 0;
}

int RackMemShmDelete(const char *name)
{
    printf("Stubed RackMemShmDelete(%s)\n", name);
    return 0;
}

int RackMemShmCacheOpt(void *start, size_t length, ShmCacheOpt type)
{
    return 0;
}

#ifdef __cplusplus
}
#endif