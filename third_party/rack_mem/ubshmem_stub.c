/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/shm.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <stdbool.h>
#include "ubs_mem.h"

int ubsmem_lookup_regions(ubsmem_regions_t* regions)
{
    return UBSM_OK;
}

int ubsmem_shmem_allocate(const char *region_name, const char *name, size_t size, mode_t mode, uint64_t flags)
{
    return UBSM_OK;
}

int ubsmem_shmem_deallocate(const char *name)
{
    return UBSM_OK;
}

int ubsmem_shmem_map(void *addr, size_t length, int prot, int flags, const char *name, off_t offset,
    void **local_ptr)
{
    return UBSM_OK;
}

int ubsmem_shmem_unmap(void *local_ptr, size_t length)
{
    return UBSM_OK;
}